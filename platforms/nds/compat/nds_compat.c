/* POSIX pieces that BlocksDS/picolibc lack: clock_gettime() and a lazy system-counter init helper.
 *
 * libnds9's clock_gettime() is a stub returning ENOSYS, so CLOCK_MONOTONIC is implemented on top of BlocksDS's
 * 64-bit system counter (Timer 2, BUS_CLOCK / 64 ~= 523.656 kHz, ~2 us resolution); the other clocks use gettimeofday().
 * (inet_pton() and inet_ntop() are provided directly by BlocksDS's lwIP-based dswifi9.) */
#include <errno.h>
#include <nds/system_counter.h>
#include <nds/timers.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define WIISTERO_NDS_COUNTER_FREQ ((uint64_t)(BUS_CLOCK / 64))

/* picolibc exposes CLOCK_MONOTONIC (4) only under _POSIX_MONOTONIC_CLOCK or _GNU_SOURCE. */
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC (4)
#endif

void wiistero_nds_ensure_counter(void) {
    static int initialized = 0;
    if (!initialized && (TIMER_CR(LIBNDS_TIMER_SYSTEM_COUNTER) & TIMER_ENABLE) == 0) {
        systemCounterSetup();
    }
    initialized = 1;
}

uint64_t wiistero_nds_now_ms(void) {
    wiistero_nds_ensure_counter();
    return (systemCounterGetTicks() * 1000ull) / WIISTERO_NDS_COUNTER_FREQ;
}

/* Linked with --wrap=clock_gettime to override libnds9's ENOSYS stub without a duplicate-symbol error. */
int __wrap_clock_gettime(clockid_t clock, struct timespec* ts) {
    if (!ts) {
        errno = EINVAL;
        return -1;
    }
    if (clock == CLOCK_MONOTONIC
#ifdef CLOCK_MONOTONIC_RAW
        || clock == CLOCK_MONOTONIC_RAW
#endif
#ifdef CLOCK_MONOTONIC_COARSE
        || clock == CLOCK_MONOTONIC_COARSE
#endif
    ) {
        wiistero_nds_ensure_counter();
        const uint64_t ticks = systemCounterGetTicks();
        ts->tv_sec = (time_t)(ticks / WIISTERO_NDS_COUNTER_FREQ);
        ts->tv_nsec = (long)(((ticks % WIISTERO_NDS_COUNTER_FREQ) * 1000000000ull) / WIISTERO_NDS_COUNTER_FREQ);
        return 0;
    }
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) return -1;
    ts->tv_sec = tv.tv_sec;
    ts->tv_nsec = tv.tv_usec * 1000L;
    return 0;
}

/* picolibc declares nanosleep() but libnds9 does not implement it; usrsctp's timer thread calls it. */
int nanosleep(const struct timespec* req, struct timespec* rem) {
    if (!req || req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    wiistero_nds_ensure_counter();
    int64_t totalUs = (int64_t)req->tv_sec * 1000000LL + (req->tv_nsec + 999L) / 1000L;
    while (totalUs > 0) {
        useconds_t chunk = totalUs > 500000LL ? 500000u : (useconds_t)totalUs;
        usleep(chunk);
        totalUs -= chunk;
    }
    if (rem) {
        rem->tv_sec = 0;
        rem->tv_nsec = 0;
    }
    return 0;
}
