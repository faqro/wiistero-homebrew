// Wiistero Arena for the desktop (Windows console). Plays against the Nintendo DS build, or against another copy.
//
//   arena [options]
//     WASD / arrow keys  move      Space  pulse      Esc or Q  quit
//     --room NAME        room to join (default "arena"; the DS uses the default)
//     --bot              move on its own and pulse now and then (for testing without a keyboard)
//     --seconds N        quit after N seconds and print a one-line summary
//     --selftest         check the packet format and exit
#define NOMINMAX
#include "arena_net.hpp" // first: pulls in winsock2.h before windows.h

#include <iphlpapi.h>
#include <psapi.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace arena;
using Clock = std::chrono::steady_clock;

constexpr int kCols = 64;
constexpr int kRows = 24;
constexpr uint32_t kFrameMs = 33;

struct Options {
    std::string room = kRoomName;
    bool bot = false;
    int seconds = 0;
    bool selfTest = false;
};

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--bot") {
            o.bot = true;
        } else if (a == "--selftest") {
            o.selfTest = true;
        } else if (a == "--room" && i + 1 < argc) {
            o.room = argv[++i];
        } else if (a == "--seconds" && i + 1 < argc) {
            o.seconds = std::atoi(argv[++i]);
        } else {
            return false;
        }
    }
    return true;
}

// The console window is a hidden pseudo-window under Windows Terminal: compare against its root owner too.
bool consoleHasFocus() {
    HWND console = GetConsoleWindow();
    HWND foreground = GetForegroundWindow();
    return console && foreground && (foreground == console || foreground == GetAncestor(console, GA_ROOTOWNER));
}
bool keyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

Input readKeyboard(bool& quit, bool& pulseHeld) {
    Input in;
    if (!consoleHasFocus()) return in;
    if (keyDown(VK_ESCAPE) || keyDown('Q')) quit = true;
    in.dx = ((keyDown('D') || keyDown(VK_RIGHT)) ? 1 : 0) - ((keyDown('A') || keyDown(VK_LEFT)) ? 1 : 0);
    in.dy = ((keyDown('S') || keyDown(VK_DOWN)) ? 1 : 0) - ((keyDown('W') || keyDown(VK_UP)) ? 1 : 0);
    bool space = keyDown(VK_SPACE);
    in.pulse = space && !pulseHeld;
    pulseHeld = space;
    return in;
}

// Walks in a square and pulses every few seconds.
Input botInput(uint32_t nowMs, uint32_t phaseMs, bool& pulsedThisCycle) {
    Input in;
    uint32_t t = (nowMs + phaseMs) % 6000;
    if (t < 1500) in.dx = 1;
    else if (t < 3000) in.dy = 1;
    else if (t < 4500) in.dx = -1;
    else in.dy = -1;
    bool pulseWindow = t < 100;
    in.pulse = pulseWindow && !pulsedThisCycle;
    pulsedThisCycle = pulseWindow;
    return in;
}

struct Usage {
    double fps = 0;
    double cpuPercent = 0;
    double workingSetMb = 0;
};

uint64_t fileTimeToUs(const FILETIME& ft) {
    return ((static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime) / 10;
}

uint64_t processCpuUs() {
    FILETIME creation, exit, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user);
    return fileTimeToUs(kernel) + fileTimeToUs(user);
}

void render(const Session& session, const Usage& usage, const std::string& status, uint32_t nowMs) {
    std::vector<std::string> grid(kRows, std::string(kCols, '.'));
    auto put = [&](int px, int py, char c) {
        int cx = px * kCols / kWidth, cy = py * kRows / kHeight;
        if (cx >= 0 && cx < kCols && cy >= 0 && cy < kRows) grid[cy][cx] = c;
    };
    auto drawRing = [&](int px, int py, int radius) {
        for (int k = 0; k < 24; k++) {
            double a = k * 3.14159265 / 12;
            put(px + static_cast<int>(std::lround(std::cos(a) * radius)), py + static_cast<int>(std::lround(std::sin(a) * radius)), 'o');
        }
    };
    int index = 0;
    for (const Peer& p : session.world().peers()) {
        if (p.pulsing) drawRing(p.state.x, p.state.y, World::pulseRadius(nowMs - p.pulseStartMs));
        put(p.state.x, p.state.y, static_cast<char>('A' + (index++ % 26)));
    }
    const State& me = session.world().me();
    if (session.world().pulsing()) drawRing(me.x, me.y, World::pulseRadius(nowMs - session.world().pulseStartMs()));
    put(me.x, me.y, '@');

    std::string out = "\x1b[H";
    out += "+" + std::string(kCols, '-') + "+\n";
    for (const auto& row : grid) out += "|" + row + "|\n";
    out += "+" + std::string(kCols, '-') + "+\n";
    char line[160];
    std::snprintf(line, sizeof line, "FPS %5.1f   CPU %5.1f %%   RAM %6.1f MB (working set)   %s", usage.fps,
                  usage.cpuPercent, usage.workingSetMb, status.c_str());
    out += std::string(line) + "\x1b[K\n";
    std::snprintf(line, sizeof line, "players %zu (connected %zu, relays %d)   tx %u rx %u bad %u   WASD/arrows move, Space pulse, Esc quit",
                  session.world().peers().size() + 1, session.connectedPeers(), session.relaysConnected, session.packetsSent, session.packetsReceived,
                  session.badPackets);
    out += std::string(line) + "\x1b[K\n";
    index = 0;
    for (const Peer& p : session.world().peers()) {
        std::snprintf(line, sizeof line, "  %c  %.12s  (%3d,%3d)  last heard %4u ms ago", 'A' + (index++ % 26), p.peerId.c_str(),
                      p.state.x, p.state.y, nowMs - p.lastSeenMs);
        out += std::string(line) + "\x1b[K\n";
    }
    if (!session.lastError().empty()) out += "last error: " + session.lastError() + "\x1b[K\n";
    out += "log: " + session.lastLog() + "\x1b[K\n";
    out += "\x1b[J";
    std::fwrite(out.data(), 1, out.size(), stdout);
    std::fflush(stdout);
}

