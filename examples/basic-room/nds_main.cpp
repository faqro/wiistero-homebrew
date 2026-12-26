// Minimal Nintendo DS / DS Lite Wiistero client (BlocksDS). EXPERIMENTAL: this is the smoke test for the DS platform module.
//
// Joins the room on the relays and reports peers joining and leaving. Wi-Fi comes from the connection saved in the DS firmware settings.
// Put a CA bundle (e.g. Mozilla's cacert.pem) at fat:/wiistero/cacert.pem so wss:// relays verify.
// START exits.
#include <fat.h>
#include <nds.h>

#include <malloc.h>
#include <cstdio>
#include <string>

#include "wiistero/wiistero.hpp"

using namespace wiistero;

static std::string readFile(const char* path) {
    std::string out;
    if (FILE* f = std::fopen(path, "rb")) {
        char buf[2048];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

static void waitForStart() {
    for (;;) {
        scanKeys();
        if (keysDown() & KEY_START) return;
        cothread_yield_irq(IRQ_VBLANK);
    }
}

int main() {
    systemCounterSetup();
    irqEnable(IRQ_VBLANK);
    consoleDemoInit();
    std::printf("Wiistero DS (experimental)\nConnecting to Wi-Fi...\n");

    const bool fatOk = fatInitDefault();
    WiisteroConfig config;
    config.appId = "wiistero-demo";
    config.strategy = SignalingStrategy::Nostr;
    config.limits.maxPeers = 2;
    if (fatOk) config.tls.caBundlePem = readFile("fat:/wiistero/cacert.pem");

    Client client(config);
    if (!client.initialize()) {
        std::printf("initialize failed:\n%s\n\nSTART to exit.\n", client.lastError().c_str());
        waitForStart();
        return 1;
    }
    auto room = client.joinRoom("demo");
    if (!room) {
        std::printf("joinRoom failed\n");
        waitForStart();
        return 1;
    }
    std::printf("Joined as %.8s\n", room->getPeerId().c_str());
    room->onPeerJoin([](const PeerEvent& e) { std::printf("peer joined: %.8s\n", e.peerId.c_str()); });
    room->onPeerLeave([](const PeerEvent& e) { std::printf("peer left:   %.8s\n", e.peerId.c_str()); });
    room->onError([](const ErrorInfo& e) { std::printf("error: %s\n", e.code.c_str()); });

    for (;;) {
        scanKeys();
        if (keysDown() & KEY_START) break;
        client.update();
        cothread_yield_irq(IRQ_VBLANK); // lets lwIP and Wiistero cothreads run while waiting for VBlank
    }
    room->leave();
    client.shutdown();
    return 0;
}
