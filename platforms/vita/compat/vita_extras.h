/* Force-included (-include) when compiling libjuice and usrsctp (C) and libdatachannel (C++) for the Vita: the ancillary-data (cmsg)
 * API and the socket constants that VitaSDK's <sys/socket.h> lacks. The values are the standard BSD ones; the Vita
 * network stack never sees them (usrsctp runs over libdatachannel's AF_CONN transport, not over real sockets). */
#ifndef WIISTERO_VITA_EXTRAS_H
#define WIISTERO_VITA_EXTRAS_H

#include <arpa/inet.h>
#include <errno.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/types.h>

#ifndef SOMAXCONN
#define SOMAXCONN 128
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0 /* no SIGPIPE on the Vita */
#endif
#ifndef IPPORT_RESERVED
#define IPPORT_RESERVED 1024
#endif

#ifndef CMSG_SPACE
struct cmsghdr {
    socklen_t cmsg_len;
    int cmsg_level;
    int cmsg_type;
};
#define WIISTERO_CMSG_ALIGN(n) (((n) + 3u) & ~3u)
#define CMSG_DATA(cmsg) ((unsigned char*)(cmsg) + WIISTERO_CMSG_ALIGN(sizeof(struct cmsghdr)))
#define CMSG_SPACE(len) (WIISTERO_CMSG_ALIGN(sizeof(struct cmsghdr)) + WIISTERO_CMSG_ALIGN(len))
#define CMSG_LEN(len) (WIISTERO_CMSG_ALIGN(sizeof(struct cmsghdr)) + (len))
#endif

#endif
