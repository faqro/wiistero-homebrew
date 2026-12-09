/* POSIX functions that libjuice/usrsctp/libdatachannel call and WUT does not provide: interface enumeration, and
 * wrappers around WUT's socket layer: an IPv4-only getaddrinfo(), a socket() that refuses other families locally and
 * an fcntl() that leaves the emulated pipe() descriptors of platforms/common/compat/fake_pipe.c alone. The pipe()
 * emulation and the random source shared with the other console ports live there. Pure C and independent of the rest
 * of Wiistero. IPv4 only, like nsysnet. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <nn/ac.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

/* ---------------------------------------------------------------- IPv6 constants
 * Declared by this port's netinet/in.h wrapper (compat/include/netinet/in.h). */

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

/* ---------------------------------------------------------------- interfaces */

/* nn::ac::GetAssignedSubnet(uint32_t*) is a C++ symbol in libwut's nn_ac stubs that WUT declares for C++ only. nn::Result
 * and NNResult are the same one-word struct, so they are returned the same way. */
extern NNResult wiistero_ac_get_subnet(uint32_t* mask) __asm__("GetAssignedSubnet__Q2_2nn2acFPUl");

struct WiiUIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    struct sockaddr_in broadcast;
    char name[8];
};

/* The Wii U has exactly one network interface with one IPv4 address (host byte order is network byte order on the
 * Espresso); the AC library reports its configuration. */
int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    uint32_t ip = 0, netmask = 0;
    if (NNResult_IsFailure(ACGetAssignedAddress(&ip)) || ip == 0) return 0; /* offline: no interfaces */
    if (NNResult_IsFailure(wiistero_ac_get_subnet(&netmask)) || netmask == 0) netmask = 0xFFFFFF00u; /* the common home-LAN case */
    struct WiiUIfAddr* w = (struct WiiUIfAddr*)calloc(1, sizeof *w);
    if (!w) {
        errno = ENOMEM;
        return -1;
    }
    strcpy(w->name, "wlan0");
    w->addr.sin_family = AF_INET;
    w->addr.sin_addr.s_addr = ip;
    w->mask.sin_family = AF_INET;
    w->mask.sin_addr.s_addr = netmask;
    w->broadcast.sin_family = AF_INET;
    w->broadcast.sin_addr.s_addr = ip | ~netmask;
    w->ifa.ifa_name = w->name;
    w->ifa.ifa_flags = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
    w->ifa.ifa_addr = (struct sockaddr*)&w->addr;
    w->ifa.ifa_netmask = (struct sockaddr*)&w->mask;
    w->ifa.ifa_broadaddr = (struct sockaddr*)&w->broadcast;
    *ifap = &w->ifa;
    return 0;
}

void freeifaddrs(struct ifaddrs* ifa) { free(ifa); }

/* ---------------------------------------------------------------- socket()
 * nsysnet has no IPv6. libjuice still tries an AF_INET6 socket first: refuse it here instead of handing an unknown
 * family to the system library. Linked with --wrap=socket (see platform.cmake). */

extern int __real_socket(int domain, int type, int protocol);

int __wrap_socket(int domain, int type, int protocol) {
    if (domain != AF_INET) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    return __real_socket(domain, type, protocol);
}

/* ---------------------------------------------------------------- name resolution
 * libjuice asks for AF_UNSPEC with AI_ADDRCONFIG and a NULL node to bind to any address; nsysnet implements only
 * AI_PASSIVE, AI_CANONNAME and AI_NUMERICHOST (anything else may fail the lookup), has no IPv6 and no reverse DNS, and
 * the Cemu emulator's version cannot handle a NULL node, freeaddrinfo() or getnameinfo() at all. So: everything that
 * needs no DNS (a NULL node, a dotted-quad address) is answered here, other names go to nsysnet as IPv4-only
 * lookups, and numeric getnameinfo() is done locally. Linked with --wrap=getaddrinfo,--wrap=freeaddrinfo,
 * --wrap=getnameinfo (see platform.cmake). */

extern int __real_getaddrinfo(const char* node, const char* service, const struct addrinfo* hints,
                              struct addrinfo** res);
extern void __real_freeaddrinfo(struct addrinfo* res);

