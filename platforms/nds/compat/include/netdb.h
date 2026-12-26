/* NDS compat (BlocksDS): dswifi9's <netdb.h> has getaddrinfo()/freeaddrinfo() (lwIP) but lacks getnameinfo(),
 * gai_strerror(), NI_* and some EAI_* codes. getnameinfo() and gai_strerror() are implemented in ../nds_posix.c. */
#ifndef WIISTERO_NDS_COMPAT_NETDB_H
#define WIISTERO_NDS_COMPAT_NETDB_H

#include_next <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#ifndef NI_NUMERICHOST
#define NI_NUMERICHOST 0x01
#endif
#ifndef NI_NUMERICSERV
#define NI_NUMERICSERV 0x02
#endif
#ifndef NI_DGRAM
#define NI_DGRAM 0x10
#endif
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif
#ifndef NI_MAXSERV
#define NI_MAXSERV 32
#endif
#ifndef EAI_AGAIN
#define EAI_AGAIN 205
#endif
#ifndef EAI_BADFLAGS
#define EAI_BADFLAGS 206
#endif
#ifndef EAI_SOCKTYPE
#define EAI_SOCKTYPE 207
#endif
#ifndef EAI_SYSTEM
#define EAI_SYSTEM 208
#endif
#ifndef EAI_OVERFLOW
#define EAI_OVERFLOW 209
#endif

#ifdef __cplusplus
extern "C" {
#endif
int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv, socklen_t servlen,
                int flags);
const char* gai_strerror(int code);
#ifdef __cplusplus
}
#endif

#endif
