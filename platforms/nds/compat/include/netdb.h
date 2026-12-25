/* NDS compat: dswifi's <netdb.h> has gethostbyname() only. getaddrinfo() & co. are implemented in ../nds_posix.c
 * (IPv4 only) on top of it. */
#ifndef WIISTERO_NDS_COMPAT_NETDB_H
#define WIISTERO_NDS_COMPAT_NETDB_H

#include_next <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#define AI_PASSIVE 0x01
#define AI_CANONNAME 0x02
#define AI_NUMERICHOST 0x04
#define AI_NUMERICSERV 0x08
#define AI_ADDRCONFIG 0x20
#define NI_NUMERICHOST 0x01
#define NI_NUMERICSERV 0x02
#define NI_DGRAM 0x10
#define NI_MAXHOST 1025
#define NI_MAXSERV 32
#define EAI_AGAIN 2
#define EAI_BADFLAGS 3
#define EAI_FAIL 4
#define EAI_FAMILY 5
#define EAI_MEMORY 6
#define EAI_NONAME 8
#define EAI_SERVICE 9
#define EAI_SOCKTYPE 10
#define EAI_SYSTEM 11

struct addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    socklen_t ai_addrlen;
    char* ai_canonname;
    struct sockaddr* ai_addr;
    struct addrinfo* ai_next;
};

#ifdef __cplusplus
extern "C" {
#endif
int getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res);
void freeaddrinfo(struct addrinfo* res);
int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv, socklen_t servlen,
                int flags);
const char* gai_strerror(int code);
#ifdef __cplusplus
}
#endif

#endif
