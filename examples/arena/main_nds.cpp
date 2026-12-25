// Wiistero Arena for the Nintendo DS / DS Lite. EXPERIMENTAL.
//
// Top screen: the arena. Bottom screen: system usage (frame rate, CPU, memory) and the peers heard from.
//   D-pad  move        A  pulse        START  quit
//
// Wi-Fi is set up in the game (scan, pick a network, type the key; remembered in fat:/wiistero/wifi.cfg; hold SELECT at
// start-up to forget it). Players find each other through Nostr relays and
// connect over WebRTC, so the other player can be anywhere (a DS or the Windows build). If fat:/wiistero/cacert.pem
// exists (Mozilla CA bundle) relay certificates are verified; without it they are not.
#include <dswifi9.h>
#include <fat.h>
#include <nds.h>

#include <malloc.h>
#include <netdb.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "arena_net.hpp"
#include "ds_wifi_setup.hpp"

using wiistero::WiisteroConfig;

namespace {

using namespace arena;

constexpr u32 kMainRamBase = 0x02000000;
constexpr u32 kMainRamSize = 4 * 1024 * 1024;
constexpr u32 kStatsIntervalMs = 500;

u16 gFrame[kWidth * kHeight]; // drawn in RAM, copied to VRAM in the vertical blank to avoid tearing

u16 gPalette[8];

u32 nowMs() { return static_cast<u32>(tickGetCount() * 1000ull / TICK_FREQ); }

void setupPalette() {
    const u8 rgb[8][3] = {{31, 8, 8},  {8, 28, 8},  {10, 14, 31}, {31, 28, 6},
                          {26, 10, 28}, {6, 28, 28}, {31, 16, 4},  {24, 24, 24}};
    for (int i = 0; i < 8; i++) gPalette[i] = RGB15(rgb[i][0], rgb[i][1], rgb[i][2]) | BIT(15);
}

inline void plot(int x, int y, u16 c) {
    if (static_cast<unsigned>(x) < kWidth && static_cast<unsigned>(y) < kHeight) gFrame[y * kWidth + x] = c;
}

void disc(int cx, int cy, int r, u16 c) {
    for (int dy = -r; dy <= r; dy++) {
        int span = 0;
        while ((span + 1) * (span + 1) + dy * dy <= r * r) span++;
        for (int dx = -span; dx <= span; dx++) plot(cx + dx, cy + dy, c);
    }
}

void ring(int cx, int cy, int r, u16 c) {
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        plot(cx + x, cy + y, c); plot(cx - x, cy + y, c); plot(cx + x, cy - y, c); plot(cx - x, cy - y, c);
        plot(cx + y, cy + x, c); plot(cx - y, cy + x, c); plot(cx + y, cy - x, c); plot(cx - y, cy - x, c);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

void drawArena(const World& world, u32 now) {
    const u16 background = RGB15(2, 2, 5) | BIT(15);
    const u16 grid = RGB15(5, 5, 9) | BIT(15);
    // CPU fill rather than DMA: DMA bypasses the ARM9 data cache, which would leave stale lines over the fresh frame.
    u32* words = reinterpret_cast<u32*>(gFrame);
    const u32 fill = background | (static_cast<u32>(background) << 16);
    for (size_t i = 0; i < sizeof gFrame / 4; i++) words[i] = fill;
    for (int x = 0; x < kWidth; x += 32)
        for (int y = 0; y < kHeight; y++) plot(x, y, grid);
    for (int y = 0; y < kHeight; y += 32)
        for (int x = 0; x < kWidth; x++) plot(x, y, grid);

    for (const Peer& p : world.peers()) {
        u16 color = gPalette[p.state.color];
        if (p.pulsing) ring(p.state.x, p.state.y, World::pulseRadius(now - p.pulseStartMs), color);
        disc(p.state.x, p.state.y, kRadius, color);
    }
    const State& me = world.me();
    if (world.pulsing()) ring(me.x, me.y, World::pulseRadius(now - world.pulseStartMs()), gPalette[me.color]);
    disc(me.x, me.y, kRadius + 1, RGB15(31, 31, 31) | BIT(15));
    disc(me.x, me.y, kRadius - 1, gPalette[me.color]);
}

// The arena only needs redrawing when something on it moved or is animating: drawing and copying 96 KiB each frame would take
// a third of the ARM9, which the network threads (TLS, DTLS, ICE) badly need.
u32 arenaSignature(const World& world) {
    u32 h = 2166136261u;
    auto mix = [&h](u32 v) { h = (h ^ v) * 16777619u; };
    const State& me = world.me();
    mix(static_cast<u32>(me.x) | static_cast<u32>(me.y) << 16);
    mix(me.color | (world.pulsing() ? 0x100u : 0u));
    for (const Peer& p : world.peers()) {
        mix(static_cast<u32>(p.state.x) | static_cast<u32>(p.state.y) << 16);
        mix(p.state.color | (p.pulsing ? 0x100u : 0u));
    }
    return h;
}

void printRow(int row, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void printRow(int row, const char* fmt, ...) {
    char line[48];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    iprintf("\x1b[%d;0H%-32.32s", row, line);
}

// System-wide CPU load. A thread at the lowest priority only runs when every other thread (the game and Wiistero's
// network threads) is blocked, and counts; the load is the share of that idle count that is missing. The idle rate is
// measured once at start-up with nothing else running.
volatile u32 gIdleCount = 0;
alignas(8) u8 gIdleStack[512];
Thread gIdleThread;
u32 gIdleRate = 1; // counts per millisecond when the system is idle

int idleMain(void*) {
    for (;;) {
        gIdleCount = gIdleCount + 1;
        threadYield(); // the network threads share this priority and would starve otherwise
    }
}

void startIdleMeter() {
    threadPrepare(&gIdleThread, idleMain, nullptr, &gIdleStack[sizeof gIdleStack], THREAD_MIN_PRIO);
    threadStart(&gIdleThread);
    threadSleep(200 * 1000);
    gIdleRate = std::max<u32>(gIdleCount / 200, 1);
}

// One plain HTTP request to gstatic.com over dswifi, to prove the Internet works. Returns the status code, or a negative
// number: -1 DNS, -2 socket/connect, -3 send, -4 no answer in 10 s, -5 not HTTP. Runs before the Wiistero client starts,
// because dswifi's gethostbyname() is not thread safe.
int httpPing(const char* host) {
    hostent* he = gethostbyname(host);
    if (!he || !he->h_addr_list || !he->h_addr_list[0]) return -1;
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -2;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(80);
    std::memcpy(&addr.sin_addr.s_addr, he->h_addr_list[0], sizeof addr.sin_addr.s_addr);
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) < 0) {
        closesocket(s);
        return -2;
    }
    int nonBlocking = 1;
    ioctl(s, FIONBIO, &nonBlocking);
    char request[96];
    const int len = std::snprintf(request, sizeof request, "HEAD / HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", host);
    if (send(s, request, len, 0) != len) {
        closesocket(s);
        return -3;
    }
    char reply[32] = {};
    int got = 0, result = -4;
    for (int waited = 0; waited < 10000 && got < 12; waited += 20) {
        const int n = recv(s, reply + got, sizeof reply - 1 - got, 0);
        if (n > 0) got += n;
        else if (n == 0) break;
        else threadSleep(20 * 1000);
    }
    if (got >= 12) result = (std::strncmp(reply, "HTTP/1.", 7) == 0) ? std::atoi(reply + 9) : -5;
    closesocket(s);
    return result;
}

struct Usage {
    u32 fps = 0;
    u32 cpuPercent = 0;
};

int gPingStatus = 0; // 0 = not tried
std::string gTurnStatus = "TURN: off";

void drawStats(const Session& session, const Usage& usage, const char* ipText, const char* status) {
    const struct mallinfo mi = mallinfo();
    const u32 imageKb = (reinterpret_cast<u32>(getHeapStart()) - kMainRamBase) / 1024;
    const u32 heapTotal = static_cast<u32>(getHeapLimit() - getHeapStart());
    const u32 heapUsedKb = static_cast<u32>(mi.uordblks) / 1024;
    const u32 heapFreeKb = (heapTotal - static_cast<u32>(mi.uordblks)) / 1024;

    int row = 0;
    printRow(row++, "WIISTERO ARENA  (DS, exp.)");
    {
        const long long t = static_cast<long long>(wiistero::unixTime());
        printRow(row++, "%s", ipText);
        printRow(row++, "UTC %02lld:%02lld:%02lld", (t / 3600) % 24, (t / 60) % 60, t % 60);
    }
    printRow(row++, "----- system usage ----------");
    printRow(row++, "Frame rate  %3lu FPS", static_cast<unsigned long>(usage.fps));
    printRow(row++, "CPU (ARM9)  %3lu %%", static_cast<unsigned long>(usage.cpuPercent));
    printRow(row++, "RAM total   %lu KB", static_cast<unsigned long>(kMainRamSize / 1024));
    printRow(row++, " program    %lu KB", static_cast<unsigned long>(imageKb));
    printRow(row++, " heap used  %lu KB", static_cast<unsigned long>(heapUsedKb));
    printRow(row++, " heap free  %lu KB", static_cast<unsigned long>(heapFreeKb));
    printRow(row++, "----- network ---------------");
    printRow(row++, "%s", status);
    if (gPingStatus > 0) printRow(row++, "gstatic.com HTTP %d", gPingStatus);
    else if (gPingStatus < 0) printRow(row++, "gstatic.com failed (%d)", gPingStatus);
    else printRow(row++, "gstatic.com: not tried");
    printRow(row++, "%s", gTurnStatus.c_str());
    printRow(row++, "connected %u  tx %lu rx %lu", static_cast<unsigned>(session.connectedPeers()),
             static_cast<unsigned long>(session.packetsSent), static_cast<unsigned long>(session.packetsReceived));
    printRow(row++, "Players: %u (you + %u)", static_cast<unsigned>(session.world().peers().size() + 1),
             static_cast<unsigned>(session.world().peers().size()));
    printRow(row++, "relays ok %d fail %d try %d", session.relaysConnected, session.relaysFailed, session.relaysTrying);
    std::string note = session.lastError().empty() ? session.lastLog() : session.lastError();
    for (int i = 0; i < 3; i++) {
        printRow(row++, "%s", note.size() > static_cast<size_t>(i) * 31 ? note.c_str() + i * 31 : "");
    }
    while (row < 24) printRow(row++, "%s", "");
}

// L toggles this page: the newest log messages, wrapped over the whole bottom screen.
void drawLog(const Session& session) {
    std::vector<std::string> lines;
    for (const std::string& m : session.logHistory()) {
        for (size_t i = 0; i < m.size(); i += 31) lines.push_back(m.substr(i, 31));
    }
    int row = 0;
    printRow(row++, "-- log (L = back) --");
    const size_t first = lines.size() > 23 ? lines.size() - 23 : 0;
    for (size_t i = first; i < lines.size(); i++) printRow(row++, "%s", lines[i].c_str());
    while (row < 24) printRow(row++, "%s", "");
}

std::string readFile(const char* path) {
    std::string out;
    if (FILE* f = std::fopen(path, "rb")) {
        char buf[2048];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

} // namespace

int main() {
    consoleDemoInit(); // sub screen text console
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    const int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    u16* vram = bgGetGfxPtr(bg);
    setupPalette();

    iprintf("\n Wiistero Arena (experimental)\n\n Measuring idle CPU...\n");
    startIdleMeter();

    const bool haveFat = fatInitDefault();
    scanKeys();
    const bool wifiOk = dswifi_setup::run(haveFat && (keysHeld() & KEY_SELECT));
    consoleClear();
    if (wifiOk) {
        iprintf(" Pinging gstatic.com...\n");
        gPingStatus = httpPing("gstatic.com");
    }
    iprintf(wifiOk ? " Joining the room through the\n relays...\n" : " Offline: playing solo.\n");
    WiisteroConfig config = makeConfig();
    config.tls.verifyPeer = false;
    if (haveFat) {
        config.tls.caBundlePem = readFile("fat:/wiistero/cacert.pem");
        config.tls.verifyPeer = !config.tls.caBundlePem.empty();
    }

    const u32 seed = static_cast<u32>(std::time(nullptr)) ^ static_cast<u32>(tickGetCount() * 2654435761ull);
    wiistero::addEntropy(reinterpret_cast<const uint8_t*>(&seed), sizeof seed);
    if (wifiOk) {
        const std::string turnUrl = configuredTurnUrl();
        if (!turnUrl.empty()) {
            iprintf(" Fetching TURN credentials...\n");
            config.ice.additionalServers = fetchTurnServers(config.tls, turnUrl, gTurnStatus);
            nocashMessage(gTurnStatus.c_str());
        }
    }
    const bool verified = config.tls.verifyPeer;
    Session session(seed | 1, static_cast<uint8_t>((seed >> 5) % 8), std::move(config));
    std::string error;
    const bool online = wifiOk && session.open(kRoomName, error);
    char ipText[32];
    if (online) {
        in_addr mask{}, gateway{};
        const in_addr ip = Wifi_GetIPInfo(&gateway, &mask, nullptr, nullptr);
        const unsigned char* b = reinterpret_cast<const unsigned char*>(&ip.s_addr);
        std::snprintf(ipText, sizeof ipText, "Wi-Fi IP %u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    } else {
        std::snprintf(ipText, sizeof ipText, "OFFLINE (solo)");
    }
    const std::string status = online ? std::string(verified ? "relays: verified TLS" : "relays: TLS unverified")
                                      : error.substr(0, 31);
    consoleClear();

    bool showLog = false;
    u32 lastSignature = 0;
    bool firstFrame = true;
    Usage usage;
    u32 windowStart = nowMs();
    u32 frames = 0;
    u32 windowIdle = gIdleCount;

    for (;;) {
        scanKeys();
        const u32 held = keysHeld();
        const u32 down = keysDown();
        if (down & KEY_START) break;
        if (down & KEY_L) showLog = !showLog;

        Input input;
        input.dx = ((held & KEY_RIGHT) ? 1 : 0) - ((held & KEY_LEFT) ? 1 : 0);
        input.dy = ((held & KEY_DOWN) ? 1 : 0) - ((held & KEY_UP) ? 1 : 0);
        input.pulse = (down & KEY_A) != 0;

        const u32 now = nowMs();
        session.update(input, now);
        const u32 signature = arenaSignature(session.world());
        const bool redraw = signature != lastSignature || session.world().pulsing();
        if (redraw) {
            drawArena(session.world(), now);
            lastSignature = signature;
        }

        for (const std::string& line : session.drainLog()) nocashMessage(line.c_str()); // melonDS prints these
        frames++;
        if (now - windowStart >= kStatsIntervalMs) {
            const u32 span = now - windowStart;
            usage.fps = (frames * 1000 + span / 2) / span;
            const u32 idle = gIdleCount - windowIdle;
            const u32 idlePercent = std::min<u32>(100, static_cast<u32>(static_cast<u64>(idle) * 100 / (static_cast<u64>(gIdleRate) * span)));
            usage.cpuPercent = 100 - idlePercent;
            windowStart = now;
            windowIdle = gIdleCount;
            frames = 0;
            if (showLog) drawLog(session);
            else drawStats(session, usage, ipText, status.c_str());
        }

        if (redraw || firstFrame) {
            DC_FlushRange(gFrame, sizeof gFrame); // DMA reads RAM directly, not the data cache 
            swiWaitForVBlank();
            dmaCopyWords(3, gFrame, vram, sizeof gFrame);
            firstFrame = false;
        } else {
            swiWaitForVBlank();
        }
    }
    session.close();
    return 0;
}