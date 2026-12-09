// Nintendo Wii hardware-test agent. Boot it from the Homebrew Channel (or load it in Dolphin) with
// sd:/wiistero/hwtest.ini present:
//
//   host=192.168.1.50          # the PC running tests/hardware/run-hardware.mjs
//   port=7777
//   ca=sd:/wiistero/cacert.pem # optional: trust store for wss:// relays (Mozilla's cacert.pem)
//   update-ms=0                # optional
//
// The PC then drives the same interoperability scenarios the desktop CI runs. Results are shown here, streamed to
// the PC and appended to sd:/wiistero/hwtest.log. Press HOME to exit. See docs/platform-development/testing.md in the core repository.
#include <dirent.h>
#include <fat.h>
#include <fcntl.h>
#include <gccore.h>
#include <malloc.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <sys/ioctl.h>
#include <sys/filio.h>
#include <wiiuse/wpad.h>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <exception>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#include "agent.hpp"
#include "wiistero/spi/detached_thread.hpp"

static void* gFramebuffer = nullptr;
static GXRModeObj* gMode = nullptr;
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

static void show(const std::string& s) {
    std::printf("%.76s\n", s.c_str()); // the 640x480 console is ~80 columns wide
    if (gLog) {
        std::fprintf(gLog, "%s\n", s.c_str());
        std::fflush(gLog);
    }
}

static bool waitHome() {
    for (;;) {
        WPAD_ScanPads();
        if (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME) return false;
        VIDEO_WaitVSync();
    }
}

