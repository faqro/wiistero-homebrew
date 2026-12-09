// Nintendo 3DS hardware-test agent. Start it from the Homebrew Launcher (or load the .3dsx in an emulator) with
// sdmc:/3ds/wiistero/hwtest.ini present:
//
//   host=192.168.1.50                 # the PC running tests/hardware/run-hardware.mjs
//   port=7777
//   ca=sdmc:/3ds/wiistero/cacert.pem  # optional: trust store for wss:// relays (Mozilla's cacert.pem)
//   update-ms=0                       # optional
//
// The PC then drives the same interoperability scenarios the desktop CI runs. Results are shown here, streamed to
// the PC and appended to sdmc:/3ds/wiistero/hwtest.log. Press START to exit. See docs/platforms/3ds.md in the core repository.
#include <3ds.h>

#include <malloc.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <thread>

#include "agent.hpp"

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
    std::printf("%.49s\n", s.c_str()); // the top screen console is 50 columns wide
    if (gLog) {
        std::fprintf(gLog, "%s\n", s.c_str());
        std::fflush(gLog);
    }
}

static void frame() {
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}

static bool waitStart() {
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) return false;
        frame();
    }
    return false;
}

// Keep the reason for an abnormal end on screen instead of silently returning to the launcher.
static void haltWith(const char* why) {
    std::printf("\n*** %s\n*** Press START to exit.\n", why);
    if (gLog) {
        std::fprintf(gLog, "*** %s\n", why);
        std::fflush(gLog);
    }
    waitStart();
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
        // A detached thread must run and be reclaimed by libctru.
        std::thread t([] { gSelfCheck = 2; });
        t.detach();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        show(gSelfCheck == 2 ? "self-check: detached thread ok" : "self-check: detached thread did not run");
    } catch (const std::exception& e) {
        show(std::string("self-check: detach FAILED: ") + e.what());
    }
    try {
        // The thread-creation hook (src/platform/3ds/compat/ctru_threads.c) must give a worker a big stack.
        std::thread t([] {
            volatile char deep[128 * 1024];
            for (size_t i = 0; i < sizeof deep; i += 4096) deep[i] = 1;
            gSelfCheck = deep[0] == 1 ? 3 : 0;
        });
        t.join();
        show(gSelfCheck == 3 ? "self-check: 128 KiB thread stack ok" : "self-check: thread stack FAILED");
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
    gfxInitDefault();
    consoleInit(GFX_TOP, nullptr);

    std::printf("Wiistero %s 3DS hardware test agent\n\n", WIISTERO_VERSION);
    std::set_terminate(onTerminate);
    std::signal(SIGABRT, onAbort);
    gLog = std::fopen("sdmc:/3ds/wiistero/hwtest.log", "a");
    std::string ini = readFile("sdmc:/3ds/wiistero/hwtest.ini");
    if (ini.empty()) {
        std::printf("Missing sdmc:/3ds/wiistero/hwtest.ini. Create it with:\n  host=<PC IP address>\n  port=7777\n");
        std::printf("\nSee the Wiistero docs (3DS). Press START to exit.\n");
        waitStart();
        gfxExit();
        return 1;
    }
    const std::string host = iniValue(ini, "host", "");
    const int port = std::atoi(iniValue(ini, "port", "7777").c_str());
    const std::string caPath = iniValue(ini, "ca", "sdmc:/3ds/wiistero/cacert.pem");
    if (host.empty()) {
        std::printf("hwtest.ini has no host=<PC IP address>.\nPress START to exit.\n");
        waitStart();
        gfxExit();
        return 1;
    }
    const std::string ca = readFile(caPath);
    show(ca.empty() ? "no CA bundle at " + caPath : "CA bundle loaded: " + caPath);
    selfCheck();

    wiistero_test::AgentHooks hooks;
    hooks.platformName = "3ds";
    hooks.log = show;
    hooks.updateMs = std::atoi(iniValue(ini, "update-ms", "0").c_str());
    hooks.pump = [] {
        if (!aptMainLoop()) return false;
        hidScanInput();
        // Feed input and timing jitter into the CSPRNG on top of the hardware generator.
        uint64_t jitter[2] = {svcGetSystemTick(), hidKeysHeld()};
        wiistero::addEntropy(reinterpret_cast<const uint8_t*>(jitter), sizeof jitter);
        if (hidKeysDown() & KEY_START) return false;
        frame();
        return true;
    };
    hooks.memoryReport = [] {
        struct mallinfo mi = mallinfo();
        char buf[160];
        std::snprintf(buf, sizeof buf, "heap_used=%d heap_free_in_arena=%d linear_free_kb=%u", mi.uordblks, mi.fordblks,
                      static_cast<unsigned>(linearSpaceFree() / 1024));
        return std::string(buf);
    };

    wiistero_test::Agent agent(hooks);
    int rc = agent.run(host, static_cast<uint16_t>(port), ca);
    if (gLog) std::fclose(gLog);
    gfxExit();
    return rc;
}
