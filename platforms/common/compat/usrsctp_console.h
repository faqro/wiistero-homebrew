/* Force-included (-include) when compiling usrsctp for a console: fills the few BSD/POSIX gaps in libogc/libctru. */
#ifndef WIISTERO_CONSOLE_USRSCTP_COMPAT_H
#define WIISTERO_CONSOLE_USRSCTP_COMPAT_H

#include <sys/types.h>
#include <arpa/inet.h> /* htonl/ntohl... must be declared before usrsctp's own implicit uses */
#include <errno.h>

#ifndef ERESTART
#define ERESTART 85
#endif
#ifndef UIO_MAXIOV
#define UIO_MAXIOV 1024
#endif
#ifndef CMSG_ALIGN
#define CMSG_ALIGN(n) (((n) + 3u) & ~3u)
#endif

#endif
