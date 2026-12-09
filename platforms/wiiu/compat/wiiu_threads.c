/* Always-linked thread support for the Wii U (devkitPPC + WUT).
 *
 * newlib's pthread_create() (and therefore std::thread) calls __syscall_thread_create(), which WUT implements with
 * a 128 KiB stack when the caller did not ask for a size. That is tight for libdatachannel's worker threads (usrsctp's
 * call chains plus logging), so this file raises the default; it is linked with --wrap=__syscall_thread_create
 * (see platform.cmake), which redirects newlib's reference to the function below. WUT frees detached threads itself
 * (OSDetachThread plus a deallocator), so no join-on-detach helper is needed.
 *
 * The default stack size is tunable at build time: WIISTERO_WIIU_THREAD_STACK_SIZE, bytes (default 512 KiB). */
#include <errno.h>
#include <stddef.h>

#ifndef WIISTERO_WIIU_THREAD_STACK_SIZE
#define WIISTERO_WIIU_THREAD_STACK_SIZE (512u * 1024u)
#endif

struct __pthread_t;

extern int __real___syscall_thread_create(struct __pthread_t** thread, void* (*func)(void*), void* arg,
                                          void* stack_addr, size_t stack_size);

int __wrap___syscall_thread_create(struct __pthread_t** thread, void* (*func)(void*), void* arg, void* stack_addr,
                                   size_t stack_size) {
    if (!stack_addr && !stack_size) stack_size = WIISTERO_WIIU_THREAD_STACK_SIZE;
    return __real___syscall_thread_create(thread, func, arg, stack_addr, stack_size);
}

/* Called from the platform layer so that this object is always pulled out of the static library. */
void wiistero_wiiu_threads_init(void) {}
