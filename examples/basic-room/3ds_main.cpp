// Minimal Nintendo 3DS (libctru) example. Build with the devkitARM toolchain:
//
//   cmake -S . -B build-3ds -DCMAKE_TOOLCHAIN_FILE=cmake/3DSToolchain.cmake \
//         -DWIISTERO_BUILD_TESTS=OFF -DWIISTERO_BUILD_TOOLS=OFF
//   cmake --build build-3ds        (produces examples/basic_room_3ds.3dsx)
//
// Put a CA bundle (e.g. Mozilla's cacert.pem) at sdmc:/3ds/wiistero/cacert.pem so wss:// relays verify.
// Press A to broadcast a message, START to exit.
#include <3ds.h>

#include <cstdio>
#include <string>

#include "wiistero/wiistero.hpp"

using namespace wiistero;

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
    gfxInitDefault();
    consoleInit(GFX_TOP, nullptr);

    WiisteroConfig config;
    config.appId = "wiistero-demo";                  // same appId + room as the browser demo
    config.strategy = SignalingStrategy::Nostr;
    config.trickleIce = false;
    config.tls.caBundlePem = readFile("sdmc:/3ds/wiistero/cacert.pem");
    config.identityPath = "sdmc:/3ds/wiistero/identity.key"; // persistent userId across sessions
    config.limits.maxPeers = 4;

    Client client(config);
    if (!client.initialize()) {
        std::printf("initialize failed: %s\n", client.lastError().c_str());
        std::printf("Press START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        gfxExit();
        return 1;
    }
    auto room = client.joinRoom("demo");
    if (!room) {
        gfxExit();
        return 1;
    }
    std::printf("Wiistero joined as %s\n", room->getPeerId().c_str());

    room->onPeerJoin([](const PeerEvent& e) { std::printf("peer joined: %.8s\n", e.peerId.c_str()); });
    room->onPeerLeave([](const PeerEvent& e) { std::printf("peer left:   %.8s\n", e.peerId.c_str()); });
    room->onError([](const ErrorInfo& e) { std::printf("error: %s\n", e.code.c_str()); });

    Action chat = room->makeAction("chat");
    chat.onMessage([](const Payload& p, const PeerContext& ctx) {
        std::printf("[%.6s] %s\n", ctx.peerId.c_str(), p.isText() ? p.text.c_str() : "(binary)");
    });

    while (aptMainLoop()) {
        hidScanInput();
        u32 pressed = hidKeysDown();
        if (pressed & KEY_START) break;
        if (pressed & KEY_A) chat.send("hello from the 3DS");

        client.update();   // callbacks run here, on the game thread
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank(); // never blocks on networking
    }
    room->leave();
    client.shutdown();
    gfxExit();
    return 0;
}
