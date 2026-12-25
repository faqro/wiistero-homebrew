/* NDS compat: dswifi's <sys/socket.h> lacks the flags that libjuice and usrsctp pass to send()/recv(). dswifi only
 * implements MSG_PEEK, and its sockets are made non-blocking with ioctl(FIONBIO), so these are no-ops. */
#ifndef WIISTERO_NDS_COMPAT_SYS_SOCKET_H
#define WIISTERO_NDS_COMPAT_SYS_SOCKET_H

#include_next <sys/socket.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0
#endif

#endif
