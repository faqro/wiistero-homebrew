/* Console compat: <sys/uio.h> is missing from devkitPPC's and devkitARM's newlib. */
#ifndef WIISTERO_CONSOLE_COMPAT_SYS_UIO_H
#define WIISTERO_CONSOLE_COMPAT_SYS_UIO_H

#include <stddef.h>
#include <sys/types.h>

#if defined(__has_include) && __has_include(<sys/_iovec.h>)
#include <sys/_iovec.h>
#else
/* devkitARM's newlib has no sys/_iovec.h and no struct iovec at all. */
struct iovec {
    void* iov_base;
    size_t iov_len;
};
#endif

#endif
