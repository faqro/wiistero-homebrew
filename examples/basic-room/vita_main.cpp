// Minimal PlayStation Vita example. Build with VitaSDK:
//
//   cmake -S . -B build-vita -DCMAKE_TOOLCHAIN_FILE=toolchains/VitaToolchain.cmake
//   cmake --build build-vita        (produces examples/basic_room_vita.vpk)
//
// Put a CA bundle (e.g. Mozilla's cacert.pem) at ux0:data/wiistero/cacert.pem so wss:// relays verify.
// Press CROSS to broadcast a message, START to exit.
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>

#include <cstdio>
#include <string>

#include "debugScreen.h"

#include "wiistero/wiistero.hpp"

using namespace wiistero;

// newlib's heap: the default is too small for TLS and WebRTC buffers.
extern "C" {
unsigned int _newlib_heap_size_user = 128 * 1024 * 1024;
}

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

static unsigned int buttons() {
    SceCtrlData pad;
    return sceCtrlPeekBufferPositive(0, &pad, 1) > 0 ? pad.buttons : 0;
}

int main() {
    psvDebugScreenInit();
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    WiisteroConfig config;
    config.appId = "wiistero-demo";                  // same appId + room as the browser demo
    config.strategy = SignalingStrategy::Nostr;
    config.trickleIce = false;
    config.tls.caBundlePem = readFile("ux0:data/wiistero/cacert.pem");
    config.identityPath = "ux0:data/wiistero/identity.key"; // persistent userId across sessions
    config.limits.maxPeers = 4;

    Client client(config);
    if (!client.initialize()) {
        psvDebugScreenPrintf("initialize failed: %s\n", client.lastError().c_str());
        psvDebugScreenPrintf("Press START to exit.\n");
        while (!(buttons() & SCE_CTRL_START)) sceKernelDelayThread(16000);
        return 1;
    }
    auto room = client.joinRoom("demo");
    if (!room) return 1;
    psvDebugScreenPrintf("Wiistero joined as %s\n", room->getPeerId().c_str());

    room->onPeerJoin([](const PeerEvent& e) { psvDebugScreenPrintf("peer joined: %.8s\n", e.peerId.c_str()); });
    room->onPeerLeave([](const PeerEvent& e) { psvDebugScreenPrintf("peer left:   %.8s\n", e.peerId.c_str()); });
    room->onError([](const ErrorInfo& e) { psvDebugScreenPrintf("error: %s\n", e.code.c_str()); });

    Action chat = room->makeAction("chat");
    chat.onMessage([](const Payload& p, const PeerContext& ctx) {
        psvDebugScreenPrintf("[%.6s] %s\n", ctx.peerId.c_str(), p.isText() ? p.text.c_str() : "(binary)");
    });

    unsigned int previous = 0;
    for (;;) {
        unsigned int held = buttons();
        unsigned int pressed = held & ~previous;
        previous = held;
        if (pressed & SCE_CTRL_START) break;
        if (pressed & SCE_CTRL_CROSS) chat.send("hello from the Vita");

        client.update();            // callbacks run here, on the game thread
        sceKernelDelayThread(16000); // never blocks on networking
    }
    room->leave();
    client.shutdown();
    return 0;
}
