// Wiistero Arena networking: a Wiistero room, one action ("pos") that carries the 14-byte state packet.
// The same code runs on the DS (platforms/nds: dswifi sockets, libdatachannel) and on Windows (the hosted platform), so
// a DS and a PC meet in the same room over WebRTC, found through public Nostr relays.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "arena_game.hpp"
#include "wiistero/wiistero.hpp"

namespace arena {

class Session {
public:
    Session(uint32_t id, uint8_t color, wiistero::WiisteroConfig config)
        : world_(id, color), client_(std::move(config)) {}

    // Blocks while the platform brings its network up (on the DS: joining the saved Wi-Fi), then joins the room.
    bool open(const std::string& roomName, std::string& error) {
        wiistero::setLogLevel(std::getenv("ARENA_LOG_FILE") ? wiistero::LogLevel::Debug : wiistero::LogLevel::Info);
        wiistero::setLogHandler([this](wiistero::LogLevel, const std::string& message) {
            std::lock_guard<std::mutex> lock(logMutex_);
            lastLog_ = message; // handlers run on network threads
            const auto uptime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            const std::string stamped = "[" + std::to_string((uptime / 1000) % 100000) + "." + std::to_string(1000 + uptime % 1000).substr(1) + "] " + message;
            if (const char* path = std::getenv("ARENA_LOG_FILE")) { // desktop debugging: full log, one line per message
                if (FILE* f = std::fopen(path, "a")) {
                    std::fprintf(f, "%s\n", stamped.c_str());
                    std::fclose(f);
                }
            }
            history_.push_back(message);
            pending_.push_back(stamped);
            if (pending_.size() > 40) pending_.erase(pending_.begin());
            if (history_.size() > 10) history_.erase(history_.begin());
        });
        if (!client_.initialize()) {
            error = client_.lastError();
            return false;
        }
        room_ = client_.joinRoom(roomName);
        if (!room_) {
            error = "joinRoom failed";
            return false;
        }
        pos_ = room_->makeAction("pos");
        pos_.onBytes([this](const std::string& peerId, const uint8_t* data, size_t length) {
            State state;
            if (!decode(data, length, state)) {
                badPackets++;
                return;
            }
            packetsReceived++;
            world_.onPacket(state, peerId, nowMs_);
        });
        room_->onPeerJoin([this](const wiistero::PeerEvent&) { sendNow_ = true; }); // tell the newcomer where we are
        room_->onPeerLeave([this](const wiistero::PeerEvent& e) { world_.removePeer(e.peerId); });
        room_->onRelayState([this](const wiistero::RelayStateEvent& e) {
            relayStates_[e.url] = e.state;
            relaysConnected = relaysFailed = relaysTrying = 0;
            for (const auto& [url, state] : relayStates_) {
                if (state == wiistero::RelayState::Connected) relaysConnected++;
                if (state == wiistero::RelayState::Failed) relaysFailed++;
                if (state == wiistero::RelayState::Connecting) relaysTrying++;
            }
        });
        room_->onError([this](const wiistero::ErrorInfo& e) { lastError_ = e.code + ": " + e.message; });
        return true;
    }

    void update(const Input& input, uint32_t nowMs) {
        uint32_t dt = started_ ? std::min<uint32_t>(nowMs - lastMs_, 100) : 0;
        started_ = true;
        lastMs_ = nowMs;
        nowMs_ = nowMs;
        world_.step(input, dt, nowMs);

        if (room_) {
            client_.update(); // every handler above runs here, on this thread
            const State& me = world_.me();
            const bool changed = me.x != sent_.x || me.y != sent_.y || me.pulses != sent_.pulses;
            const uint32_t since = nowMs - lastSendMs_;
            if (sendNow_ || (changed && since >= kSendIntervalMs) || since >= kHeartbeatMs) {
                uint8_t packet[kPacketSize];
                encode(me, packet);
                if (pos_.send(packet, kPacketSize)) packetsSent++;
                sent_ = me;
                lastSendMs_ = nowMs;
                sendNow_ = false;
            }
        }
        world_.prune(nowMs);
    }

    void close() {
        if (room_) room_->leave();
        room_.reset();
        client_.shutdown();
    }

    World& world() { return world_; }
    const World& world() const { return world_; }
    size_t connectedPeers() const { return room_ ? room_->getPeers().size() : 0; }
    const std::string& lastError() const { return lastError_; }
    // Log messages not handed out yet (the DS forwards them to the emulator's debug output).
    std::vector<std::string> drainLog() {
        std::lock_guard<std::mutex> lock(logMutex_);
        std::vector<std::string> out;
        out.swap(pending_);
        return out;
    }
    std::vector<std::string> logHistory() const {
        std::lock_guard<std::mutex> lock(logMutex_);
        return history_;
    }
    std::string lastLog() const {
        std::lock_guard<std::mutex> lock(logMutex_);
        return lastLog_;
    }

    uint32_t packetsSent = 0;
    uint32_t packetsReceived = 0;
    uint32_t badPackets = 0;
    int relaysConnected = 0;
    int relaysFailed = 0;
    int relaysTrying = 0;

private:
    std::map<std::string, wiistero::RelayState> relayStates_;
    mutable std::mutex logMutex_;
    std::string lastLog_;
    std::vector<std::string> history_;
    std::vector<std::string> pending_;
    World world_;
    wiistero::Client client_;
    std::shared_ptr<wiistero::Room> room_;
    wiistero::Action pos_;
    State sent_;
    std::string lastError_;
    bool started_ = false;
    bool sendNow_ = true;
    uint32_t lastMs_ = 0;
    uint32_t nowMs_ = 0;
    uint32_t lastSendMs_ = 0;
};

// The configuration both front ends use: peers only meet inside the same app ID and room.
inline wiistero::WiisteroConfig makeConfig() {
    wiistero::WiisteroConfig config;
    config.appId = "wiistero-arena-demo";
    config.strategy = wiistero::SignalingStrategy::Nostr;
    config.limits.maxPeers = 4;
    config.persistentIdentity = false;
    // Two relays that carry ephemeral events and are not rate limited for free users; the default relay choice
    // (a hash of the app ID) differs in how many it uses on the DS and on the PC, and some of them reject or throttle.
    config.relay.urls = {"wss://nos.lol", "wss://relay.primal.net"};
    config.ice.verboseLogging = std::getenv("ARENA_LOG_FILE") != nullptr;
#ifdef WIISTERO_PLATFORM_NDS
#ifdef ARENA_VERBOSE_LOG
    config.ice.verboseLogging = true; // ICE/DTLS/SCTP details go to the log page and the emulator's debug output (a debug aid: heavy)
#endif
    config.relay.redundancy = 2;
    config.limits.maxPendingConnections = 1; // each pending peer is an ICE agent, a DTLS session and threads: one at a time on 4 MiB // one slow TLS handshake per relay on the DS's single 67 MHz core
#endif
    return config;
}

constexpr const char* kRoomName = "arena";

} // namespace arena
