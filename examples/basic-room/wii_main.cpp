// Minimal Nintendo Wii (libogc) example. Build with the devkitPPC toolchain:
//
//   cmake -S examples -B build-wii-example -DCMAKE_TOOLCHAIN_FILE=cmake/WiiToolchain.cmake
//
// Put a CA bundle (e.g. Mozilla's cacert.pem) at sd:/wiistero/cacert.pem so wss:// relays verify.
// Press A to broadcast a message, HOME to exit.
#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#include <cstdio>
#include <string>

#include "wiistero/wiistero.hpp"

using namespace wiistero;

static void* xfb = nullptr;
static GXRModeObj* rmode = nullptr;

static std::string readFile(const char* path) {
    std::string out;
    if (FILE* f = std::fopen(path, "rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

int main() {
    VIDEO_Init();
    WPAD_Init();
    rmode = VIDEO_GetPreferredMode(nullptr);
    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    console_init(xfb, 20, 20, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    fatInitDefault();

    WiisteroConfig config;
    config.appId = "wiistero-demo";             // same appId + room as the browser demo
    config.strategy = SignalingStrategy::Nostr;
    config.trickleIce = false;
    config.tls.caBundlePem = readFile("sd:/wiistero/cacert.pem");
    config.identityPath = "sd:/wiistero/identity.key"; // persistent userId across sessions
    config.limits.maxPeers = 4;

    Client client(config);
    if (!client.initialize()) {
        std::printf("initialize failed: %s\n", client.lastError().c_str());
        return 1;
    }
    auto room = client.joinRoom("demo");
    if (!room) return 1;
    std::printf("Wiistero joined as %s\n", room->getPeerId().c_str());

    room->onPeerJoin([](const PeerEvent& e) { std::printf("peer joined: %.8s\n", e.peerId.c_str()); });
    room->onPeerLeave([](const PeerEvent& e) { std::printf("peer left:   %.8s\n", e.peerId.c_str()); });
    room->onError([](const ErrorInfo& e) { std::printf("error: %s\n", e.code.c_str()); });

    Action chat = room->makeAction("chat");
    chat.onMessage([](const Payload& p, const PeerContext& ctx) {
        std::printf("[%.6s] %s\n", ctx.peerId.c_str(), p.isText() ? p.text.c_str() : "(binary)");
    });

    while (true) {
        WPAD_ScanPads();
        // The Wii has no hardware RNG: mix controller state and timing into Wiistero's CSPRNG (see docs/platforms/wii.md in the core repository).
        u32 jitter[2] = {static_cast<u32>(gettime()), WPAD_ButtonsHeld(0)};
        addEntropy(reinterpret_cast<const uint8_t*>(jitter), sizeof jitter);
        u32 pressed = WPAD_ButtonsDown(0);
        if (pressed & WPAD_BUTTON_HOME) break;
        if (pressed & WPAD_BUTTON_A) chat.send("hello from the Wii");

        client.update();   // callbacks run here, on the game thread
        VIDEO_WaitVSync(); // never blocks on networking
    }
    room->leave();
    client.shutdown();
    return 0;
}
