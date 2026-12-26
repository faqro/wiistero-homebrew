/* Minimal POSIX threads (pthreads) implementation for BlocksDS on top of libnds cothread.
 *
 * Wonderful Toolchain's arm-none-eabi-gcc is built with --disable-threads and picolibc provides no <pthread.h>.
 * BlocksDS's libnds provides stackful cooperative coroutines (cothread) with per-thread TLS, which dswifi9 (lwIP)
 * already uses internally. This file implements the pthread subset needed by libjuice, usrsctp, libdatachannel,
 * fake_pipe.c and the C++ standard-library header shims in compat/include/{thread,mutex,condition_variable,shared_mutex}.
 *
 * Because cothread is cooperative (switches happen only at cothread_yield*), checking and updating mutex/condvar
 * fields between yields is atomic with respect to other cothreads. */
#include <errno.h>
#include <nds/cothread.h>
#include <nds/interrupts.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef WIISTERO_NDS_THREAD_STACK_SIZE
/* Per cothread, for the game's own threads and libdatachannel's pool workers, which run the DTLS handshake (measured
 * high-water mark 77 KiB). */
#define WIISTERO_NDS_THREAD_STACK_SIZE (96u * 1024u)
#endif

#ifndef WIISTERO_NDS_SMALL_STACK_SIZE
/* For the network stack's other threads (platform.cmake compiles them with
 * -Dpthread_create=wiistero_nds_pthread_create_small). Measured high-water marks: libjuice 30 KiB, Wiistero's engine
 * thread 24 KiB, the others under 8 KiB. */
#define WIISTERO_NDS_SMALL_STACK_SIZE (48u * 1024u)
#endif

#define WIISTERO_NDS_MAX_KEYS 16
#define WIISTERO_NDS_KEY_DESTRUCTOR_ITERS 4

struct wiistero_key_slot {
    int used;
    void (*destructor)(void*);
};

struct wiistero_tls_node {
    cothread_t tid;
    void* values[WIISTERO_NDS_MAX_KEYS];
    struct wiistero_tls_node* next;
};

struct wiistero_thread_entry {
    cothread_t tid;
    pthread_t id; /* cothread ids (addresses) are reused after exit, so pthread_t is a serial */
    void* (*start)(void*);
    void* arg;
    void* retval;
    int detached;
    int finished;
    struct wiistero_thread_entry* next;
};

/* Marks the pthread_t of a cothread not created here (main(), or libnds cothread_create() by the game); serials never
 * reach this bit. */
#define WIISTERO_NDS_FOREIGN_THREAD 0x80000000u

static struct wiistero_key_slot g_keys[WIISTERO_NDS_MAX_KEYS];
static struct wiistero_tls_node* g_tls_head = NULL;
static struct wiistero_thread_entry* g_threads_head = NULL;

static uint32_t sig_for_ptr(const void* p) {
    /* Bit 31 is reserved by libnds cothread for system signals (comutex/cosema). Keep user IDs in 1..0x7FFFFFFF. */
    uint32_t id = ((uint32_t)(uintptr_t)p) & 0x7FFFFFFFu;
    return id ? id : 1u;
}

static struct wiistero_tls_node* find_tls_node(cothread_t tid, int create) {
    for (struct wiistero_tls_node* n = g_tls_head; n; n = n->next) {
        if (n->tid == tid) return n;
    }
    if (!create) return NULL;
    struct wiistero_tls_node* n = (struct wiistero_tls_node*)calloc(1, sizeof *n);
    if (!n) return NULL;
    n->tid = tid;
    n->next = g_tls_head;
    g_tls_head = n;
    return n;
}

static void cleanup_tls_for(cothread_t tid) {
    struct wiistero_tls_node** pp = &g_tls_head;
    while (*pp && (*pp)->tid != tid) pp = &(*pp)->next;
    struct wiistero_tls_node* n = *pp;
    if (!n) return;

    for (int iter = 0; iter < WIISTERO_NDS_KEY_DESTRUCTOR_ITERS; iter++) {
        int called = 0;
        for (int k = 0; k < WIISTERO_NDS_MAX_KEYS; k++) {
            void* val = n->values[k];
            if (val && g_keys[k].used && g_keys[k].destructor) {
                n->values[k] = NULL;
                g_keys[k].destructor(val);
                called = 1;
            }
        }
        if (!called) break;
    }

    pp = &g_tls_head;
    while (*pp && *pp != n) pp = &(*pp)->next;
    if (*pp == n) {
        *pp = n->next;
        free(n);
    }
}

static struct wiistero_thread_entry* find_entry(pthread_t id) {
    for (struct wiistero_thread_entry* e = g_threads_head; e; e = e->next) {
        if (e->id == id) return e;
    }
    return NULL;
}

