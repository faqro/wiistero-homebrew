/* POSIX pieces that BlocksDS/picolibc lack: clock_gettime(), nanosleep(), a lazy system-counter init helper and a
 * blocking usleep().
 *
 * libnds9's clock_gettime() is a stub returning ENOSYS, so CLOCK_MONOTONIC is implemented on top of BlocksDS's
 * 64-bit system counter (Timer 2, BUS_CLOCK / 64 ~= 523.656 kHz, ~2 us resolution); the other clocks use gettimeofday().
 * (inet_pton() and inet_ntop() are provided directly by BlocksDS's lwIP-based dswifi9.) */
#include <errno.h>
#include <nds/cothread.h>
#include <nds/interrupts.h>
#include <nds/system_counter.h>
#include <nds/timers.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <wiistero_nds.h>

#define WIISTERO_NDS_COUNTER_FREQ ((uint32_t)(BUS_CLOCK / 64))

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

/* Ticks as seconds plus leftover ticks, with 32-bit divisions: libgcc's 64-bit division is slow on the ARM9, and the
 * network threads read the clock constantly. */
static uint32_t split_ticks(uint64_t ticks, uint32_t* rem) {
    static uint64_t base;
    static uint32_t base_sec;
    if (ticks - base >= (uint64_t)WIISTERO_NDS_COUNTER_FREQ * 4096u) {
        base_sec = (uint32_t)(ticks / WIISTERO_NDS_COUNTER_FREQ);
        base = (uint64_t)base_sec * WIISTERO_NDS_COUNTER_FREQ;
    }
    const uint32_t since = (uint32_t)(ticks - base), sec = since / WIISTERO_NDS_COUNTER_FREQ;
    *rem = since - sec * WIISTERO_NDS_COUNTER_FREQ;
    return base_sec + sec;
}

uint64_t wiistero_nds_now_ms(void) {
    wiistero_nds_ensure_counter();
    uint32_t rem;
    const uint32_t sec = split_ticks(systemCounterGetTicks(), &rem);
    return (uint64_t)sec * 1000u + (uint32_t)((rem * ((1000ull << 32) / WIISTERO_NDS_COUNTER_FREQ)) >> 32);
}

/* ---------------------------------------------------------------- sleeping
 * BlocksDS's usleep() spins (yielding) until its deadline, so usrsctp's 10 ms timer thread alone kept the ARM9 busy most
 * of the time and the scheduler never got to halt it. Sleepers here block on a hardware timer interrupt set for the
 * earliest deadline (compat/include/wiistero_nds.h says which timer). They also wake on the FIFO interrupt, so a halted
 * scheduler still resumes threads that ARM7 messages (packets) signal. Linked with --wrap=usleep. */
extern int __real_usleep(useconds_t usec);

#ifndef WIISTERO_NDS_SLEEP_TIMER
#define WIISTERO_NDS_SLEEP_TIMER 1
#endif

static int g_timer = WIISTERO_NDS_SLEEP_TIMER; /* -1: none, spin */
static volatile uint64_t g_timer_due;          /* when the timer next fires; 0 = not set */
static int g_sleepers;

int wiistero_nds_set_sleep_timer(int timer) {
    if (timer < -1 || timer > 3 || g_sleepers) return -1;
    g_timer = timer;
    return 0;
}

static void sleep_timer_irq(void) { g_timer_due = 0; }

/* The timer keeps reloading until the last sleeper leaves, so a wake-up that fires just before its sleeper blocks is
 * only late, not lost. */
static void arm_sleep_timer(uint64_t deadline, uint64_t now) {
    if (g_timer_due && g_timer_due <= deadline) return;
    uint64_t ticks = deadline - now; /* same rate as the system counter */
    if (ticks > 0x10000u) ticks = 0x10000u;
    if (ticks < 64) ticks = 64;
    g_timer_due = now + ticks;
    TIMER_CR(g_timer) = 0;
    TIMER_DATA(g_timer) = (uint16_t)(0x10000u - (uint32_t)ticks);
    TIMER_CR(g_timer) = TIMER_ENABLE | TIMER_IRQ_REQ | TIMER_DIV_64;
}

int __wrap_usleep(useconds_t usec) {
    if (usec < 500 || !REG_IME || g_timer < 0) return __real_usleep(usec);
    wiistero_nds_ensure_counter();
    if (g_sleepers == 0) {
        if (TIMER_CR(g_timer) & TIMER_ENABLE) return __real_usleep(usec); /* the game is using it */
        irqSet(IRQ_TIMER(g_timer), sleep_timer_irq);
        irqEnable(IRQ_TIMER(g_timer));
        g_timer_due = 0;
    }
    uint64_t now = systemCounterGetTicks();
    const uint64_t end = now + (uint64_t)usec * WIISTERO_NDS_COUNTER_FREQ / 1000000u;
    g_sleepers++;
    for (; now < end; now = systemCounterGetTicks()) {
        arm_sleep_timer(end, now);
        cothread_yield_irq(IRQ_TIMER(g_timer) | IRQ_RECV_FIFO);
    }
    if (--g_sleepers == 0) {
        TIMER_CR(g_timer) = 0;
        g_timer_due = 0;
    }
    return 0;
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
        uint32_t rem;
        ts->tv_sec = (time_t)split_ticks(systemCounterGetTicks(), &rem);
        ts->tv_nsec = (long)((rem * ((1000000000ull << 16) / WIISTERO_NDS_COUNTER_FREQ)) >> 16);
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
