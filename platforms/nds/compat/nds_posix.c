/* POSIX shims that libjuice, usrsctp and libdatachannel call and BlocksDS dswifi does not provide: getnameinfo(),
 * gai_strerror(), getifaddrs()/freeifaddrs(), in6addr_loopback, and a fake-pipe-aware fcntl() wrapper.
 *
 * BlocksDS's dswifi9 is based on lwIP and already implements poll(), select(), getaddrinfo(), freeaddrinfo(),
 * inet_pton(), inet_ntop(), in6addr_any, socket(), bind(), recvfrom(), getsockname() and close(). The emulated
 * pipe() descriptors of platforms/common/compat/fake_pipe.c are above 0x6000 and are intercepted by
 * --wrap=poll,--wrap=read,--wrap=write,--wrap=close,--wrap=fcntl. */
#include <dswifi9.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

extern int wiistero_is_fake_pipe_fd(int fd);

/* Linked with --wrap=fcntl. libjuice and libdatachannel call fcntl(F_GETFL/F_SETFL, O_NONBLOCK) on pipes and sockets. */
extern int __real_fcntl(int fd, int cmd, ...);

int __wrap_fcntl(int fd, int cmd, ...) {
    if (wiistero_is_fake_pipe_fd(fd)) return cmd == F_GETFL ? O_NONBLOCK : 0;
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);
    va_end(ap);
    return __real_fcntl(fd, cmd, arg);
}

/* ---------------------------------------------------------------- name resolution helpers */
int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv, socklen_t servlen,
                int flags) {
    (void)salen;
    (void)flags;
    if (!sa) return EAI_FAMILY;
    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in* sin = (const struct sockaddr_in*)sa;
        if (host && hostlen) {
            const unsigned char* b = (const unsigned char*)&sin->sin_addr;
            snprintf(host, hostlen, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        }
        if (serv && servlen) snprintf(serv, servlen, "%u", (unsigned)ntohs(sin->sin_port));
        return 0;
    }
    if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6* sin6 = (const struct sockaddr_in6*)sa;
        if (host && hostlen) {
            if (!inet_ntop(AF_INET6, &sin6->sin6_addr, host, hostlen)) return EAI_OVERFLOW;
        }
        if (serv && servlen) snprintf(serv, servlen, "%u", (unsigned)ntohs(sin6->sin6_port));
        return 0;
    }
    return EAI_FAMILY;
}

const char* gai_strerror(int code) {
    (void)code;
    return "name resolution failed";
}

/* ---------------------------------------------------------------- interfaces
 * One interface with the IPv4 address reported by dswifi. */
struct NdsIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    char name[8];
};

int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    struct in_addr gateway, mask, dns1, dns2;
    struct in_addr ip = Wifi_GetIPInfo(&gateway, &mask, &dns1, &dns2);
    if (ip.s_addr == 0 || ip.s_addr == INADDR_NONE) return 0;
    struct NdsIfAddr* c = (struct NdsIfAddr*)calloc(1, sizeof *c);
    if (!c) {
        errno = ENOMEM;
        return -1;
    }
    strcpy(c->name, "wifi0");
    c->addr.sin_len = sizeof c->addr;
    c->addr.sin_family = AF_INET;
    c->addr.sin_addr = ip;
    c->mask.sin_len = sizeof c->mask;
    c->mask.sin_family = AF_INET;
    c->mask.sin_addr = mask;
    c->ifa.ifa_name = c->name;
    c->ifa.ifa_flags = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
    c->ifa.ifa_addr = (struct sockaddr*)&c->addr;
    c->ifa.ifa_netmask = (struct sockaddr*)&c->mask;
    *ifap = &c->ifa;
    return 0;
}

void freeifaddrs(struct ifaddrs* ifa) { free(ifa); }
