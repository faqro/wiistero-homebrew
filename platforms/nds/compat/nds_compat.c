/* POSIX pieces that dswifi/newlib lack and that mbedTLS and the WebRTC stack use. IPv4 only. */
#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

int inet_pton(int af, const char* src, void* dst) {
    if (af != AF_INET) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    unsigned parts[4];
    int consumed = 0;
    if (sscanf(src, "%u.%u.%u.%u%n", &parts[0], &parts[1], &parts[2], &parts[3], &consumed) != 4 || src[consumed] != '\0')
        return 0;
    unsigned char bytes[4];
    for (int i = 0; i < 4; i++) {
        if (parts[i] > 255) return 0;
        bytes[i] = (unsigned char)parts[i];
    }
    memcpy(dst, bytes, sizeof bytes);
    return 1;
}

const char* inet_ntop(int af, const void* src, char* dst, socklen_t size) {
    if (af != AF_INET) {
        errno = EAFNOSUPPORT;
        return NULL;
    }
    const unsigned char* b = (const unsigned char*)src;
    char text[INET_ADDRSTRLEN];
    int n = snprintf(text, sizeof text, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    if (n < 0 || (socklen_t)n >= size) {
        errno = ENOSPC;
        return NULL;
    }
    memcpy(dst, text, (size_t)n + 1);
    return dst;
}

/* clock_gettime(): newlib's version does not work on the DS, so libstdc++'s std::chrono::steady_clock returned a constant
 * (garbage) value and every Wiistero timeout, retry timer and heartbeat misbehaved. CLOCK_MONOTONIC comes from calico's
 * hardware tick counter (the same source as mbedtls_ms_time()); the other clocks use the real-time clock. */
#include <calico/system/tick.h>
#include <sys/time.h>
#include <time.h>

int clock_gettime(clockid_t clock, struct timespec* ts) {
    if (!ts) {
        errno = EINVAL;
        return -1;
    }
    if (clock == CLOCK_MONOTONIC) {
        const uint64_t ticks = tickGetCount();
        ts->tv_sec = (time_t)(ticks / TICK_FREQ);
        ts->tv_nsec = (long)((ticks % TICK_FREQ) * 1000000000ull / TICK_FREQ);
        return 0;
    }
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) return -1;
    ts->tv_sec = tv.tv_sec;
    ts->tv_nsec = tv.tv_usec * 1000L;
    return 0;
}
