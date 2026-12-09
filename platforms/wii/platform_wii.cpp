// Nintendo Wii platform layer (devkitPPC + libogc).
//
// STATUS: builds with devkitPPC, runs in the Dolphin emulator and passed the real-hardware release gate (see docs/platforms/wii.md in the core repository).
#include <gccore.h>
#include <network.h>
#include <ogc/es.h>
#include <ogc/lwp_watchdog.h>
#include <sys/filio.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <thread>

#include <mbedtls/platform_time.h>

#include "common/console.h"
#include "wiistero/spi/detached_thread.hpp"
#include "wiistero/spi/platform_cxx.hpp"

extern "C" void wiistero_wii_posix_init(void);
// libogc registers the "soc:" device behind POSIX socket()/bind()/poll() (used by libjuice and usrsctp) here; it is
// not declared in any header.
extern "C" int socInit(void);
extern "C" int socExit(void);

// Monotonic millisecond clock for mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT, see mbedtls_config.h). The PSA random source
// shared with the 3DS port is in platforms/common/console_mbedtls.cpp.
extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) { return static_cast<mbedtls_ms_time_t>(ticks_to_millisecs(gettime())); }

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
std::atomic<int> gNetState{0}; // 0 = not started, 1 = starting, 2 = ready, 3 = failed
std::mutex gResolveMutex;      // net_gethostbyname() is not re-entrant

constexpr uint32_t kNetReadyTimeoutMs = 30000;

// Non-blocking libogc sockets report negative errno values.
bool isWouldBlock(int rc) { return rc == -EAGAIN || rc == -EWOULDBLOCK || rc == -EINPROGRESS || rc == -EALREADY; }

uint64_t mixIn(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}
} // namespace

bool networkInit() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_wii_posix_init(); // pulls in the std::thread::detach() support from compat/wii_posix.c
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    // usrsctp's and libjuice's random numbers come from Wiistero's CSPRNG (see platforms/common/compat)
    wiistero_console_set_random(wsp_core_random);
#endif
    if (gNetRefs++ == 0) {
        gNetState = 1;
        // net_init() blocks until the IOS network stack is configured (can take many seconds), so it
        // runs on a helper thread; connectTcp() waits for it, keeping Client::initialize() non-blocking.
        wiistero_thread::DetachedThread netThread([] {
            for (int attempt = 0; attempt < 10; attempt++) {
                s32 rc = net_init();
                if (rc == 0) {
                    socInit(); // POSIX socket layer; the net_* API used by the signaling client does not need it
                    gNetState = 2;
                    return;
                }
                if (rc != -EAGAIN && rc != -EBUSY) break;
                usleep(500 * 1000);
            }
            gNetState = 3;
        });
        netThread.detach();
    }
    return true;
}

void networkShutdown() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_thread::reapFinished();
    if (gNetRefs > 0 && --gNetRefs == 0) {
        socExit();
        net_deinit();
        gNetState = 0;
    }
}

bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error) {
    uint32_t waited = 0;
    while (gNetState == 1 && waited < kNetReadyTimeoutMs) {
        usleep(50 * 1000);
        waited += 50;
    }
    if (gNetState != 2) {
        error = "Wii network not available";
        return false;
    }
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof addr);
    addr.sin_len = sizeof addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    {
        std::lock_guard<std::mutex> lock(gResolveMutex);
        hostent* he = net_gethostbyname(host.c_str());
        if (!he || he->h_addrtype != AF_INET || !he->h_addr_list || !he->h_addr_list[0]) {
            error = "DNS resolution failed for " + host;
            return false;
        }
        std::memcpy(&addr.sin_addr, he->h_addr_list[0], sizeof addr.sin_addr);
    }
    s32 s = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (s < 0) {
        error = "net_socket failed";
        return false;
    }
    (void)timeoutMs; // libogc's blocking connect has its own (IOS-side) timeout
    s32 rc = net_connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr);
    if (rc < 0) {
        net_close(s);
        error = "TCP connect failed to " + host;
        return false;
    }
    // Switch to non-blocking mode for the polling I/O in WsClient.
    u32 nonBlocking = 1;
    if (net_ioctl(s, FIONBIO, &nonBlocking) < 0) {
        net_close(s);
        error = "could not switch socket to non-blocking mode";
        return false;
    }
    sock = static_cast<intptr_t>(s);
    return true;
}

int sockSend(intptr_t sock, const uint8_t* data, size_t len) {
    s32 n = net_send(static_cast<s32>(sock), data, static_cast<s32>(len), 0);
    if (n >= 0) return n;
    return isWouldBlock(n) ? kWouldBlock : kSockError;
}

int sockRecv(intptr_t sock, uint8_t* buf, size_t cap) {
    s32 n = net_recv(static_cast<s32>(sock), buf, static_cast<s32>(cap), 0);
    if (n >= 0) return n;
    return isWouldBlock(n) ? kWouldBlock : kSockError;
}

void sockClose(intptr_t sock) { net_close(static_cast<s32>(sock)); }

size_t gatherEntropy(uint8_t* out, size_t len) {
    // The Wii exposes no documented hardware RNG to homebrew. Best effort: CPU-timing jitter, the
    // console's unique ID and the time base. Games SHOULD add entropy from user input timing through
    // wiistero::crypto::addEntropy() (see docs/platforms/wii.md in the core repository); this source only needs to be non-empty so that
    // mbedTLS can seed its DRBG, which then also mixes in everything added at runtime.
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x57494953ull, gettime());
    u32 deviceId = 0;
    if (ES_GetDeviceID(&deviceId) >= 0) h = mixIn(h, deviceId);
    for (int i = 0; i < 1024; i++) {
        uint64_t a = gettime();
        volatile uint32_t spin = 0;
        for (int k = 0; k < 7 + (i & 15); k++) spin += static_cast<uint32_t>(a) * 2654435761u;
        uint64_t b = gettime();
        h = mixIn(h, (b - a) ^ (static_cast<uint64_t>(spin) << 17));
    }
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    size_t written = 0;
    while (written < len) {
        h = mixIn(h, written + gettime());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) { usleep(ms * 1000); }

std::string systemCaBundlePem() { return {}; } // no trust store on the Wii: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("wii")
