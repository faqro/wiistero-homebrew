// In-game Wi-Fi setup for the Nintendo DS, on dswifi's own scan/connect API (wfc.h). It does not use the Nintendo Wi-Fi
// Connection settings stored in the firmware (the WFC service is shut down, and those settings only cover open/WEP
// networks): it scans, lets the player pick a network and type its key on the touch keyboard (WEP and WPA/WPA2), connects,
// and remembers the network in fat:/wiistero/wifi.cfg so the next start connects by itself.
//
// Uses the bottom screen (text console + touch keyboard). Call before the game sets up its own video.
#pragma once

#include <dswifi9.h>
#include <fat.h>
#include <nds.h>
#include <wfc.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void wiistero_nds_wifi_adopt(void); // platforms/nds/platform_nds.cpp: Wi-Fi is already up

namespace dswifi_setup {

constexpr const char* kConfigDir = "fat:/wiistero";
constexpr const char* kConfigPath = "fat:/wiistero/wifi.cfg";

struct Saved {
    char ssid[WLAN_MAX_SSID_LEN + 1] = {};
    char key[64] = {};
};

namespace detail {

inline const char* const kSignal[] = {"[   ]", "[.  ]", "[.i ]", "[.iI]"};
inline const char* const kAuth[] = {"Open", "WEP", "WEP", "WEP", "WPA", "WPA2", "WPA", "WPA2"};
inline const char* const kStatus[] = {"Disconnected", "Searching...", "Associating...", "Obtaining IP address...",
                                      "Connected!"};

inline WlanBssAuthType authType(unsigned mask) {
    return mask ? static_cast<WlanBssAuthType>(31 - __builtin_clz(mask)) : WlanBssAuthType_Open;
}

// Reads a line typed on the touch keyboard (the console's stdin is wired to it). START cancels.
inline bool readLine(char* out, size_t cap, bool secretHint = false) {
    (void)secretHint;
    if (!fgets(out, static_cast<int>(cap), stdin)) return false;
    out[strcspn(out, "\n")] = 0;
    return true;
}

inline bool load(Saved& saved) {
    FILE* f = std::fopen(kConfigPath, "rb");
    if (!f) return false;
    char line[160];
    bool ok = false;
    if (std::fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        std::snprintf(saved.ssid, sizeof saved.ssid, "%s", line);
        saved.key[0] = 0;
        if (std::fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            std::snprintf(saved.key, sizeof saved.key, "%s", line);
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

// Scans; returns the access point list (owned by dswifi) or nullptr. A non-empty ssid limits the scan to that network.
inline WlanBssDesc* scan(unsigned& count, const char* ssid) {
    static WlanBssScanFilter filter;
    std::memset(&filter, 0, sizeof filter);
    filter.channel_mask = UINT32_MAX;
    std::memset(filter.target_bssid, 0xff, sizeof filter.target_bssid);
    if (ssid && *ssid) {
        filter.target_ssid_len = static_cast<u16>(std::strlen(ssid));
        std::memcpy(filter.target_ssid, ssid, filter.target_ssid_len);
    }
    if (!wfcBeginScan(&filter)) return nullptr;
    WlanBssDesc* list = nullptr;
    while (pmMainLoop() && !(list = wfcGetScanBssList(&count))) {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_B) return nullptr;
    }
    return count ? list : nullptr;
}

// Lets the player choose from the scan results. Returns nullptr on cancel (B) and sets rescan on R.
inline WlanBssDesc* choose(WlanBssDesc* list, unsigned count, bool& rescan) {
    int selected = 0, top = 0;
    bool redraw = true;
    rescan = false;
    while (pmMainLoop()) {
        swiWaitForVBlank();
        scanKeys();
        const u32 pressed = keysDown();
        if (pressed & KEY_A) return &list[selected];
        if (pressed & KEY_B) return nullptr;
        if (pressed & KEY_R) {
            rescan = true;
            return nullptr;
        }
        if ((pressed & KEY_UP) && selected > 0) {
            selected--;
            if (selected < top) top = selected;
            redraw = true;
        }
        if ((pressed & KEY_DOWN) && selected + 1 < static_cast<int>(count)) {
            selected++;
            if (selected > top + 7) top = selected - 7;
            redraw = true;
        }
        if (redraw) {
            redraw = false;
            consoleClear();
            iprintf("%u networks  A pick  R rescan\n\n", count);
            for (int i = top; i < top + 8 && i < static_cast<int>(count); i++) {
                const WlanBssDesc& ap = list[i];
                iprintf("%c%.24s\n   %s %s\n", i == selected ? '>' : ' ', ap.ssid_len ? ap.ssid : "(hidden)",
                        kSignal[wlanCalcSignalStrength(ap.rssi)], kAuth[authType(ap.auth_mask)]);
            }
        }
    }
    return nullptr;
}

// Connects to `ap` with `key` (WEP key / WPA passphrase, empty for open networks). Waits until associated or failed.
inline bool connect(WlanBssDesc* ap, const char* key) {
    static WlanAuthData auth; // must be in main RAM, not on the (DTCM) stack
    std::memset(&auth, 0, sizeof auth);
    ap->auth_type = authType(ap->auth_mask);
    const size_t len = std::strlen(key);
    if (ap->auth_type != WlanBssAuthType_Open) {
        if (ap->auth_type < WlanBssAuthType_WPA_PSK_TKIP) {
            if (len == WLAN_WEP_40_LEN) ap->auth_type = WlanBssAuthType_WEP_40;
            else if (len == WLAN_WEP_104_LEN) ap->auth_type = WlanBssAuthType_WEP_104;
            else if (len == WLAN_WEP_128_LEN) ap->auth_type = WlanBssAuthType_WEP_128;
            else return false;
            std::memcpy(auth.wep_key, key, len);
        } else {
            if (len < 1 || len >= 64) return false;
            iprintf("Deriving key, please wait...\n");
            wfcDeriveWpaKey(&auth, ap->ssid, ap->ssid_len, key, static_cast<unsigned>(len));
        }
    }
    if (!wfcBeginConnect(ap, &auth)) return false;
    int shown = -1;
    while (pmMainLoop()) {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_B) {
            Wifi_DisconnectAP();
            return false;
        }
        const int status = Wifi_AssocStatus();
        if (status != shown) {
            shown = status;
            iprintf("%s\n", kStatus[status]);
        }
        if (status == ASSOCSTATUS_ASSOCIATED) return true;
        if (status == ASSOCSTATUS_DISCONNECTED) return false;
    }
    return false;
}

#ifdef WIISTERO_EMULATOR_AP
// Test builds for melonDS only: its emulated access point (melonAP: open, channel 6, BSSID 00:F0:77:77:77:77) is not
// found by calico's short per-channel scan dwell, so connect to it directly.
inline bool connectEmulatorAp() {
    static WlanBssDesc ap;
    std::memset(&ap, 0, sizeof ap);
    const u8 bssid[6] = {0x00, 0xF0, 0x77, 0x77, 0x77, 0x77};
    std::memcpy(ap.bssid, bssid, sizeof bssid);
    ap.ssid_len = 7;
    std::memcpy(ap.ssid, "melonAP", 7);
    ap.ieee_caps = 0x0021;
    ap.ieee_basic_rates = 0x0003;
    ap.ieee_all_rates = 0x0003;
    ap.auth_mask = 1u << WlanBssAuthType_Open;
    ap.rssi = 25;
    ap.channel = 6;
    iprintf("melonDS test build:\nconnecting to melonAP\n");
    return connect(&ap, "");
}
#endif

inline void printIp() {
    const unsigned ip = Wifi_GetIP();
    iprintf("IP %u.%u.%u.%u\n", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
}

inline bool waitForRetry() {
    iprintf("\nA = try again, START = play offline\n");
    while (pmMainLoop()) {
        swiWaitForVBlank();
        scanKeys();
        const u32 pressed = keysDown();
        if (pressed & KEY_A) return true;
        if (pressed & KEY_START) return false;
    }
    return false;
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
    iprintf("Starting Wi-Fi...\n");
    if (!Wifi_InitDefault(INIT_ONLY)) {
        iprintf("Wi-Fi hardware init failed.\n");
        return false;
    }

#ifdef WIISTERO_EMULATOR_AP
    if (connectEmulatorAp()) {
        printIp();
        wiistero_nds_wifi_adopt();
        return true;
    }
    iprintf("melonAP connection failed.\n");
    return false;
#endif
    if (forgetSaved) forget();
    Saved saved;
    if (load(saved)) {
        iprintf("Saved network:\n%.30s\nB = choose another\n\n", saved.ssid);
        unsigned count = 0;
        WlanBssDesc* list = scan(count, saved.ssid);
        if (list) {
            for (unsigned i = 0; i < count; i++) {
                if (list[i].ssid_len == std::strlen(saved.ssid) && !std::memcmp(list[i].ssid, saved.ssid, list[i].ssid_len)) {
                    if (connect(&list[i], saved.key)) {
                        printIp();
                        wiistero_nds_wifi_adopt();
                        return true;
                    }
                    break;
                }
            }
        }
        iprintf("Could not join it.\n");
    }

    for (;;) {
        consoleClear();
        iprintf("Scanning for networks...\n(B = cancel)\n");
        unsigned count = 0;
        WlanBssDesc* list = scan(count, nullptr);
        if (!list) {
            iprintf("\nNo networks found.\n");
            if (!waitForRetry()) return false;
            continue;
        }
        bool rescan = false;
        WlanBssDesc* ap = choose(list, count, rescan);
        if (rescan) continue;
        if (!ap) {
            if (!waitForRetry()) return false;
            continue;
        }

        Saved entry;
        consoleClear();
        keyboardShow();
        if (!ap->ssid_len) {
            iprintf("Hidden network.\nType its name:\n");
            if (!readLine(entry.ssid, sizeof entry.ssid)) return false;
            ap->ssid_len = static_cast<u16>(std::strlen(entry.ssid));
            std::memcpy(ap->ssid, entry.ssid, ap->ssid_len);
        } else {
            std::snprintf(entry.ssid, sizeof entry.ssid, "%.*s", ap->ssid_len, ap->ssid);
        }
        const WlanBssAuthType type = authType(ap->auth_mask);
        if (type != WlanBssAuthType_Open) {
            iprintf("%.30s\nType the %s key and press Enter:\n", entry.ssid, kAuth[type]);
            if (!readLine(entry.key, sizeof entry.key)) return false;
        }
        keyboardHide();
        consoleClear();
        iprintf("Connecting to\n%.30s\n", entry.ssid);
        if (connect(ap, entry.key)) {
            printIp();
            save(entry);
            wiistero_nds_wifi_adopt();
            return true;
        }
        iprintf("\nConnection failed (wrong key?).\n");
        if (!waitForRetry()) return false;
    }
}

} // namespace dswifi_setup
