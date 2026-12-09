// Nintendo Wii U hardware-test agent. Start it from the Aroma/Homebrew Launcher (or load the .wuhb in Cemu) with
// sd:/wiistero/hwtest.ini present (the SD card is mounted by WUT as fs:/vol/external01):
//
//   host=192.168.1.50                         # the PC running tests/hardware/run-hardware.mjs
//   port=7777
//   ca=fs:/vol/external01/wiistero/cacert.pem # optional: trust store for wss:// relays (Mozilla's cacert.pem)
//   update-ms=0                               # optional
//
// The PC then drives the same interoperability scenarios the desktop CI runs. Results are shown here (TV and
// GamePad), streamed to the PC, printed to the debugger/emulator console and appended to
// sd:/wiistero/hwtest.log. Press HOME to exit. See docs/platforms/wiiu.md in the core repository.
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <vpad/input.h>
#include <whb/log.h>
#include <whb/log_cafe.h>
#include <whb/log_console.h>
#include <whb/proc.h>

#include <ifaddrs.h>
#include <malloc.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>
#include <thread>

#include "agent.hpp"

static const char* const kDir = "fs:/vol/external01/wiistero";

static std::FILE* gLog = nullptr;

static std::string readFile(const std::string& path) {
    std::string out;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

static std::string iniValue(const std::string& ini, const std::string& key, const std::string& def) {
    size_t pos = 0;
    while (pos < ini.size()) {
        size_t nl = ini.find('\n', pos);
        std::string line = trim(ini.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        pos = nl == std::string::npos ? ini.size() : nl + 1;
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = trim(line.substr(0, hash));
        size_t eq = line.find('=');
        if (eq != std::string::npos && trim(line.substr(0, eq)) == key) return trim(line.substr(eq + 1));
    }
    return def;
}

static void sleepMs(uint32_t ms) { OSSleepTicks(OSMillisecondsToTicks(ms)); }

static void show(const std::string& s) {
    WHBLogPrint(s.c_str()); // on screen (the DRC console is ~53 columns wide) and, through WHBLogCafeInit, on the OS console
    WHBLogConsoleDraw();
    if (gLog) {
        std::fprintf(gLog, "%s\n", s.c_str());
        std::fflush(gLog);
    }
}

// Shows the reason and waits until the user leaves through HOME.
static void waitHome() {
    while (WHBProcIsRunning()) {
        WHBLogConsoleDraw();
        sleepMs(50);
    }
}

// Keep the reason for an abnormal end on screen instead of silently returning to the launcher.
static void haltWith(const char* why) {
    show(std::string("*** ") + why);
    show("*** Press HOME to exit.");
    waitHome();
    std::_Exit(3);
}

static void onTerminate() {
    try {
        if (auto e = std::current_exception()) std::rethrow_exception(e);
    } catch (const std::exception& ex) {
        char buf[200];
        std::snprintf(buf, sizeof buf, "uncaught exception: %.150s", ex.what());
        haltWith(buf);
    } catch (...) {
        haltWith("uncaught non-standard exception");
    }
    haltWith("std::terminate() called");
}

static void onAbort(int) { haltWith("abort() called (assertion or fatal error)"); }

static int gSelfCheck = 0;

// Quick checks of the runtime features the library depends on; the result stays visible on screen.
static void selfCheck() {
    try {
        throw std::runtime_error("probe");
    } catch (const std::exception& e) {
        show(std::string("self-check: exception caught: ") + e.what());
    }
    try {
        std::thread t([] { gSelfCheck = 1; });
        t.join();
        show(gSelfCheck == 1 ? "self-check: std::thread ok" : "self-check: std::thread did not run");
    } catch (const std::exception& e) {
        show(std::string("self-check: std::thread FAILED: ") + e.what());
    }
    try {
        // A detached thread must run and be reclaimed by WUT.
        std::thread t([] { gSelfCheck = 2; });
        t.detach();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        show(gSelfCheck == 2 ? "self-check: detached thread ok" : "self-check: detached thread did not run");
    } catch (const std::exception& e) {
        show(std::string("self-check: detach FAILED: ") + e.what());
    }
    try {
        // The thread-creation hook (platforms/wiiu/compat/wiiu_threads.c) must give a worker a big stack.
        std::thread t([] {
            volatile char deep[300 * 1024];
            for (size_t i = 0; i < sizeof deep; i += 4096) deep[i] = 1;
            gSelfCheck = deep[0] == 1 ? 3 : 0;
        });
        t.join();
        show(gSelfCheck == 3 ? "self-check: 300 KiB thread stack ok" : "self-check: thread stack FAILED");
    } catch (const std::exception& e) {
        show(std::string("self-check: stack FAILED: ") + e.what());
    }
    try {
        auto a = std::chrono::steady_clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a).count();
        show("self-check: 100 ms sleep measured " + std::to_string(ms) + " ms");
    } catch (const std::exception& e) {
        show(std::string("self-check: clock/sleep FAILED: ") + e.what());
    }
}

int main() {
    WHBProcInit();
    WHBLogCafeInit();
    WHBLogConsoleInit();
    VPADInit();

    show(std::string("Wiistero ") + WIISTERO_VERSION + " Wii U hardware test agent");
    std::set_terminate(onTerminate);
    std::signal(SIGABRT, onAbort);
    gLog = std::fopen((std::string(kDir) + "/hwtest.log").c_str(), "a");
    std::string ini = readFile(std::string(kDir) + "/hwtest.ini");
    if (ini.empty()) {
        show("Missing sd:/wiistero/hwtest.ini. Create it with:");
        show("  host=<PC IP address>");
        show("  port=7777");
        show("See the Wiistero docs (Wii U). Press HOME to exit.");
        waitHome();
        WHBLogConsoleFree();
        WHBProcShutdown();
        return 1;
    }
    const std::string host = iniValue(ini, "host", "");
    const int port = std::atoi(iniValue(ini, "port", "7777").c_str());
    const std::string caPath = iniValue(ini, "ca", std::string(kDir) + "/cacert.pem");
    if (host.empty()) {
        show("hwtest.ini has no host=<PC IP address>. Press HOME to exit.");
        waitHome();
        WHBLogConsoleFree();
        WHBProcShutdown();
        return 1;
    }
    const std::string ca = readFile(caPath);
    show(ca.empty() ? "no CA bundle at " + caPath : "CA bundle loaded: " + caPath);
    selfCheck();

    wiistero_test::AgentHooks hooks;
    hooks.platformName = "wiiu";
    hooks.log = show;
    hooks.updateMs = std::atoi(iniValue(ini, "update-ms", "0").c_str());
    hooks.probe = [](const std::function<void(const std::string&)>& report) {
        // What do WUT's socket layer and the interface lookup report? libjuice relies on both.
        errno = 0;
        int u = socket(AF_INET, SOCK_DGRAM, 0);
        report(u >= 0 ? "socket(UDP) ok fd=" + std::to_string(u)
                      : "socket(UDP) FAILED errno=" + std::to_string(errno));
        if (u >= 0) {
            fcntl(u, F_SETFL, fcntl(u, F_GETFL, 0) | O_NONBLOCK);
            sockaddr_in any;
            std::memset(&any, 0, sizeof any);
            any.sin_family = AF_INET;
            bind(u, reinterpret_cast<sockaddr*>(&any), sizeof any);
            // A non-blocking receive on an idle socket must return at once with EAGAIN.
            char buf[16];
            OSTime t0 = OSGetSystemTime();
            errno = 0;
            int n = recv(u, buf, sizeof buf, 0);
            report("  idle recv rc=" + std::to_string(n) + " errno=" + std::to_string(errno) + " after " +
                   std::to_string(OSTicksToMilliseconds(OSGetSystemTime() - t0)) + " ms");
            close(u);
        }
        errno = 0;
        constexpr int kAfInet6 = 23; // not declared by WUT: nsysnet has no IPv6 and wiiu_compat.c must refuse it
        int six = socket(kAfInet6, SOCK_DGRAM, 0);
        report("socket(IPv6) " + std::string(six < 0 ? "refused as expected, errno=" + std::to_string(errno) : "unexpectedly ok"));
        if (six >= 0) close(six);
        ifaddrs* ifa = nullptr;
        if (getifaddrs(&ifa) == 0 && ifa) {
            uint32_t ip = reinterpret_cast<sockaddr_in*>(ifa->ifa_addr)->sin_addr.s_addr;
            uint32_t mask = reinterpret_cast<sockaddr_in*>(ifa->ifa_netmask)->sin_addr.s_addr;
            report("interface " + std::string(ifa->ifa_name) + " " + std::to_string(ip >> 24) + "." +
                   std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) + "." + std::to_string(ip & 255) +
                   " mask " + std::to_string(mask >> 24) + "." + std::to_string((mask >> 16) & 255) + "." +
                   std::to_string((mask >> 8) & 255) + "." + std::to_string(mask & 255));
            freeifaddrs(ifa);
        } else {
            report("getifaddrs: no interface (offline?)");
        }
    };
    hooks.pump = [] {
        if (!WHBProcIsRunning()) return false;
        VPADStatus pad;
        VPADReadError padError = VPAD_READ_NO_SAMPLES;
        VPADRead(VPAD_CHAN_0, &pad, 1, &padError);
        if (padError == VPAD_READ_SUCCESS) {
            // The Wii U has no documented hardware RNG: feed controller and timing jitter into the CSPRNG.
            uint64_t jitter[2] = {static_cast<uint64_t>(OSGetSystemTime()), pad.hold};
            wiistero::addEntropy(reinterpret_cast<const uint8_t*>(jitter), sizeof jitter);
        }
        WHBLogConsoleDraw();
        sleepMs(16);
        return true;
    };
    hooks.memoryReport = [] {
        struct mallinfo mi = mallinfo();
        char buf[160];
        std::snprintf(buf, sizeof buf, "heap_used=%d heap_free_in_arena=%d", mi.uordblks, mi.fordblks);
        return std::string(buf);
    };

    wiistero_test::Agent agent(hooks);
    int rc = agent.run(host, static_cast<uint16_t>(port), ca);
    if (gLog) std::fclose(gLog);
    WHBLogConsoleFree();
    WHBProcShutdown();
    return rc;
}
