/* Thread support for the NDS (devkitARM + calico).
 *
 * newlib's pthread_create() (and therefore std::thread) hands the attribute's stack size to calico's
 * __syscall_thread_create(). With default attributes that stack is too small for libdatachannel's worker threads
 * (usrsctp's call chains plus logging), so default-attribute threads get more; the DS has only 4 MiB of RAM, so not
 * much more. Linked with --wrap=pthread_create (see platform.cmake). Tunable with -DWIISTERO_NDS_THREAD_STACK_SIZE=bytes.
 *
 * calico has no pthread_detach() hook either. Wiistero never detaches std::thread directly (it uses
 * wiistero_thread::DetachedThread, include/wiistero/spi/detached_thread.hpp), so this only makes a stray detach() harmless.
 *
 * calico starts every thread at THREAD_MIN_PRIO (0x3f), below the main thread (0x1c), so the main loop keeps running
 * while the workers do long cryptography. calico does not time-slice, so threads that must stay responsive while a
 * worker computes (libjuice's socket thread answering STUN consent checks) are raised above the workers: see poll() in
 * nds_posix.c. */
#include <calico/arm/common.h>
#include <calico/system/condvar.h>
#include <calico/system/mutex.h>
#include <calico/system/tick.h>
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifndef WIISTERO_NDS_THREAD_STACK_SIZE
#define WIISTERO_NDS_THREAD_STACK_SIZE (96u * 1024u)
#endif

int __syscall_thread_detach(pthread_t thread) {
    (void)thread;
    return 0;
}

/* calico's __syscall_cond_wait() returns ETIMEDOUT immediately for any finite timeout (it only handles UINT64_MAX),
 * which turns std::condition_variable::wait_for() into a 100% CPU busy-loop (e.g. Wiistero's Engine::loop()).
 * Wrap both variants to arm a one-shot TickTask that broadcasts the condvar when the relative timeout expires.
 * Linked with --wrap=__syscall_cond_wait,--wrap=__syscall_cond_wait_recursive (see platform.cmake). */
struct TimedCondWait {
    TickTask task;
    CondVar* cv;
    volatile int timedOut;
};

static void timedCondWaitCallback(TickTask* t) {
    struct TimedCondWait* w = (struct TimedCondWait*)t;
    w->timedOut = 1;
    condvarBroadcast(w->cv);
}

int __wrap___syscall_cond_wait(CondVar* cv, Mutex* m, u64 timeoutNs) {
    if (timeoutNs == UINT64_MAX) {
        condvarWait(cv, m);
        return 0;
    }
    if (timeoutNs == 0) return ETIMEDOUT;

    /* Clamp to 1 hour so timeoutNs * TICK_FREQ never overflows 64 bits; a capped wake-up is a harmless spurious wake. */
    const u64 kMaxNs = 3600000000000ull;
    int capped = timeoutNs > kMaxNs;
    u64 ns = capped ? kMaxNs : timeoutNs;
    u64 ticks = (ns * (u64)TICK_FREQ + 999999999ull) / 1000000000ull;
    if (ticks == 0) ticks = 1;
    if (ticks > 0x7FFFFFFFu) {
        ticks = 0x7FFFFFFFu;
        capped = 1;
    }

    struct TimedCondWait w;
    w.cv = cv;
    w.timedOut = 0;

    ArmIrqState st = armIrqLockByPsr();
    tickTaskStart(&w.task, timedCondWaitCallback, (u32)ticks, 0);
    condvarWait(cv, m); /* restores our IRQ-masked CPSR on wake-up; other threads run with IRQs enabled while blocked */
    tickTaskStop(&w.task);
    armIrqUnlockByPsr(st);

    return (w.timedOut && !capped) ? ETIMEDOUT : 0;
}

int __wrap___syscall_cond_wait_recursive(CondVar* cv, RMutex* rm, u64 timeoutNs) {
    if (timeoutNs == 0) return ETIMEDOUT;
    u32 saved = rm->counter;
    rm->counter = 0;
    int rc = __wrap___syscall_cond_wait(cv, &rm->mutex, timeoutNs);
    rm->counter = saved;
    return rc;
}

extern int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg);

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg) {
    (void)attr; /* the stack size is chosen here: std::thread uses default attributes */
    pthread_attr_t sized;
    pthread_attr_init(&sized);
    pthread_attr_setstacksize(&sized, WIISTERO_NDS_THREAD_STACK_SIZE);
    int rc = __real_pthread_create(thread, &sized, start, arg);
    pthread_attr_destroy(&sized);
    return rc;
}
