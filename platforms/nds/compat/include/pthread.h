/* Minimal POSIX threads header for BlocksDS, implemented on top of libnds cothread in ../nds_threads.c. */
#ifndef WIISTERO_NDS_COMPAT_PTHREAD_H
#define WIISTERO_NDS_COMPAT_PTHREAD_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

/* picolibc exposes CLOCK_MONOTONIC (4) only under _POSIX_MONOTONIC_CLOCK or _GNU_SOURCE. */
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC (4)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int pthread_t;
typedef int pthread_key_t;
typedef int pthread_once_t;

#define PTHREAD_ONCE_INIT 0

#define PTHREAD_CREATE_JOINABLE 0
#define PTHREAD_CREATE_DETACHED 1

typedef struct {
    size_t stack_size;
    int detach_state;
} pthread_attr_t;

#define PTHREAD_MUTEX_NORMAL 0
#define PTHREAD_MUTEX_RECURSIVE 1
#define PTHREAD_MUTEX_ERRORCHECK 2
#define PTHREAD_MUTEX_DEFAULT PTHREAD_MUTEX_NORMAL

typedef struct {
    int type;
} pthread_mutexattr_t;

typedef struct {
    int type;
    int owner;
    int count;
} pthread_mutex_t;

#define PTHREAD_MUTEX_INITIALIZER {PTHREAD_MUTEX_NORMAL, 0, 0}
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP {PTHREAD_MUTEX_RECURSIVE, 0, 0}

typedef struct {
    clockid_t clock;
} pthread_condattr_t;

typedef struct {
    uint32_t seq;
    int waiters;
    clockid_t clock;
} pthread_cond_t;

#define PTHREAD_COND_INITIALIZER {0, 0, CLOCK_REALTIME}

typedef struct {
    int pshared;
} pthread_rwlockattr_t;

typedef struct {
    int readers;
    int writer;
} pthread_rwlock_t;

#define PTHREAD_RWLOCK_INITIALIZER {0, 0}

int pthread_attr_init(pthread_attr_t* attr);
int pthread_attr_destroy(pthread_attr_t* attr);
int pthread_attr_setstacksize(pthread_attr_t* attr, size_t stacksize);
int pthread_attr_getstacksize(const pthread_attr_t* attr, size_t* stacksize);
int pthread_attr_setdetachstate(pthread_attr_t* attr, int detachstate);
int pthread_attr_getdetachstate(const pthread_attr_t* attr, int* detachstate);

int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg);
/* pthread_create() with a 48 KiB default stack, for the network stack's own threads (see platforms/nds/platform.cmake). */
int wiistero_nds_pthread_create_small(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg);
int pthread_join(pthread_t thread, void** retval);
int pthread_detach(pthread_t thread);
pthread_t pthread_self(void);
int pthread_equal(pthread_t t1, pthread_t t2);

int pthread_mutexattr_init(pthread_mutexattr_t* attr);
int pthread_mutexattr_destroy(pthread_mutexattr_t* attr);
int pthread_mutexattr_settype(pthread_mutexattr_t* attr, int type);
int pthread_mutexattr_gettype(const pthread_mutexattr_t* attr, int* type);

int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr);
int pthread_mutex_destroy(pthread_mutex_t* mutex);
int pthread_mutex_lock(pthread_mutex_t* mutex);
int pthread_mutex_trylock(pthread_mutex_t* mutex);
int pthread_mutex_unlock(pthread_mutex_t* mutex);

int pthread_condattr_init(pthread_condattr_t* attr);
int pthread_condattr_destroy(pthread_condattr_t* attr);
int pthread_condattr_setclock(pthread_condattr_t* attr, clockid_t clock_id);

int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr);
int pthread_cond_destroy(pthread_cond_t* cond);
int pthread_cond_signal(pthread_cond_t* cond);
int pthread_cond_broadcast(pthread_cond_t* cond);
int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex);
int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex, const struct timespec* abstime);

int pthread_key_create(pthread_key_t* key, void (*destructor)(void*));
int pthread_key_delete(pthread_key_t key);
void* pthread_getspecific(pthread_key_t key);
int pthread_setspecific(pthread_key_t key, const void* value);

int pthread_once(pthread_once_t* once_control, void (*init_routine)(void));

static inline int pthread_rwlockattr_init(pthread_rwlockattr_t* attr) {
    if (attr) attr->pshared = 0;
    return 0;
}
static inline int pthread_rwlockattr_destroy(pthread_rwlockattr_t* attr) {
    (void)attr;
    return 0;
}

int pthread_rwlock_init(pthread_rwlock_t* rwlock, const pthread_rwlockattr_t* attr);
int pthread_rwlock_destroy(pthread_rwlock_t* rwlock);
int pthread_rwlock_rdlock(pthread_rwlock_t* rwlock);
int pthread_rwlock_tryrdlock(pthread_rwlock_t* rwlock);
int pthread_rwlock_wrlock(pthread_rwlock_t* rwlock);
int pthread_rwlock_trywrlock(pthread_rwlock_t* rwlock);
int pthread_rwlock_unlock(pthread_rwlock_t* rwlock);

static inline int pthread_setname_np(pthread_t thread, const char* name) {
    (void)thread;
    (void)name;
    return 0;
}

int sched_yield(void);

#ifdef __cplusplus
}
#endif

#endif
