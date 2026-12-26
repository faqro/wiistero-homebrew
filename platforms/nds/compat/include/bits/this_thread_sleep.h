// BlocksDS replacement for libstdc++'s <bits/this_thread_sleep.h>: sleeps via usleep() (which yields to cothreads).
#ifndef _GLIBCXX_THIS_THREAD_SLEEP_H
#define _GLIBCXX_THIS_THREAD_SLEEP_H 1

#if defined(__cplusplus) && __cplusplus >= 201103L

#include <bits/chrono.h>
#include <pthread.h>
#include <unistd.h>

extern "C" void wiistero_nds_ensure_counter(void);

namespace std _GLIBCXX_VISIBILITY(default) {
_GLIBCXX_BEGIN_NAMESPACE_VERSION

namespace this_thread {

template <typename _Rep, typename _Period>
inline void sleep_for(const chrono::duration<_Rep, _Period>& __rtime) {
    if (__rtime <= __rtime.zero()) return;
    auto __us = chrono::duration_cast<chrono::microseconds>(__rtime);
    if (__us.count() <= 0) {
        sched_yield();
        return;
    }
    wiistero_nds_ensure_counter();
    int64_t __remaining = __us.count();
    while (__remaining > 0) {
        useconds_t __chunk = __remaining > 500000 ? 500000u : static_cast<useconds_t>(__remaining);
        usleep(__chunk);
        __remaining -= __chunk;
    }
}

template <typename _Clock, typename _Duration>
inline void sleep_until(const chrono::time_point<_Clock, _Duration>& __atime) {
    auto __now = _Clock::now();
    if (__now < __atime) sleep_for(__atime - __now);
}

} // namespace this_thread

_GLIBCXX_END_NAMESPACE_VERSION
} // namespace std

#endif

#endif
