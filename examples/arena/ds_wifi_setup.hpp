// In-game Wi-Fi setup for the Nintendo DS, on BlocksDS dswifi9's scan/connect API. It does not use the Nintendo Wi-Fi
// Connection settings stored in the firmware (the WFC service is shut down, and those settings only cover open/WEP
// networks): it scans, lets the player pick a network and type its key on the touch keyboard (WEP and WPA2), connects,
// and remembers the network in fat:/wiistero/wifi.cfg so the next start connects by itself.
//
// Uses the bottom screen (text console + touch keyboard). Call before the game sets up its own video.
#pragma once

#include <dswifi9.h>
#include <fat.h>
#include <nds.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void wiistero_nds_wifi_adopt(void); // platforms/nds/platform_nds.cpp: Wi-Fi is already up

namespace dswifi_setup {

constexpr const char* kConfigDir = "fat:/wiistero";
constexpr const char* kConfigPath = "fat:/wiistero/wifi.cfg";
constexpr int kMaxSsidLen = 32;
constexpr int kMaxScanAps = 32;

struct Saved {
    char ssid[kMaxSsidLen + 1] = {};
    char key[64] = {};
};

namespace detail {

inline const char* const kSignal[] = {"[   ]", "[.  ]", "[.i ]", "[.iI]"};

inline int signalBars(s16 rssi) {
    if (rssi <= 0) { // DSi reports negative dBm
        if (rssi >= -55) return 3;
        if (rssi >= -68) return 2;
        if (rssi >= -80) return 1;
        return 0;
    }
    // DS reports positive 0..255
    if (rssi >= 180) return 3;
    if (rssi >= 120) return 2;
    if (rssi >= 60) return 1;
    return 0;
}

// Reads a line typed on the touch keyboard (the console's stdin is wired to it).
inline bool readLine(char* out, size_t cap, bool secretHint = false) {
    (void)secretHint;
    if (!fgets(out, static_cast<int>(cap), stdin)) return false;
    out[strcspn(out, "\r\n")] = 0;
    return true;
}

inline bool load(Saved& saved) {
    FILE* f = std::fopen(kConfigPath, "rb");
    if (!f) return false;
    char line[160];
    bool ok = false;
    if (std::fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        std::snprintf(saved.ssid, sizeof saved.ssid, "%.*s", static_cast<int>(sizeof saved.ssid - 1), line);
        saved.key[0] = 0;
        if (std::fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            std::snprintf(saved.key, sizeof saved.key, "%.*s", static_cast<int>(sizeof saved.key - 1), line);
        }
        ok = saved.ssid[0] != 0;
    }
    std::fclose(f);
    return ok;
}

inline void save(const Saved& saved) {
    mkdir(kConfigDir, 0777);
    if (FILE* f = std::fopen(kConfigPath, "wb")) {
        std::fprintf(f, "%s\n%s\n", saved.ssid, saved.key);
        std::fclose(f);
    }
}

inline void forget() { std::remove(kConfigPath); }

inline int collectAps(Wifi_AccessPoint* out, int cap) {
    const int n = Wifi_GetNumAP();
    int count = 0;
    for (int i = 0; i < n && count < cap; i++) {
        if (Wifi_GetAPData(i, &out[count]) == WIFI_RETURN_OK) {
            count++;
        }
    }
    return count;
}

// Waits while dswifi scans; returns true with `match` populated if `ssid` was found, or false on timeout / B cancel.
inline bool scanForSaved(const char* ssid, Wifi_AccessPoint& match) {
    Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
    const size_t targetLen = std::strlen(ssid);
    for (int frame = 0; frame < 300; frame++) { // ~5 seconds at 60 Hz
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        if (keysDown() & KEY_B) return false;
        const int n = Wifi_GetNumAP();
        for (int i = 0; i < n; i++) {
            Wifi_AccessPoint ap{};
            if (Wifi_GetAPData(i, &ap) == WIFI_RETURN_OK && ap.ssid_len == targetLen &&
                std::memcmp(ap.ssid, ssid, targetLen) == 0) {
                match = ap;
                return true;
            }
        }
    }
    return false;
}

// Lets the player browse live scan results and pick one. Returns true with `chosen` filled, or false on B cancel
// (sets `rescan` on R).
inline bool choose(Wifi_AccessPoint& chosen, bool& rescan) {
    Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
    static Wifi_AccessPoint list[kMaxScanAps];
    int count = 0;
    int selected = 0, top = 0;
    int refreshTick = 0;
    bool redraw = true;
    rescan = false;
    for (;;) {
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        const u32 pressed = keysDown();
        if (pressed & KEY_B) return false;
        if (pressed & KEY_R) {
            rescan = true;
            return false;
        }
        if ((pressed & KEY_A) && count > 0 && selected < count) {
            chosen = list[selected];
            return true;
        }
        if ((pressed & KEY_UP) && selected > 0) {
            selected--;
            if (selected < top) top = selected;
            redraw = true;
        }
        if ((pressed & KEY_DOWN) && selected + 1 < count) {
            selected++;
            if (selected > top + 7) top = selected - 7;
            redraw = true;
        }
        if (refreshTick++ % 30 == 0) {
            count = collectAps(list, kMaxScanAps);
            if (selected >= count) selected = count > 0 ? count - 1 : 0;
            if (top > selected) top = selected;
            redraw = true;
        }
        if (redraw) {
            redraw = false;
            consoleClear();
            std::printf("%d networks  A pick  R rescan\nB cancel\n\n", count);
            if (count == 0) {
                std::printf("Scanning...\n");
            } else {
                for (int i = top; i < top + 8 && i < count; i++) {
                    const Wifi_AccessPoint& ap = list[i];
                    std::printf("%c%.24s\n   %s %s\n", i == selected ? '>' : ' ', ap.ssid_len ? ap.ssid : "(hidden)",
                                kSignal[signalBars(ap.rssi)], Wifi_ApSecurityTypeString(ap.security_type));
                }
            }
        }
    }
}

// Connects to `ap` with `key` (WEP key / WPA2 passphrase, empty for open networks). Waits until associated or failed.
inline bool connect(Wifi_AccessPoint* ap, const char* key) {
    int rc;
    if (ap->security_type == AP_SECURITY_OPEN || !key || key[0] == '\0') {
        rc = Wifi_ConnectOpenAP(ap);
    } else {
        rc = Wifi_ConnectSecureAP(ap, key, std::strlen(key));
    }
    if (rc != 0) return false;
    int shown = -1;
    for (;;) {
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        if (keysDown() & KEY_B) {
            Wifi_DisconnectAP();
            return false;
        }
        const int status = Wifi_AssocStatus();
        if (status != shown) {
            shown = status;
            std::printf("%s\n", ASSOCSTATUS_STRINGS[status]);
        }
        if (status == ASSOCSTATUS_ASSOCIATED) return true;
        if (status == ASSOCSTATUS_CANNOTCONNECT) return false;
    }
}

#ifdef WIISTERO_EMULATOR_AP
// Test builds for melonDS only: its emulated access point (melonAP: open, channel 6, BSSID 00:F0:77:77:77:77).
inline bool connectEmulatorAp() {
    Wifi_AccessPoint ap{};
    const u8 bssid[6] = {0x00, 0xF0, 0x77, 0x77, 0x77, 0x77};
    std::memcpy(ap.bssid, bssid, sizeof bssid);
    ap.ssid_len = 7;
    std::memcpy(ap.ssid, "melonAP", 7);
    ap.channel = 6;
    ap.security_type = AP_SECURITY_OPEN;
    std::printf("melonDS test build:\nconnecting to melonAP\n");
    return connect(&ap, "");
}
#endif

inline void printIp() {
    const unsigned ip = Wifi_GetIP();
    std::printf("IP %u.%u.%u.%u\n", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
}

inline bool waitForRetry() {
    std::printf("\nA = try again, START = play offline\n");
    for (;;) {
        cothread_yield_irq(IRQ_VBLANK);
        scanKeys();
        const u32 pressed = keysDown();
        if (pressed & KEY_A) return true;
        if (pressed & KEY_START) return false;
    }
}

} // namespace detail

// Brings Wi-Fi up. Returns true when connected (dswifi is then adopted by the Wiistero platform layer), false if the
// player chose to play offline. Needs the console on the sub screen (consoleDemoInit) and, for remembering the network,
// fatInitDefault() to have been called. `forgetSaved` (hold SELECT at start-up in the demo) deletes the saved network.
inline bool run(bool forgetSaved = false) {
    using namespace detail;
    Keyboard* kb = keyboardDemoInit();
    (void)kb;
    keyboardHide();

    consoleClear();
    std::printf("Starting Wi-Fi...\n");
    if (!Wifi_InitDefault(INIT_ONLY)) {
        std::printf("Wi-Fi hardware init failed.\n");
        return false;
    }

#ifdef WIISTERO_EMULATOR_AP
    if (connectEmulatorAp()) {
        printIp();
        wiistero_nds_wifi_adopt();
        return true;
    }
    std::printf("melonAP connection failed.\n");
    return false;
#endif
    if (forgetSaved) forget();
    Saved saved;
    if (load(saved)) {
        std::printf("Saved network:\n%.30s\nB = choose another\n\n", saved.ssid);
        Wifi_AccessPoint ap{};
        if (scanForSaved(saved.ssid, ap) && connect(&ap, saved.key)) {
            printIp();
            wiistero_nds_wifi_adopt();
            return true;
        }
        std::printf("Could not join it.\n");
    }

    for (;;) {
        Wifi_AccessPoint ap{};
        bool rescan = false;
        if (!choose(ap, rescan)) {
            if (rescan) continue;
            if (!waitForRetry()) return false;
            continue;
        }

        Saved entry;
        consoleClear();
        keyboardShow();
        if (!ap.ssid_len) {
            std::printf("Hidden network.\nType its name:\n");
            if (!readLine(entry.ssid, sizeof entry.ssid)) return false;
            ap.ssid_len = static_cast<u8>(std::strlen(entry.ssid));
            std::memcpy(ap.ssid, entry.ssid, ap.ssid_len);
            ap.ssid[ap.ssid_len] = '\0';
        } else {
            std::snprintf(entry.ssid, sizeof entry.ssid, "%.*s", ap.ssid_len, ap.ssid);
        }
        if (ap.security_type != AP_SECURITY_OPEN) {
            std::printf("%.30s\nType the %s key and press Enter:\n", entry.ssid,
                    Wifi_ApSecurityTypeString(ap.security_type));
            if (!readLine(entry.key, sizeof entry.key)) return false;
        }
        keyboardHide();
        consoleClear();
        std::printf("Connecting to\n%.30s\n", entry.ssid);
        if (connect(&ap, entry.key)) {
            printIp();
            save(entry);
            wiistero_nds_wifi_adopt();
            return true;
        }
        std::printf("\nConnection failed (wrong key?).\n");
        if (!waitForRetry()) return false;
    }
}

} // namespace dswifi_setup
