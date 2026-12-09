// Nintendo Wii U platform layer (devkitPPC + WUT).
//
// STATUS: builds with devkitPPC and WUT; see docs/platforms/wiiu.md in the core repository for what has been verified and where.
#include <coreinit/core.h>
#include <coreinit/systeminfo.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <nn/ac.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/iosupport.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <string>

#include <mbedtls/platform_time.h>

#include "common/console.h"
#include "wiistero/spi/platform_cxx.hpp"

extern "C" void wiistero_wiiu_threads_init(void);
// libwut registers the "soc:" device behind POSIX socket()/connect()/poll() (used by libjuice and usrsctp) when the
// application starts (__init_wut_socket); these are the two halves of that, which WUT declares in no header.
extern "C" void socket_lib_init(void);
extern "C" void socket_lib_finish(void);
extern "C" void __wut_socket_init_devoptab(void);
extern "C" void __wut_socket_fini_devoptab(void);

// Monotonic millisecond clock for mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT, see mbedtls_config.h). The PSA random source
// shared with the other console ports is in platforms/common/console_mbedtls.cpp.
extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) {
    return static_cast<mbedtls_ms_time_t>(OSTicksToMilliseconds(OSGetSystemTime()));
}

namespace wiistero_spi {

namespace {
std::mutex gNetMutex;
int gNetRefs = 0;
bool gOwnsSockets = false; // true only while Wiistero started the socket library (WUT's default start-up skipped)
std::mutex gResolveMutex;

constexpr uint32_t kNetReadyTimeoutMs = 30000;

bool isWouldBlock(int err) { return err == EAGAIN || err == EWOULDBLOCK || err == EINPROGRESS || err == EALREADY; }

uint64_t mixIn(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}

void sleepTicksMs(uint32_t ms) { OSSleepTicks(OSMillisecondsToTicks(ms)); }

// WUT starts a connection to the access point asynchronously when the application starts (ACConnectAsync), so the
// first TCP connection waits here (on the helper thread that calls connectTcp(), never in networkInit()).
bool waitForNetwork() {
    uint32_t waited = 0;
    for (;;) {
        BOOL connected = FALSE;
        NNResult rc = ACIsApplicationConnected(&connected);
        // A failing query is not proof of a missing network: let the connect attempt decide.
        if (NNResult_IsFailure(rc) || connected) return true;
        if (waited >= kNetReadyTimeoutMs) return false;
        sleepTicksMs(100);
        waited += 100;
    }
}
} // namespace

bool networkInit() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    wiistero_wiiu_threads_init(); // pulls in the thread-creation hook from compat/wiiu_threads.c
    wiistero_console_mbedtls_init(); // pulls in the PSA random source (common/console_mbedtls.cpp)
#ifdef WIISTERO_HAVE_LIBDATACHANNEL
    // usrsctp's and libjuice's random numbers come from Wiistero's CSPRNG (see platforms/common/compat)
    wiistero_console_set_random(wsp_core_random);
#endif
    if (gNetRefs == 0 && FindDevice("soc:") < 0) {
        // The game replaced WUT's default socket start-up (__init_wut_socket): bring the network up ourselves, and
        // take it down again on the last networkShutdown().
        socket_lib_init();
        __wut_socket_init_devoptab();
        ACInitialize();
        ACConnectAsync();
        gOwnsSockets = true;
    }
    gNetRefs++;
    return true;
}

void networkShutdown() {
    std::lock_guard<std::mutex> lock(gNetMutex);
    if (gNetRefs > 0 && --gNetRefs == 0 && gOwnsSockets) {
        ACClose();
        ACFinalize();
        __wut_socket_fini_devoptab();
        socket_lib_finish();
        gOwnsSockets = false;
    }
}

bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error) {
    if (!waitForNetwork()) {
        error = "Wii U network not available";
        return false;
    }
    addrinfo hints;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; // nsysnet is IPv4 only
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    {
        std::lock_guard<std::mutex> lock(gResolveMutex);
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
            error = "DNS resolution failed for " + host;
            return false;
        }
    }
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        freeaddrinfo(res);
        error = "socket() failed";
        return false;
    }
    // Connect without blocking so that the timeout can be honoured (nsysnet's blocking connect has a long one).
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
    // The Wii U exposes no documented hardware RNG to homebrew. Best effort: CPU-timing jitter, the time bases and
    // addresses. Games SHOULD add entropy from user input timing through wiistero::addEntropy() (see docs/platforms/wiiu.md in the core repository);
    // this source only needs to be non-empty so that mbedTLS can seed its DRBG, which then also mixes in everything
    // added at runtime.
    static uint64_t counter = 0;
    uint64_t h = mixIn(0x57494955ull, OSGetSystemTime());
    h = mixIn(h, static_cast<uint64_t>(OSGetTime()));
    h = mixIn(h, OSGetCoreId());
    for (int i = 0; i < 1024; i++) {
        uint64_t a = OSGetSystemTime();
        volatile uint32_t spin = 0;
        for (int k = 0; k < 7 + (i & 15); k++) spin += static_cast<uint32_t>(a) * 2654435761u;
        uint64_t b = OSGetSystemTime();
        h = mixIn(h, (b - a) ^ (static_cast<uint64_t>(spin) << 17));
    }
    h = mixIn(h, ++counter);
    h = mixIn(h, reinterpret_cast<uintptr_t>(&h));
    size_t written = 0;
    while (written < len) {
        h = mixIn(h, written + OSGetSystemTime());
        for (int i = 0; i < 8 && written < len; i++) out[written++] = static_cast<uint8_t>(h >> (8 * i));
    }
    return written;
}

void sleepMs(uint32_t ms) { sleepTicksMs(ms); }

std::string systemCaBundlePem() { return {}; } // the system trust store (NSSL) is not exposed as PEM: supply TlsConfig::caBundlePem

} // namespace wiistero_spi

WIISTERO_SPI_DEFINE_PLATFORM("wiiu")
