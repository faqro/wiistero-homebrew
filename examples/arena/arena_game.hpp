// Wiistero Arena: the game logic shared by the Nintendo DS and desktop builds. No platform headers in here.
//
// Everyone in the arena is a dot on a 256x192 field (the DS top screen). Peers send their position over a Wiistero
// action (a WebRTC data channel) about 10 times a second while moving; every peer simulates only itself and draws the
// others from what they last said. Nothing a peer sends is trusted: packets are validated and positions clamped.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace arena {

constexpr int kWidth = 256;
constexpr int kHeight = 192;
constexpr int kRadius = 5;
constexpr int kSpeedPxPerSec = 90;
constexpr int kMaxPeers = 15;
constexpr uint32_t kSendIntervalMs = 100;  // fastest rate of state updates while moving
constexpr uint32_t kHeartbeatMs = 1000;    // state is re-sent this often even when idle
constexpr uint32_t kPeerTimeoutMs = 15000; // a silent peer is dropped (a closed connection drops it at once)
constexpr uint32_t kPulseMs = 600;
constexpr int kPulseMaxRadius = 40;

constexpr size_t kPacketSize = 14;
constexpr uint8_t kMagic[4] = {'W', 'A', 'R', '1'};

// One player's state as it crosses the network: magic(4) id(4) x(2) y(2) color(1) pulses(1), little endian.
struct State {
    uint32_t id = 0;
    int16_t x = kWidth / 2;
    int16_t y = kHeight / 2;
    uint8_t color = 0;
    uint8_t pulses = 0; // counts presses of the pulse button; wraps at 256
};

inline size_t encode(const State& s, uint8_t* out) {
    for (int i = 0; i < 4; i++) out[i] = kMagic[i];
    for (int i = 0; i < 4; i++) out[4 + i] = static_cast<uint8_t>(s.id >> (8 * i));
    out[8] = static_cast<uint8_t>(static_cast<uint16_t>(s.x));
    out[9] = static_cast<uint8_t>(static_cast<uint16_t>(s.x) >> 8);
    out[10] = static_cast<uint8_t>(static_cast<uint16_t>(s.y));
    out[11] = static_cast<uint8_t>(static_cast<uint16_t>(s.y) >> 8);
    out[12] = s.color;
    out[13] = s.pulses;
    return kPacketSize;
}

// Returns false for anything that is not a well-formed packet. Positions are clamped onto the field.
inline bool decode(const uint8_t* data, size_t len, State& out) {
    if (len != kPacketSize) return false;
    for (int i = 0; i < 4; i++)
        if (data[i] != kMagic[i]) return false;
    State s;
    s.id = static_cast<uint32_t>(data[4]) | static_cast<uint32_t>(data[5]) << 8 | static_cast<uint32_t>(data[6]) << 16 |
           static_cast<uint32_t>(data[7]) << 24;
    s.x = static_cast<int16_t>(std::clamp<int>(static_cast<int16_t>(data[8] | data[9] << 8), 0, kWidth - 1));
    s.y = static_cast<int16_t>(std::clamp<int>(static_cast<int16_t>(data[10] | data[11] << 8), 0, kHeight - 1));
    s.color = data[12] % 8;
    s.pulses = data[13];
    if (s.id == 0) return false;
    out = s;
    return true;
}

struct Peer {
    State state;
    std::string peerId; // Wiistero peer ID of the connection the state arrives on
    uint32_t lastSeenMs = 0;
    uint32_t pulseStartMs = 0;
    uint8_t pulsesSeen = 0;
    bool pulsing = false;
    uint32_t packets = 0;
};

struct Input {
    int dx = 0; // -1, 0, 1
    int dy = 0;
    bool pulse = false;
};

class World {
public:
    World(uint32_t id, uint8_t color) {
        me_.id = id ? id : 1;
        me_.color = color % 8;
    }

    // Advances the local player by dtMs of movement. Sub-pixel motion is kept so a slow frame rate doesn't slow the dot.
    void step(const Input& in, uint32_t dtMs, uint32_t nowMs) {
        remainderX_ += in.dx * kSpeedPxPerSec * static_cast<int>(dtMs);
        remainderY_ += in.dy * kSpeedPxPerSec * static_cast<int>(dtMs);
        int mx = remainderX_ / 1000;
        int my = remainderY_ / 1000;
        remainderX_ -= mx * 1000;
        remainderY_ -= my * 1000;
        me_.x = static_cast<int16_t>(std::clamp<int>(me_.x + mx, 0, kWidth - 1));
        me_.y = static_cast<int16_t>(std::clamp<int>(me_.y + my, 0, kHeight - 1));
        if (in.pulse) {
            me_.pulses++;
            pulseStartMs_ = nowMs;
            pulsing_ = true;
        }
        if (pulsing_ && nowMs - pulseStartMs_ >= kPulseMs) pulsing_ = false;
    }

    // Applies a packet from the network. Returns false if it was our own state coming back or the room is full.
    bool onPacket(const State& s, const std::string& peerId, uint32_t nowMs) {
        if (s.id == me_.id) return false;
        Peer* p = find(s.id);
        if (!p) {
            if (peers_.size() >= static_cast<size_t>(kMaxPeers)) return false;
            peers_.emplace_back();
            p = &peers_.back();
            p->pulsesSeen = s.pulses; // a newcomer's old pulses are not animated
        } else if (s.pulses != p->pulsesSeen) {
            p->pulsing = true;
            p->pulseStartMs = nowMs;
            p->pulsesSeen = s.pulses;
        }
        p->state = s;
        p->peerId = peerId;
        p->lastSeenMs = nowMs;
        p->packets++;
        return true;
    }

    void removePeer(const std::string& peerId) {
        peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.peerId == peerId; }),
                     peers_.end());
    }

    // Drops peers that have been silent for kPeerTimeoutMs and ends finished pulse animations.
    void prune(uint32_t nowMs) {
        peers_.erase(std::remove_if(peers_.begin(), peers_.end(),
                                    [&](const Peer& p) { return nowMs - p.lastSeenMs > kPeerTimeoutMs; }),
                     peers_.end());
        for (Peer& p : peers_)
            if (p.pulsing && nowMs - p.pulseStartMs >= kPulseMs) p.pulsing = false;
    }

    const State& me() const { return me_; }
    bool pulsing() const { return pulsing_; }
    uint32_t pulseStartMs() const { return pulseStartMs_; }
    const std::vector<Peer>& peers() const { return peers_; }

    // Radius of the expanding pulse ring for an animation that started elapsedMs ago.
    static int pulseRadius(uint32_t elapsedMs) {
        uint32_t t = std::min(elapsedMs, kPulseMs);
        return kRadius + static_cast<int>(static_cast<uint32_t>(kPulseMaxRadius - kRadius) * t / kPulseMs);
    }

private:
    Peer* find(uint32_t id) {
        for (Peer& p : peers_)
            if (p.state.id == id) return &p;
        return nullptr;
    }

    State me_;
    std::vector<Peer> peers_;
    int remainderX_ = 0;
    int remainderY_ = 0;
    uint32_t pulseStartMs_ = 0;
    bool pulsing_ = false;
};

} // namespace arena
