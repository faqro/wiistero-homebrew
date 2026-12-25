/* Force-included (-include) when compiling usrsctp (C) and libdatachannel (C++) for the NDS: the BSD/POSIX socket
 * constants and the ancillary-data (cmsg) API that dswifi's <sys/socket.h> lacks, and the byte-order functions that
 * dswifi declares only in <arpa/inet.h>. The values are the standard BSD ones; the NDS network stack never sees
 * them (usrsctp runs over libdatachannel's AF_CONN transport, not over real sockets). */
#ifndef WIISTERO_NDS_EXTRAS_H
#define WIISTERO_NDS_EXTRAS_H

#include <arpa/inet.h>
#include <errno.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/types.h>

struct linger {
    int l_onoff;
    int l_linger;
};

#ifndef SOCK_SEQPACKET
#define SOCK_SEQPACKET 5
#endif
#ifndef IPPROTO_RAW
#define IPPROTO_RAW 255
#endif


#ifndef SOMAXCONN
#define SOMAXCONN 128
#endif
#ifndef IPPORT_RESERVED
#define IPPORT_RESERVED 1024
#endif
#ifndef MSG_EOR
#define MSG_EOR 0x0008
#endif
#ifndef MSG_TRUNC
#define MSG_TRUNC 0x0010
#endif
#ifndef MSG_CTRUNC
#define MSG_CTRUNC 0x0020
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
