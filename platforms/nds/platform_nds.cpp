// Nintendo DS / DS Lite platform layer (devkitARM + calico + libnds + dswifi). EXPERIMENTAL.
//
// The DS has 4 MiB of RAM and a 67 MHz ARM9, and dswifi's socket stack is minimal (no poll/select, no getaddrinfo,
// IPv4 only). This module implements the Platform SPI on top of it; see docs/platforms/nds.md in the core repository.
extern "C" {
#include <dswifi9.h>
#include <nds.h>
}
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>

#include <mbedtls/platform_time.h>

#include "common/console.h"
#include "wiistero/spi/platform_cxx.hpp"

// Monotonic millisecond clock for mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT, see mbedtls_config.h).
extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) {
    return static_cast<mbedtls_ms_time_t>(tickGetCount() * 1000ull / TICK_FREQ);
}

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
bool gWifiUp = false;
std::mutex gResolveMutex; // gethostbyname() returns a static buffer

bool isWouldBlock(int err) { return err == EAGAIN || err == EWOULDBLOCK || err == EINPROGRESS || err == EALREADY; }

uint64_t mixIn(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}
} // namespace

// A game that brought Wi-Fi up itself (examples/arena/ds_wifi_setup.hpp: scan, pick a network, type its key; WPA2 works)
// tells the module so that it does not start the firmware's WFC connection, which needs the Nintendo settings.
extern "C" void wiistero_nds_wifi_adopt(void) { gWifiUp = true; }

bool networkInit() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    wiistero_console_set_random(wsp_core_random);
#endif
    // Without an adopted connection: blocks until the access point saved in the DS firmware's Wi-Fi settings (WFC;
    // open/WEP only) is joined. dswifi can be brought up only once per run, so Wi-Fi stays up after the last client shuts down.
    if (!gWifiUp) {
        if (!Wifi_InitDefault(WFC_CONNECT)) return false;
        gWifiUp = true;
    }
    gNetRefs++;
    return true;
}

void networkShutdown() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    if (gNetRefs > 0) gNetRefs--;
}

bool connectTcp(const std::string& host, uint16_t port, uint32_t /*timeoutMs*/, intptr_t& sock, std::string& error) {
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    in_addr_t numeric = inet_addr(host.c_str());
    if (numeric != INADDR_NONE) {
        addr.sin_addr.s_addr = numeric;
    } else {
        std::lock_guard<std::mutex> lock(gResolveMutex);
        hostent* he = gethostbyname(host.c_str());
        if (!he || !he->h_addr_list || !he->h_addr_list[0]) {
            error = "DNS resolution failed for " + host;
            return false;
        }
        std::memcpy(&addr.sin_addr.s_addr, he->h_addr_list[0], sizeof addr.sin_addr.s_addr);
    }
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        error = "socket() failed";
        return false;
    }
    // dswifi has no poll()/select(), so the connect cannot be waited on with a timeout: it blocks this helper thread
    // (the core calls connectTcp from one) and the socket is switched to non-blocking mode afterwards.
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) < 0) {
        ::closesocket(s);
        error = "TCP connect failed to " + host;
        return false;
    }
    int nonBlocking = 1;
    ::ioctl(s, FIONBIO, &nonBlocking);
    sock = static_cast<intptr_t>(s);
    return true;
}

int sockSend(intptr_t sock, const uint8_t* data, size_t len) {
    ssize_t n = ::send(static_cast<int>(sock), data, len, 0);
    if (n >= 0) return static_cast<int>(n);
    return isWouldBlock(errno) ? kWouldBlock : kSockError;
}

int sockRecv(intptr_t sock, uint8_t* buf, size_t cap) {
    ssize_t n = ::recv(static_cast<int>(sock), buf, cap, 0);
    if (n >= 0) return static_cast<int>(n);
    return isWouldBlock(errno) ? kWouldBlock : kSockError;
}

void sockClose(intptr_t sock) {
    ::shutdown(static_cast<int>(sock), SHUT_RDWR);
    ::closesocket(static_cast<int>(sock));
}

size_t gatherEntropy(uint8_t* out, size_t len) {
    // The DS has no hardware random number generator. This mixes the tick counter, the real-time clock, the display
    // beam position and CPU-timing jitter. It is weak on its own: games should feed button/touch timing and anything
    // else unpredictable to wiistero::addEntropy().
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x4E445300ull, tickGetCount());
    h = mixIn(h, static_cast<uint64_t>(std::time(nullptr)));
    h = mixIn(h, REG_VCOUNT);
    for (int i = 0; i < 1024; i++) {
        uint64_t a = tickGetCount();
        volatile uint32_t spin = 0;
        for (int k = 0; k < 7 + (i & 15); k++) spin += static_cast<uint32_t>(a) * 2654435761u;
        uint64_t b = tickGetCount();
        h = mixIn(h, (b - a) ^ (static_cast<uint64_t>(spin) << 17) ^ REG_VCOUNT);
    }
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    size_t written = 0;
    while (written < len) {
        h = mixIn(h, written + tickGetCount());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) { threadSleep(ms * 1000u); }

std::string systemCaBundlePem() { return {}; } // no PEM trust store for homebrew: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("nds")