static char gLocalAddrInfoMarker; /* ai_canonname of the nodes built below tells freeaddrinfo() they are ours */

struct WiiUAddrInfo {
    struct addrinfo ai;
    struct sockaddr_in sin;
};

/* A decimal port number; -1 if the service is not one. */
static long parse_port(const char* service) {
    if (!service) return 0;
    char* end = NULL;
    unsigned long p = strtoul(service, &end, 10);
    if (end == service || *end || p > 65535) return -1;
    return (long)p;
}

int __wrap_getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res) {
    struct addrinfo ipv4;
    memset(&ipv4, 0, sizeof ipv4);
    if (hints) ipv4 = *hints;
    if (ipv4.ai_family != AF_UNSPEC && ipv4.ai_family != AF_INET) return EAI_FAMILY;
    ipv4.ai_family = AF_INET;
    if (!node && !service) return EAI_NONAME;

    long port = parse_port(service);
    struct in_addr addr;
    int local = 0;
    if (!node) {
        addr.s_addr = (ipv4.ai_flags & AI_PASSIVE) ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);
        local = 1;
    } else if (inet_aton(node, &addr)) {
        local = 1;
    } else if (ipv4.ai_flags & AI_NUMERICHOST) {
        return EAI_NONAME;
    }
    if (local && port >= 0) {
        struct WiiUAddrInfo* w = (struct WiiUAddrInfo*)calloc(1, sizeof *w);
        if (!w) return EAI_MEMORY;
        w->sin.sin_family = AF_INET;
        w->sin.sin_port = htons((uint16_t)port);
        w->sin.sin_addr = addr;
        w->ai.ai_family = AF_INET;
        w->ai.ai_socktype = ipv4.ai_socktype;
        w->ai.ai_protocol = ipv4.ai_protocol;
        w->ai.ai_addrlen = sizeof w->sin;
        w->ai.ai_addr = (struct sockaddr*)&w->sin;
        w->ai.ai_canonname = &gLocalAddrInfoMarker;
        *res = &w->ai;
        return 0;
    }
    ipv4.ai_flags &= AI_PASSIVE | AI_CANONNAME | AI_NUMERICHOST;
    return __real_getaddrinfo(node, service, &ipv4, res);
}

void __wrap_freeaddrinfo(struct addrinfo* ai) {
    if (ai && ai->ai_canonname == &gLocalAddrInfoMarker) {
        while (ai) {
            struct addrinfo* next = ai->ai_next;
            free(ai); /* the node is the first member of a WiiUAddrInfo */
            ai = next;
        }
        return;
    }
    __real_freeaddrinfo(ai);
}

int __wrap_getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv,
                       socklen_t servlen, int flags) {
    (void)flags; /* no reverse DNS: always numeric */
    if (!sa || salen < sizeof(struct sockaddr_in) || sa->sa_family != AF_INET) return EAI_FAMILY;
    const struct sockaddr_in* sin = (const struct sockaddr_in*)sa;
    if (host && hostlen) {
        if (!inet_ntop(AF_INET, &sin->sin_addr, host, hostlen)) return EAI_OVERFLOW;
    }
    if (serv && servlen) {
        int n = snprintf(serv, servlen, "%u", (unsigned)ntohs(sin->sin_port));
        if (n < 0 || (socklen_t)n >= servlen) return EAI_OVERFLOW;
    }
    return 0;
}

/* ---------------------------------------------------------------- fcntl()
 * libjuice and libdatachannel put both ends of their pipe() into non-blocking mode. The emulated pipes are always
 * non-blocking, so there is nothing to do for them; WUT's fcntl() only knows its own sockets. Linked with
 * --wrap=fcntl (see platform.cmake). */

extern int wiistero_is_fake_pipe_fd(int fd);
extern int __real_fcntl(int fd, int cmd, ...);

int __wrap_fcntl(int fd, int cmd, ...) {
    if (wiistero_is_fake_pipe_fd(fd)) return cmd == F_GETFL ? O_NONBLOCK : 0;
    if (cmd == F_GETFL || cmd == F_GETFD) return __real_fcntl(fd, cmd);
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);
    va_end(ap);
    return __real_fcntl(fd, cmd, arg);
}