int selfTest() {
    State s;
    s.id = 0xA1B2C3D4u;
    s.x = 200;
    s.y = 100;
    s.color = 5;
    s.pulses = 250;
    uint8_t buf[kPacketSize];
    encode(s, buf);
    State r;
    bool ok = decode(buf, kPacketSize, r) && r.id == s.id && r.x == s.x && r.y == s.y && r.color == s.color && r.pulses == s.pulses;
    uint8_t bad[kPacketSize];
    std::memcpy(bad, buf, sizeof bad);
    bad[0] = 'X';
    ok = ok && !decode(bad, kPacketSize, r) && !decode(buf, kPacketSize - 1, r);
    std::memcpy(bad, buf, sizeof bad);
    bad[8] = 0xFF; bad[9] = 0x7F; bad[10] = 0x00; bad[11] = 0x80; // x = 32767, y = -32768
    ok = ok && decode(bad, kPacketSize, r) && r.x == kWidth - 1 && r.y == 0;
    std::memcpy(bad, buf, sizeof bad);
    bad[4] = bad[5] = bad[6] = bad[7] = 0; // id 0 is reserved
    ok = ok && !decode(bad, kPacketSize, r);

    World w(1, 0);
    ok = ok && w.onPacket(s, "peer", 1000) && w.peers().size() == 1;
    State same = w.me();
    ok = ok && !w.onPacket(same, "me", 1000); // our own state coming back
    w.prune(1000 + kPeerTimeoutMs + 1);
    ok = ok && w.peers().empty();
    w.onPacket(s, "peer", 5000);
    w.removePeer("peer");
    ok = ok && w.peers().empty();
    w.step(Input{1, 0, false}, 1000, 0);
    ok = ok && w.me().x == kWidth / 2 + kSpeedPxPerSec;
    std::printf(ok ? "arena selftest: ok\n" : "arena selftest: FAILED\n");
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseArgs(argc, argv, options)) {
        std::fprintf(stderr, "usage: arena [--room NAME] [--bot] [--seconds N] [--selftest]\n");
        return 2;
    }
    if (options.selfTest) return selfTest();

    std::random_device rd;
    uint32_t id = rd() | 1;
    wiistero::WiisteroConfig config = makeConfig();
    const std::string turnUrl = configuredTurnUrl();
    if (!turnUrl.empty()) {
        std::string turnStatus;
        std::printf("Fetching TURN credentials...\n");
        config.ice.additionalServers = fetchTurnServers(config.tls, turnUrl, turnStatus);
        std::printf("%s\n", turnStatus.c_str());
    }
    Session session(id, static_cast<uint8_t>(id >> 7), std::move(config));
    std::string error;
    std::printf("Joining room \"%s\" through the Nostr relays...\n", options.room.c_str());
    if (!session.open(options.room, error)) {
        std::fprintf(stderr, "arena: %s\n", error.c_str());
        return 1;
    }

    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    GetConsoleMode(out, &mode);
    SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    std::printf("\x1b[2J\x1b[?25l");

    const auto start = Clock::now();
    auto now = [&] { return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()); };
    uint32_t nextFrame = 0;
    uint32_t windowStart = 0;
    uint32_t frames = 0;
    uint64_t windowCpuUs = processCpuUs();
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    Usage usage;
    bool quit = false;
    bool pulseHeld = false;
    bool botPulsed = false;
    const uint32_t phase = id % 6000;
    const std::string status = "room " + options.room + (options.bot ? "  [bot]" : "");

    while (!quit) {
        uint32_t t = now();
        if (options.seconds && t >= static_cast<uint32_t>(options.seconds) * 1000) break;
        Input input = options.bot ? botInput(t, phase, botPulsed) : readKeyboard(quit, pulseHeld);
        session.update(input, t);
        frames++;
        if (t - windowStart >= 500) {
            uint64_t cpu = processCpuUs();
            usage.fps = frames * 1000.0 / (t - windowStart);
            usage.cpuPercent = 100.0 * static_cast<double>(cpu - windowCpuUs) / (1000.0 * (t - windowStart)) / si.dwNumberOfProcessors;
            PROCESS_MEMORY_COUNTERS pmc{};
            GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc);
            usage.workingSetMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
            windowStart = t;
            windowCpuUs = cpu;
            frames = 0;
        }
        render(session, usage, status, t);
        nextFrame += kFrameMs;
        uint32_t after = now();
        if (nextFrame > after) {
            std::this_thread::sleep_for(std::chrono::milliseconds(nextFrame - after));
        } else {
            nextFrame = after;
        }
    }
    std::printf("\x1b[?25h\n");
    session.close();
    std::printf("arena: players=%zu tx=%u rx=%u bad=%u\n", session.world().peers().size() + 1, session.packetsSent,
                session.packetsReceived, session.badPackets);
    return 0;
}