static void remove_entry(struct wiistero_thread_entry* target) {
    struct wiistero_thread_entry** pp = &g_threads_head;
    while (*pp && *pp != target) pp = &(*pp)->next;
    if (*pp == target) *pp = target->next;
}

static int thread_trampoline(void* arg) {
    struct wiistero_thread_entry* e = (struct wiistero_thread_entry*)arg;
    e->retval = e->start(e->arg);
    cleanup_tls_for(e->tid);
    e->finished = 1;
    cothread_send_signal(sig_for_ptr(e));
    if (e->detached) {
        remove_entry(e);
        free(e);
    }
    return 0;
}

/* ---------------------------------------------------------------- attributes */
int pthread_attr_init(pthread_attr_t* attr) {
    if (!attr) return EINVAL;
    attr->stack_size = WIISTERO_NDS_THREAD_STACK_SIZE;
    attr->detach_state = PTHREAD_CREATE_JOINABLE;
    return 0;
}

int pthread_attr_destroy(pthread_attr_t* attr) {
    (void)attr;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t* attr, size_t stacksize) {
    if (!attr) return EINVAL;
    attr->stack_size = stacksize;
    return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t* attr, size_t* stacksize) {
    if (!attr || !stacksize) return EINVAL;
    *stacksize = attr->stack_size;
    return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t* attr, int detachstate) {
    if (!attr || (detachstate != PTHREAD_CREATE_JOINABLE && detachstate != PTHREAD_CREATE_DETACHED)) return EINVAL;
    attr->detach_state = detachstate;
    return 0;
}

int pthread_attr_getdetachstate(const pthread_attr_t* attr, int* detachstate) {
    if (!attr || !detachstate) return EINVAL;
    *detachstate = attr->detach_state;
    return 0;
}

/* ---------------------------------------------------------------- threads */
static int create_thread(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg, size_t stack) {
    if (!thread || !start) return EINVAL;
    int detached = 0;
    if (attr) {
        if (attr->stack_size > stack) stack = attr->stack_size;
        detached = (attr->detach_state == PTHREAD_CREATE_DETACHED);
    }
    /* libnds requires stack size aligned to 8 bytes. */
    stack = (stack + 7u) & ~7u;

    struct wiistero_thread_entry* e = (struct wiistero_thread_entry*)calloc(1, sizeof *e);
    if (!e) return ENOMEM;
    static pthread_t serial;
    e->id = ++serial;
    e->start = start;
    e->arg = arg;
    e->detached = detached;
    e->next = g_threads_head;
    g_threads_head = e;

    /* Always a detached cothread, so its stack is freed once it returns: a finished joinable cothread stays in libnds's
     * list, which then never halts the CPU (BlocksDS 1.25.0 only halts when every listed cothread is waiting). */
    cothread_t tid = cothread_create(thread_trampoline, e, stack, COTHREAD_DETACHED);
    if (tid < 0) {
        int err = errno ? errno : EAGAIN;
        remove_entry(e);
        free(e);
        return err;
    }
    e->tid = tid;
    *thread = e->id;
    return 0;
}

int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg) {
    return create_thread(thread, attr, start, arg, WIISTERO_NDS_THREAD_STACK_SIZE);
}

int wiistero_nds_pthread_create_small(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg) {
    return create_thread(thread, attr, start, arg, WIISTERO_NDS_SMALL_STACK_SIZE);
}

int pthread_join(pthread_t thread, void** retval) {
    if (thread == 0) return ESRCH;
    if (thread == pthread_self()) return EDEADLK;

    struct wiistero_thread_entry* e = find_entry(thread);
    if (!e || e->detached) return EINVAL;

    while (!e->finished) {
        cothread_yield_signal(sig_for_ptr(e));
    }
    if (retval) *retval = e->retval;
    remove_entry(e);
    free(e);
    return 0;
}

int pthread_detach(pthread_t thread) {
    if (thread == 0) return ESRCH;
    struct wiistero_thread_entry* e = find_entry(thread);
    if (!e || e->detached) return EINVAL;
    if (e->finished) {
        remove_entry(e);
        free(e);
        return 0;
    }
    e->detached = 1;
    return 0;
}

pthread_t pthread_self(void) {
    const cothread_t tid = cothread_get_current();
    for (struct wiistero_thread_entry* e = g_threads_head; e; e = e->next) {
        if (e->tid == tid && !e->finished) return e->id;
    }
    return WIISTERO_NDS_FOREIGN_THREAD | (pthread_t)tid; /* cothread ids are unique among live cothreads */
}

