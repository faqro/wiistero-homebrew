/* Always-linked thread support for the 3DS (devkitARM + libctru).
 *
 * newlib's pthread_create() (and therefore std::thread) calls __syscall_thread_create(), which libctru implements
 * with a 32 KiB stack at the lowest user priority. 32 KiB is too small for libdatachannel's worker threads (usrsctp's
 * call chains plus logging), so this file replaces that hook; it is linked with --wrap=__syscall_thread_create
 * (see platform.cmake), which redirects newlib's reference to the function below.
 *
 * Stack size, priority and core are tunable at build time:
 *   WIISTERO_3DS_THREAD_STACK_SIZE       bytes, used when the caller did not ask for a size (default 256 KiB)
 *   WIISTERO_3DS_THREAD_PRIORITY_OFFSET  added to the creating thread's priority (default 0; lower value = higher
 *                                        priority; the result is clamped to the 0x18..0x3F user range)
 *   WIISTERO_3DS_THREAD_CORE             libctru core id: 0 = application core, 1 = system core (Old 3DS needs
 *                                        APT_SetAppCpuTimeLimit), 2/3 = New 3DS only, -2 = exheader default (default 0)
 */
#include <3ds/svc.h>
#include <3ds/thread.h>
#include <3ds/types.h>
#include <errno.h>
#include <stddef.h>

#ifndef WIISTERO_3DS_THREAD_STACK_SIZE
#define WIISTERO_3DS_THREAD_STACK_SIZE (256u * 1024u)
#endif
#ifndef WIISTERO_3DS_THREAD_PRIORITY_OFFSET
#define WIISTERO_3DS_THREAD_PRIORITY_OFFSET 0
#endif
#ifndef WIISTERO_3DS_THREAD_CORE
#define WIISTERO_3DS_THREAD_CORE 0
#endif

struct __pthread_t;

int __wrap___syscall_thread_create(struct __pthread_t** thread, void* (*func)(void*), void* arg, void* stack_addr,
                                   size_t stack_size) {
    if (stack_addr) return EINVAL; /* caller-supplied stacks are not supported by libctru either */
    if (!stack_size) stack_size = WIISTERO_3DS_THREAD_STACK_SIZE;

    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio += WIISTERO_3DS_THREAD_PRIORITY_OFFSET;
    if (prio < 0x18) prio = 0x18;
    if (prio > 0x3F) prio = 0x3F;

    Thread t = threadCreate((ThreadFunc)func, arg, stack_size, prio, WIISTERO_3DS_THREAD_CORE, false);
    if (!t) return ENOMEM;
    *thread = (struct __pthread_t*)t;
    return 0;
}

/* Called from the platform layer so that this object is always pulled out of the static library. */
void wiistero_3ds_threads_init(void) {}
