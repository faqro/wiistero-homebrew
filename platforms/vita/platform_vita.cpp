// Sony PlayStation Vita platform layer (VitaSDK).
//
// STATUS: builds with VitaSDK and runs in the Vita3K emulator (see docs/platforms/vita.md in the core repository).
extern "C" {
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
}
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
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

extern "C" void wiistero_vita_compat_init(void);

// Memory handed to the SceNet module. 1 MiB is what the VitaSDK samples use. Raise it
// (-DWIISTERO_VITA_NET_BUFFER_SIZE=...) when many peer connections are open at once.
#ifndef WIISTERO_VITA_NET_BUFFER_SIZE
#define WIISTERO_VITA_NET_BUFFER_SIZE (1024 * 1024)
#endif

// Monotonic millisecond clock for mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT, see mbedtls_config.h). The PSA random source
// shared with the other console ports is in platforms/common/console_mbedtls.cpp.
extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) {
    return static_cast<mbedtls_ms_time_t>(sceKernelGetProcessTimeWide() / 1000);
}

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
void* gNetMemory = nullptr; // non-null only while Wiistero owns the SceNet module
bool gOwnsNet = false;
bool gOwnsNetCtl = false;
bool gLoadedNetModule = false;
std::mutex gResolveMutex;

bool isWouldBlock(int err) { return err == EAGAIN || err == EWOULDBLOCK || err == EINPROGRESS || err == EALREADY; }

uint64_t mixIn(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}

// A game that already brought the network up keeps ownership: sockets then work without our own sceNetInit().
bool socketsWork() {
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return false;
    ::close(s);
    return true;
}
} // namespace

bool networkInit() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_vita_compat_init(); // pulls in the shims of compat/vita_compat.c
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    // usrsctp's and libjuice's random numbers come from Wiistero's CSPRNG (see platforms/common/compat)
    wiistero_console_set_random(wsp_core_random);
#endif
    if (gNetRefs == 0) {
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) != SCE_SYSMODULE_LOADED) {
            if (sceSysmoduleLoadModule(SCE_SYSMODULE_NET) < 0) return false;
            gLoadedNetModule = true;
        }
        if (!socketsWork()) {
            void* memory = std::malloc(WIISTERO_VITA_NET_BUFFER_SIZE);
            SceNetInitParam param;
            param.memory = memory;
            param.size = WIISTERO_VITA_NET_BUFFER_SIZE;
            param.flags = 0;
            if (!memory || sceNetInit(&param) < 0) {
                std::free(memory);
                if (gLoadedNetModule) sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
                gLoadedNetModule = false;
                return false;
            }
            gNetMemory = memory;
            gOwnsNet = true;
        }
        gOwnsNetCtl = sceNetCtlInit() >= 0;
    }
    gNetRefs++;
    return true;
}

void networkShutdown() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    if (gNetRefs > 0 && --gNetRefs == 0) {
        if (gOwnsNetCtl) sceNetCtlTerm();
        gOwnsNetCtl = false;
        if (gOwnsNet) {
            sceNetTerm();
            std::free(gNetMemory);
            gNetMemory = nullptr;
            gOwnsNet = false;
        }
        if (gLoadedNetModule) {
            sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
            gLoadedNetModule = false;
        }
    }
}

bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error) {
    addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; // the Vita's network stack is IPv4 only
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
    // Connect without blocking so that the timeout can be honoured.
    int nonBlocking = 1;
    ::setsockopt(s, SOL_SOCKET, SO_NONBLOCK, &nonBlocking, sizeof nonBlocking);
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
    // The kernel's random number generator is the primary source. Games can still add input timing through
    // wiistero::addEntropy().
    size_t written = 0;
    while (written < len) {
        size_t chunk = len - written < 32 ? len - written : 32;
        if (sceKernelGetRandomNumber(out + written, chunk) < 0) break;
        written += chunk;
    }
    if (written == len) return written;
    // Fallback if the generator is unavailable: the process clock and the stack address. Weak on its own, but mbedTLS
    // mixes it with everything the game feeds to addEntropy().
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x56495441ull, sceKernelGetProcessTimeWide());
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    while (written < len) {
        h = mixIn(h, written + sceKernelGetProcessTimeWide());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) { sceKernelDelayThread(ms * 1000u); }

std::string systemCaBundlePem() { return {}; } // no PEM trust store for homebrew: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("vita")
