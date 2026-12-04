/* Always-linked POSIX gap fillers for the Wii. Kept separate from wii_compat.c (WebRTC only) because the Wii
 * platform layer and WebSocket client depend on these even without libdatachannel. */
#include <pthread.h>

/* devkitPPC's newlib implements pthread_detach() through this weak hook and returns ENOSYS when it is absent;
 * libogc does not define it, so std::thread::detach() throws (and the thread destructor then terminates).
 * Providing it makes a stray detach() safe, but libogc only frees a thread's stack on pthread_join(), so a
 * detached thread leaks. Wiistero therefore never detaches std::thread directly: it uses
 * wiistero_thread::DetachedThread (include/wiistero/spi/detached_thread.hpp in the core), which joins finished threads. */
int __syscall_thread_detach(pthread_t thread) {
    (void)thread;
    return 0;
}

/* libogc gives a pthread with default attributes a fixed 64 KiB stack. That is too small for libdatachannel's
 * worker threads (usrsctp's call chains plus logging overflow it and corrupt the heap), so default-attribute threads
 * get more. Linked with --wrap=pthread_create (see platform.cmake); std::thread uses default attributes. */
#define WIISTERO_DEFAULT_THREAD_STACK (256u * 1024u)

extern int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg);

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg) {
    size_t requested = 0;
    if (attr && pthread_attr_getstacksize(attr, &requested) == 0 && requested != 0)
        return __real_pthread_create(thread, attr, start, arg);
    pthread_attr_t sized;
    pthread_attr_init(&sized);
    pthread_attr_setstacksize(&sized, WIISTERO_DEFAULT_THREAD_STACK);
    int rc = __real_pthread_create(thread, &sized, start, arg);
    pthread_attr_destroy(&sized);
    return rc;
}

/* Called from the platform layer so that this object is always pulled out of the static library: the weak
 * reference in newlib's pthread.o does not extract archive members by itself. */
void wiistero_wii_posix_init(void) {}
