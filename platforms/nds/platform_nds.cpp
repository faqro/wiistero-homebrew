// Nintendo DS / DS Lite platform layer (BlocksDS + libnds + dswifi9). EXPERIMENTAL.
//
// The DS has 4 MiB of RAM and a 67 MHz ARM9. BlocksDS's dswifi9 is based on lwIP (with real poll/select/getaddrinfo).
// This module implements the Platform SPI on top of it; see docs/platforms/nds.md in the core repository.
extern "C" {
#include <dswifi9.h>
#include <nds.h>
void wiistero_nds_ensure_counter(void);
uint64_t wiistero_nds_now_ms(void);
}
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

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
    return static_cast<mbedtls_ms_time_t>(wiistero_nds_now_ms());
}

// libstdc++ in Wonderful Toolchain is built without _GLIBCXX_USE_CLOCK_MONOTONIC, so std::chrono::steady_clock::now()
// falls back to gettimeofday() (the DS RTC). Wrap it to read BlocksDS's monotonic 64-bit system counter (~2 us resolution).
// Under AAPCS32, steady_clock::time_point is an 8-byte non-scalar class returned via hidden sret pointer in r0.
extern "C" int64_t* __wrap__ZNSt6chrono3_V212steady_clock3nowEv(int64_t* out) {
    wiistero_nds_ensure_counter();
    const uint64_t freq = static_cast<uint64_t>(BUS_CLOCK / 64);
    const uint64_t ticks = systemCounterGetTicks();
    const int64_t ns = static_cast<int64_t>((ticks / freq) * 1000000000ull + ((ticks % freq) * 1000000000ull) / freq);
    if (out) *out = ns;
    return out;
}

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
bool gWifiUp = false;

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
    wiistero_nds_ensure_counter();
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    wiistero_console_set_random(wsp_core_random);
#endif
    // Without an adopted connection: blocks until the access point saved in the DS firmware's Wi-Fi settings (WFC;
    // open/WEP only) is joined. dswifi stays up after the last client shuts down.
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

bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error) {
    struct addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char portStr[16];
    std::snprintf(portStr, sizeof portStr, "%u", static_cast<unsigned>(port));
    struct addrinfo* res = nullptr;
    if (::getaddrinfo(host.c_str(), portStr, &hints, &res) != 0 || !res) {
        error = "DNS resolution failed for " + host;
        return false;
    }
    int s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s < 0) {
        ::freeaddrinfo(res);
        error = "socket() failed";
        return false;
    }
    unsigned long nonBlocking = 1;
    ::ioctl(s, FIONBIO, &nonBlocking);
    int rc = ::connect(s, res->ai_addr, res->ai_addrlen);
    ::freeaddrinfo(res);
    if (rc < 0) {
        if (!isWouldBlock(errno)) {
            ::closesocket(s);
            error = "TCP connect failed to " + host;
            return false;
        }
        struct pollfd pfd{};
        pfd.fd = s;
        pfd.events = POLLOUT;
        int waitMs = timeoutMs > 0 ? static_cast<int>(timeoutMs) : 15000;
        int pr = ::poll(&pfd, 1, waitMs);
        if (pr <= 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            ::closesocket(s);
            error = pr == 0 ? ("TCP connect timed out to " + host) : ("TCP connect failed to " + host);
            return false;
        }
        int soErr = 0;
        socklen_t len = sizeof soErr;
        if (::getsockopt(s, SOL_SOCKET, SO_ERROR, &soErr, &len) == 0 && soErr != 0) {
            ::closesocket(s);
            error = "TCP connect failed to " + host;
            return false;
        }
    }
    sock = static_cast<intptr_t>(s);
    return true;
}

int sockSend(intptr_t sock, const uint8_t* data, size_t len) {
    int n = ::send(static_cast<int>(sock), data, len, 0);
    if (n >= 0) return n;
    return isWouldBlock(errno) ? kWouldBlock : kSockError;
}

int sockRecv(intptr_t sock, uint8_t* buf, size_t cap) {
    int n = ::recv(static_cast<int>(sock), buf, cap, 0);
    if (n >= 0) return n;
    return isWouldBlock(errno) ? kWouldBlock : kSockError;
}

void sockClose(intptr_t sock) {
    ::shutdown(static_cast<int>(sock), SHUT_RDWR);
    ::closesocket(static_cast<int>(sock));
}

size_t gatherEntropy(uint8_t* out, size_t len) {
    // The DS has no hardware random number generator. This mixes the 64-bit system counter, real-time clock, display
    // beam position and CPU-timing jitter. Games should also feed button/touch timing to wiistero::addEntropy().
    wiistero_nds_ensure_counter();
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x4E445300ull, systemCounterGetTicks());
    h = mixIn(h, static_cast<uint64_t>(std::time(nullptr)));
    h = mixIn(h, REG_VCOUNT);
    for (int i = 0; i < 1024; i++) {
        uint64_t a = systemCounterGetTicks();
        volatile uint32_t spin = 0;
        for (int k = 0; k < 7 + (i & 15); k++) spin += static_cast<uint32_t>(a) * 2654435761u;
        uint64_t b = systemCounterGetTicks();
        h = mixIn(h, (b - a) ^ (static_cast<uint64_t>(spin) << 17) ^ REG_VCOUNT);
    }
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    size_t written = 0;
    while (written < len) {
        h = mixIn(h, written + systemCounterGetTicks());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) {
    wiistero_nds_ensure_counter();
    usleep(ms * 1000u);
}

std::string systemCaBundlePem() { return {}; } // no PEM trust store for homebrew: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("nds")
