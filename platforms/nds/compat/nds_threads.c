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
#include <pthread.h>
#include <stddef.h>

#ifndef WIISTERO_NDS_THREAD_STACK_SIZE
#define WIISTERO_NDS_THREAD_STACK_SIZE (96u * 1024u)
#endif

int __syscall_thread_detach(pthread_t thread) {
    (void)thread;
    return 0;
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