int pthread_equal(pthread_t t1, pthread_t t2) { return t1 == t2; }

/* ---------------------------------------------------------------- mutexes */
int pthread_mutexattr_init(pthread_mutexattr_t* attr) {
    if (!attr) return EINVAL;
    attr->type = PTHREAD_MUTEX_NORMAL;
    return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t* attr) {
    (void)attr;
    return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t* attr, int type) {
    if (!attr) return EINVAL;
    attr->type = type;
    return 0;
}

int pthread_mutexattr_gettype(const pthread_mutexattr_t* attr, int* type) {
    if (!attr || !type) return EINVAL;
    *type = attr->type;
    return 0;
}

int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr) {
    if (!mutex) return EINVAL;
    mutex->type = attr ? attr->type : PTHREAD_MUTEX_NORMAL;
    mutex->owner = 0;
    mutex->count = 0;
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t* mutex) {
    (void)mutex;
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t* mutex) {
    if (!mutex) return EINVAL;
    const int me = cothread_get_current() + 1;
    if (mutex->owner == me && mutex->type == PTHREAD_MUTEX_RECURSIVE) {
        mutex->count++;
        return 0;
    }
    while (mutex->owner != 0) {
        cothread_yield_signal(sig_for_ptr(mutex));
    }
    mutex->owner = me;
    mutex->count = 1;
    return 0;
}

int pthread_mutex_trylock(pthread_mutex_t* mutex) {
    if (!mutex) return EINVAL;
    const int me = cothread_get_current() + 1;
    if (mutex->owner == me && mutex->type == PTHREAD_MUTEX_RECURSIVE) {
        mutex->count++;
        return 0;
    }
    if (mutex->owner != 0) return EBUSY;
    mutex->owner = me;
    mutex->count = 1;
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t* mutex) {
    if (!mutex) return EINVAL;
    if (mutex->count > 0) {
        mutex->count--;
        if (mutex->count == 0) {
            mutex->owner = 0;
            cothread_send_signal(sig_for_ptr(mutex));
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- condition variables */
int pthread_condattr_init(pthread_condattr_t* attr) {
    if (!attr) return EINVAL;
    attr->clock = CLOCK_REALTIME;
    return 0;
}

int pthread_condattr_destroy(pthread_condattr_t* attr) {
    (void)attr;
    return 0;
}

int pthread_condattr_setclock(pthread_condattr_t* attr, clockid_t clock_id) {
    if (!attr) return EINVAL;
    attr->clock = clock_id;
    return 0;
}

int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr) {
    if (!cond) return EINVAL;
    cond->seq = 0;
    cond->waiters = 0;
    cond->clock = attr ? attr->clock : CLOCK_REALTIME;
    return 0;
}

int pthread_cond_destroy(pthread_cond_t* cond) {
    (void)cond;
    return 0;
}

int pthread_cond_signal(pthread_cond_t* cond) {
    if (!cond) return EINVAL;
    cond->seq++;
    if (cond->waiters > 0) cothread_send_signal(sig_for_ptr(cond));
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t* cond) {
    if (!cond) return EINVAL;
    cond->seq++;
    if (cond->waiters > 0) cothread_send_signal(sig_for_ptr(cond));
    return 0;
}

int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex) {
    if (!cond || !mutex) return EINVAL;
    const uint32_t seq = cond->seq;
    const int savedType = mutex->type;
    const int savedCount = mutex->count;
    cond->waiters++;
    mutex->count = 1;
    pthread_mutex_unlock(mutex);
    while (cond->seq == seq) {
        cothread_yield_signal(sig_for_ptr(cond));
    }
    cond->waiters--;
    pthread_mutex_lock(mutex);
    mutex->type = savedType;
    mutex->count = savedCount;
    return 0;
}

static int timespec_reached(const struct timespec* now, const struct timespec* deadline) {
    if (now->tv_sec != deadline->tv_sec) return now->tv_sec > deadline->tv_sec;
    return now->tv_nsec >= deadline->tv_nsec;
}

int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex, const struct timespec* abstime) {
    if (!cond || !mutex || !abstime) return EINVAL;
    const clockid_t clk = (cond->clock == CLOCK_MONOTONIC) ? CLOCK_MONOTONIC : CLOCK_REALTIME;
    struct timespec now;
    clock_gettime(clk, &now);
    if (timespec_reached(&now, abstime)) return ETIMEDOUT;

    const uint32_t seq = cond->seq;
    const int savedType = mutex->type;
    const int savedCount = mutex->count;
    cond->waiters++;
    mutex->count = 1;
    pthread_mutex_unlock(mutex);

    int rc = 0;
    while (cond->seq == seq) {
        clock_gettime(clk, &now);
        if (timespec_reached(&now, abstime)) {
            rc = ETIMEDOUT;
            break;
        }
        /* Wake immediately on signal, or at least once per VBlank (~16.7 ms) to re-check the deadline. The FIFO IRQ lets a
         * halted scheduler run threads that ARM7 messages signal. */
        if (REG_IE & IRQ_VBLANK) {
            cothread_yield_irq_or_signal(IRQ_VBLANK | IRQ_RECV_FIFO, sig_for_ptr(cond));
        } else {
            cothread_yield();
        }
    }

    cond->waiters--;
    pthread_mutex_lock(mutex);
    mutex->type = savedType;
    mutex->count = savedCount;
    return rc;
}

