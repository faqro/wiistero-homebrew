// Minimal Nintendo Wii U (WUT) example. Build with the devkitPPC toolchain:
//
//   cmake -S . -B build-wiiu -DCMAKE_TOOLCHAIN_FILE=toolchains/WiiUToolchain.cmake
//
// Put a CA bundle (e.g. Mozilla's cacert.pem) at sd:/wiistero/cacert.pem so wss:// relays verify.
// Press A on the GamePad to broadcast a message, HOME to exit.
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <vpad/input.h>
#include <whb/log.h>
#include <whb/log_cafe.h>
#include <whb/log_console.h>
#include <whb/proc.h>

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
    WHBProcInit();
    WHBLogCafeInit(); // the same lines in the emulator's / debugger's console
    WHBLogConsoleInit();
    VPADInit();

    WiisteroConfig config;
    config.appId = "wiistero-demo";             // same appId + room as the browser demo
    config.strategy = SignalingStrategy::Nostr;
    config.trickleIce = false;
    // WUT mounts the SD card at fs:/vol/external01 before main() runs.
    config.tls.caBundlePem = readFile("fs:/vol/external01/wiistero/cacert.pem");
    config.identityPath = "fs:/vol/external01/wiistero/identity.key"; // persistent userId across sessions
    config.limits.maxPeers = 4;

    Client client(config);
    if (!client.initialize()) {
        WHBLogPrintf("initialize failed: %s", client.lastError().c_str());
        WHBLogConsoleDraw();
        OSSleepTicks(OSSecondsToTicks(5));
        WHBLogConsoleFree();
        WHBProcShutdown();
        return 1;
    }
    auto room = client.joinRoom("demo");
    if (!room) {
        WHBLogConsoleFree();
        WHBProcShutdown();
        return 1;
    }
    WHBLogPrintf("Wiistero joined as %s", room->getPeerId().c_str());

    room->onPeerJoin([](const PeerEvent& e) { WHBLogPrintf("peer joined: %.8s", e.peerId.c_str()); });
    room->onPeerLeave([](const PeerEvent& e) { WHBLogPrintf("peer left:   %.8s", e.peerId.c_str()); });
    room->onError([](const ErrorInfo& e) { WHBLogPrintf("error: %s", e.code.c_str()); });

    Action chat = room->makeAction("chat");
    chat.onMessage([](const Payload& p, const PeerContext& ctx) {
        WHBLogPrintf("[%.6s] %s", ctx.peerId.c_str(), p.isText() ? p.text.c_str() : "(binary)");
    });

    while (WHBProcIsRunning()) {
        VPADStatus pad;
        VPADReadError padError = VPAD_READ_NO_SAMPLES;
        VPADRead(VPAD_CHAN_0, &pad, 1, &padError);
        if (padError == VPAD_READ_SUCCESS) {
            // The Wii U has no documented hardware RNG: mix controller state and timing into Wiistero's CSPRNG (see docs/platforms/wiiu.md in the core repository).
            uint32_t jitter[3] = {static_cast<uint32_t>(OSGetSystemTime()), pad.hold, static_cast<uint32_t>(pad.leftStick.x * 1e6f)};
            addEntropy(reinterpret_cast<const uint8_t*>(jitter), sizeof jitter);
            if (pad.trigger & VPAD_BUTTON_A) chat.send("hello from the Wii U");
        }

        client.update(); // callbacks run here, on the game thread
        WHBLogConsoleDraw();
        OSSleepTicks(OSMillisecondsToTicks(16)); // never blocks on networking
    }
    room->leave();
    client.shutdown();
    WHBLogConsoleFree();
    WHBProcShutdown();
    return 0;
}
