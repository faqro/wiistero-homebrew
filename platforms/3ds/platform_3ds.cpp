// Nintendo 3DS platform layer (devkitARM + libctru).
//
// STATUS: builds with devkitARM, runs in the Azahar emulator and passed the real-hardware release gate (see docs/platforms/3ds.md in the core repository).
extern "C" {
#include <3ds/os.h>
#include <3ds/result.h>
#include <3ds/services/ps.h>
#include <3ds/services/soc.h>
#include <3ds/svc.h>
#include <3ds/types.h>
}
#include <arpa/inet.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/iosupport.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include <mbedtls/platform_time.h>

#include "common/console.h"
#include "wiistero/spi/platform_cxx.hpp"

extern "C" void wiistero_3ds_threads_init(void);

// The socket service needs a page-aligned buffer; 1 MiB is what libctru's own examples use. Raise it
// (-DWIISTERO_3DS_SOC_BUFFER_SIZE=...) when many peer connections are open at once; it must be a multiple of 0x1000.
#ifndef WIISTERO_3DS_SOC_BUFFER_SIZE
#define WIISTERO_3DS_SOC_BUFFER_SIZE 0x100000
#endif

// Monotonic millisecond clock for mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT, see mbedtls_config.h). The PSA random source
// shared with the Wii port is in platforms/common/console_mbedtls.cpp.
extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) {
    return static_cast<mbedtls_ms_time_t>(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000));
}

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
void* gSocBuffer = nullptr; // non-null only while Wiistero owns the socket service
std::mutex gResolveMutex;

std::mutex gEntropyMutex;
bool gPsReady = false;

bool isWouldBlock(int err) { return err == EAGAIN || err == EWOULDBLOCK || err == EINPROGRESS || err == EALREADY; }

uint64_t mixIn(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}

// The PS service is the 3DS's hardware random number generator. It stays open for the life of the process, because
// entropy can be requested before networkInit() and after networkShutdown().
bool psAvailable() {
    std::lock_guard<std::mutex> lock(gEntropyMutex);
    if (!gPsReady) {
        gPsReady = R_SUCCEEDED(psInit());
        if (gPsReady) std::atexit([] { psExit(); });
    }
    return gPsReady;
}
} // namespace

bool networkInit() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_3ds_threads_init(); // pulls in the thread-creation hook from compat/ctru_threads.c
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    // usrsctp's and libjuice's random numbers come from Wiistero's CSPRNG (see platforms/common/compat)
    wiistero_console_set_random(wsp_core_random);
#endif
    if (gNetRefs == 0) {
        // A game that already called socInit() keeps ownership of the service: it stays up when we shut down.
        if (FindDevice("soc:") < 0) {
            void* buffer = memalign(0x1000, WIISTERO_3DS_SOC_BUFFER_SIZE);
            if (!buffer) return false;
            if (R_FAILED(socInit(static_cast<u32*>(buffer), WIISTERO_3DS_SOC_BUFFER_SIZE))) {
                std::free(buffer);
                return false;
            }
            gSocBuffer = buffer;
        }
    }
    gNetRefs++;
    return true;
}

void networkShutdown() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    if (gNetRefs > 0 && --gNetRefs == 0 && gSocBuffer) {
        socExit();
        std::free(gSocBuffer);
        gSocBuffer = nullptr;
    }
}

bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error) {
    addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; // the 3DS network stack is IPv4 only
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    {
        std::lock_guard<std::mutex> lock(gResolveMutex);
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
            error = "DNS resolution failed for " + host;
            return false;
        }
    }
    int s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s < 0) {
        freeaddrinfo(res);
        error = "socket() failed";
        return false;
    }
    // Connect without blocking so that the timeout can be honoured (libctru's blocking connect has none).
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    int rc = ::connect(s, res->ai_addr, res->ai_addrlen);
    int err = rc < 0 ? errno : 0;
    freeaddrinfo(res);
    if (rc < 0) {
        if (!isWouldBlock(err)) {
            ::close(s);
            error = "TCP connect failed to " + host;
            return false;
        }
        pollfd pfd;
        pfd.fd = s;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        int ready = ::poll(&pfd, 1, static_cast<int>(timeoutMs));
        int soError = 0;
        socklen_t len = sizeof soError;
        if (ready <= 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) ||
            (::getsockopt(s, SOL_SOCKET, SO_ERROR, &soError, &len) == 0 && soError != 0)) {
            ::close(s);
            error = ready == 0 ? "TCP connect timed out to " + host : "TCP connect failed to " + host;
            return false;
        }
    }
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

void sockClose(intptr_t sock) { ::close(static_cast<int>(sock)); }

size_t gatherEntropy(uint8_t* out, size_t len) {
    // The PS service's hardware generator is the primary source. Games can still add input timing through
    // wiistero::addEntropy().
    if (psAvailable()) {
        size_t written = 0;
        while (written < len) {
            size_t chunk = len - written < 256 ? len - written : 256;
            if (R_FAILED(PS_GenerateRandomBytes(out + written, chunk))) break;
            written += chunk;
        }
        if (written == len) return written;
    }
    // Fallback if the service is unavailable: CPU-timing jitter, the tick counter and the wall clock. Weak on its
    // own, but mbedTLS mixes it with everything the game feeds to addEntropy().
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x33445300ull, svcGetSystemTick());
    h = mixIn(h, osGetTime());
    for (int i = 0; i < 1024; i++) {
        uint64_t a = svcGetSystemTick();
        volatile uint32_t spin = 0;
        for (int k = 0; k < 7 + (i & 15); k++) spin += static_cast<uint32_t>(a) * 2654435761u;
        uint64_t b = svcGetSystemTick();
        h = mixIn(h, (b - a) ^ (static_cast<uint64_t>(spin) << 17));
    }
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    size_t written = 0;
    while (written < len) {
        h = mixIn(h, written + svcGetSystemTick());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) { svcSleepThread(static_cast<s64>(ms) * 1000000); }

std::string systemCaBundlePem() { return {}; } // no PEM trust store for homebrew: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("3ds")