/* ---------------------------------------------------------------- TLS keys & once */
int pthread_key_create(pthread_key_t* key, void (*destructor)(void*)) {
    if (!key) return EINVAL;
    for (int i = 0; i < WIISTERO_NDS_MAX_KEYS; i++) {
        if (!g_keys[i].used) {
            g_keys[i].used = 1;
            g_keys[i].destructor = destructor;
            *key = (pthread_key_t)i;
            return 0;
        }
    }
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t key) {
    if (key < 0 || key >= WIISTERO_NDS_MAX_KEYS || !g_keys[key].used) return EINVAL;
    g_keys[key].used = 0;
    g_keys[key].destructor = NULL;
    for (struct wiistero_tls_node* n = g_tls_head; n; n = n->next) {
        n->values[key] = NULL;
    }
    return 0;
}

void* pthread_getspecific(pthread_key_t key) {
    if (key < 0 || key >= WIISTERO_NDS_MAX_KEYS || !g_keys[key].used) return NULL;
    struct wiistero_tls_node* n = find_tls_node(cothread_get_current(), 0);
    return n ? n->values[key] : NULL;
}

int pthread_setspecific(pthread_key_t key, const void* value) {
    if (key < 0 || key >= WIISTERO_NDS_MAX_KEYS || !g_keys[key].used) return EINVAL;
    struct wiistero_tls_node* n = find_tls_node(cothread_get_current(), 1);
    if (!n) return ENOMEM;
    n->values[key] = (void*)value;
    return 0;
}

int pthread_once(pthread_once_t* once_control, void (*init_routine)(void)) {
    if (!once_control || !init_routine) return EINVAL;
    while (*once_control == 1) {
        cothread_yield_signal(sig_for_ptr(once_control));
    }
    if (*once_control == 0) {
        *once_control = 1;
        init_routine();
        *once_control = 2;
        cothread_send_signal(sig_for_ptr(once_control));
    }
    return 0;
}

/* ---------------------------------------------------------------- rwlocks */
int pthread_rwlock_init(pthread_rwlock_t* rwlock, const pthread_rwlockattr_t* attr) {
    (void)attr;
    if (!rwlock) return EINVAL;
    rwlock->readers = 0;
    rwlock->writer = 0;
    return 0;
}

int pthread_rwlock_destroy(pthread_rwlock_t* rwlock) {
    (void)rwlock;
    return 0;
}

int pthread_rwlock_rdlock(pthread_rwlock_t* rwlock) {
    if (!rwlock) return EINVAL;
    while (rwlock->writer) {
        cothread_yield_signal(sig_for_ptr(rwlock));
    }
    rwlock->readers++;
    return 0;
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t* rwlock) {
    if (!rwlock) return EINVAL;
    if (rwlock->writer) return EBUSY;
    rwlock->readers++;
    return 0;
}

int pthread_rwlock_wrlock(pthread_rwlock_t* rwlock) {
    if (!rwlock) return EINVAL;
    while (rwlock->writer || rwlock->readers > 0) {
        cothread_yield_signal(sig_for_ptr(rwlock));
    }
    rwlock->writer = cothread_get_current() + 1;
    return 0;
}

int pthread_rwlock_trywrlock(pthread_rwlock_t* rwlock) {
    if (!rwlock) return EINVAL;
    if (rwlock->writer || rwlock->readers > 0) return EBUSY;
    rwlock->writer = cothread_get_current() + 1;
    return 0;
}

int pthread_rwlock_unlock(pthread_rwlock_t* rwlock) {
    if (!rwlock) return EINVAL;
    if (rwlock->writer) {
        rwlock->writer = 0;
        cothread_send_signal(sig_for_ptr(rwlock));
    } else if (rwlock->readers > 0) {
        rwlock->readers--;
        if (rwlock->readers == 0) cothread_send_signal(sig_for_ptr(rwlock));
    }
    return 0;
}

int sched_yield(void) {
    cothread_yield();
    return 0;
}
