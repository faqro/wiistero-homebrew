/* Wii U compat: WUT's struct sockaddr_storage is 16 bytes, too small for the sockaddr_in6 (28 bytes) that libjuice
 * and libdatachannel keep in one, so the real definition is renamed away and replaced by a standard-sized one. Found
 * before WUT's include directory (see platform.cmake). */
#ifndef WIISTERO_WIIU_COMPAT_SYS_SOCKET_H
#define WIISTERO_WIIU_COMPAT_SYS_SOCKET_H

#define sockaddr_storage wut_sockaddr_storage
#include_next <sys/socket.h>
#undef sockaddr_storage

#include <stdint.h>

struct sockaddr_storage {
    sa_family_t ss_family;
    char ss_padding[126];
} __attribute__((aligned(8)));

#ifndef AF_INET6
#define AF_INET6 23
#define PF_INET6 AF_INET6
#endif

/* nsysnet raises no SIGPIPE, so libjuice's MSG_NOSIGNAL has nothing to suppress. */
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#endif