// Keep the reason for an abnormal end on screen instead of silently returning to the loader.
static void haltWith(const char* why) {
    std::printf("\n*** %s\n*** Press HOME to exit.\n", why);
    if (gLog) {
        std::fprintf(gLog, "*** %s\n", why);
        std::fflush(gLog);
    }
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

static void listDir(const char* path) {
    DIR* d = opendir(path);
    if (!d) {
        std::printf("  opendir(%s) failed: errno %d\n", path, errno);
        return;
    }
    std::printf("  %s:", path);
    int n = 0;
    while (dirent* e = readdir(d)) {
        if (n++ < 12) std::printf(" %s", e->d_name);
    }
    std::printf("%s\n", n == 0 ? " (empty)" : "");
    closedir(d);
}

static int gSelfCheck = 0;

// Quick checks of the C++ runtime features the library depends on; the result stays visible on screen.
static void selfCheck() {
    try {
        throw std::runtime_error("probe");
    } catch (const std::exception& e) {
        show(std::string("self-check: exception caught: ") + e.what());
    }
    try {
        std::string s;
        (void)s.at(5);
    } catch (const std::out_of_range&) {
        show("self-check: library exception caught");
    }
    try {
        // Detached helper threads must not leak: 200 short-lived ones should leave the heap where it was.
        int before = mallinfo().uordblks;
        for (int i = 0; i < 200; i++) {
            wiistero_thread::DetachedThread t([] {});
            t.detach();
            if (i % 20 == 19) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        wiistero_thread::reapFinished();
        int after = mallinfo().uordblks;
        show("self-check: 200 detached threads, heap delta " + std::to_string(after - before) + " bytes");
    } catch (const std::exception& e) {
        show(std::string("self-check: DetachedThread FAILED: ") + e.what());
    }
    try {
        std::thread t([] { gSelfCheck = 1; });
        t.join();
        show(gSelfCheck == 1 ? "self-check: std::thread ok" : "self-check: std::thread did not run");
    } catch (const std::exception& e) {
        show(std::string("self-check: std::thread FAILED: ") + e.what());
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
    VIDEO_Init();
    WPAD_Init();
    gMode = VIDEO_GetPreferredMode(nullptr);
    gFramebuffer = MEM_K0_TO_K1(SYS_AllocateFramebuffer(gMode));
    console_init(gFramebuffer, 20, 20, gMode->fbWidth, gMode->xfbHeight, gMode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(gMode);
    VIDEO_SetNextFramebuffer(gFramebuffer);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    std::printf("Wiistero %s hardware test agent\n\n", WIISTERO_VERSION);
    std::set_terminate(onTerminate);
    std::signal(SIGABRT, onAbort);
    if (!fatInitDefault()) {
        std::printf("SD card not found (fatInitDefault failed).\nPress HOME to exit.\n");
        waitHome();
        return 1;
    }
    gLog = std::fopen("sd:/wiistero/hwtest.log", "a");
    std::string ini = readFile("sd:/wiistero/hwtest.ini");
    if (ini.empty()) {
        std::printf("Missing sd:/wiistero/hwtest.ini (errno %d). Create it with:\n  host=<PC IP address>\n  port=7777\n\n", errno);
        listDir("sd:/");
        listDir("sd:/wiistero");
        std::printf("\nSee the Wiistero docs (testing a platform).\nPress HOME to exit.\n");
        waitHome();
        return 1;
    }
    const std::string host = iniValue(ini, "host", "");
    const int port = std::atoi(iniValue(ini, "port", "7777").c_str());
    const std::string caPath = iniValue(ini, "ca", "sd:/wiistero/cacert.pem");
    if (host.empty()) {
        std::printf("hwtest.ini has no host=<PC IP address>.\nPress HOME to exit.\n");
        waitHome();
        return 1;
    }
    const std::string ca = readFile(caPath);
    show(ca.empty() ? "no CA bundle at " + caPath + " (wss:// relays will fail verification)" : "CA bundle loaded: " + caPath);
    selfCheck();

    wiistero_test::AgentHooks hooks;
    hooks.platformName = "wii";
    hooks.log = show;
    hooks.probe = [](const std::function<void(const std::string&)>& report) {
        // What do libogc's two socket APIs do? libjuice uses the POSIX one, the signaling client the net_ one.
        auto describe = [&](const char* name, int fd) {
            report(std::string(name) + (fd >= 0 ? " ok fd=" + std::to_string(fd) : " FAILED rc=" + std::to_string(fd) + " errno=" + std::to_string(errno)));
        };
        errno = 0;
        int a = net_socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
        describe("net_socket(UDP)", a);
        if (a >= 0) net_close(a);
        errno = 0;
        int b = socket(AF_INET, SOCK_DGRAM, 0);
        describe("socket(UDP)", b);
        if (b >= 0) {
            int before = fcntl(b, F_GETFL, 0);
            int on = 1;
            int rc = ioctl(b, FIONBIO, &on);
            int after = fcntl(b, F_GETFL, 0);
            report("  FIONBIO rc=" + std::to_string(rc) + " flags " + std::to_string(before) + " -> " + std::to_string(after) +
                   " (O_NONBLOCK=" + std::to_string(O_NONBLOCK) + ")");
            // A non-blocking receive on an idle socket must return at once with EAGAIN.
            sockaddr_in any;
            std::memset(&any, 0, sizeof any);
            any.sin_len = sizeof any;
            any.sin_family = AF_INET;
            bind(b, reinterpret_cast<sockaddr*>(&any), sizeof any);
            char buf[16];
            sockaddr_in from;
            socklen_t fl = sizeof from;
            u64 t0 = gettime();
            errno = 0;
            int n = recvfrom(b, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &fl);
            report("  idle recvfrom rc=" + std::to_string(n) + " errno=" + std::to_string(errno) + " after " +
                   std::to_string(ticks_to_millisecs(gettime() - t0)) + " ms");
            close(b);
        }
        errno = 0;
        int c = socket(AF_INET, SOCK_STREAM, 0);
        describe("socket(TCP)", c);
        if (c >= 0) close(c);
        u32 ip = net_gethostip();
        report("net_gethostip=" + std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." +
               std::to_string((ip >> 8) & 255) + "." + std::to_string(ip & 255));
    };
    hooks.updateMs = std::atoi(iniValue(ini, "update-ms", "0").c_str());
    hooks.pump = [] {
        WPAD_ScanPads();
        // The Wii has no documented hardware RNG: feed controller and timing jitter into the CSPRNG.
        uint32_t jitter[3] = {static_cast<uint32_t>(gettime()), WPAD_ButtonsHeld(0), static_cast<uint32_t>(gettime() >> 32)};
        wiistero::addEntropy(reinterpret_cast<const uint8_t*>(jitter), sizeof jitter);
        if (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME) return false;
        VIDEO_WaitVSync();
        return true;
    };
    hooks.memoryReport = [] {
        struct mallinfo mi = mallinfo();
        char buf[160];
        std::snprintf(buf, sizeof buf, "heap_used=%d heap_free_in_arena=%d mem1_free_kb=%u mem2_free_kb=%u", mi.uordblks,
                      mi.fordblks,
                      static_cast<unsigned>((reinterpret_cast<uintptr_t>(SYS_GetArena1Hi()) - reinterpret_cast<uintptr_t>(SYS_GetArena1Lo())) / 1024),
                      static_cast<unsigned>((reinterpret_cast<uintptr_t>(SYS_GetArena2Hi()) - reinterpret_cast<uintptr_t>(SYS_GetArena2Lo())) / 1024));
        return std::string(buf);
    };

    wiistero_test::Agent agent(hooks);
    int rc = agent.run(host, static_cast<uint16_t>(port), ca);
    if (gLog) std::fclose(gLog);
    return rc;
}
