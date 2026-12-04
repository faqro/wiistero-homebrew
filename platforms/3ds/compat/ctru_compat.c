/* POSIX functions that libjuice/usrsctp/libdatachannel call and libctru does not provide: interface enumeration,
 * and wrappers: an IPv4-only getaddrinfo() and an fcntl() that leaves the emulated pipe() descriptors of
 * platforms/common/compat/fake_pipe.c alone. The
 * pipe() emulation and the random source shared with the Wii port live there. Pure C and independent of the rest of
 * Wiistero. IPv4 only, like the 3DS network stack. */
#include <3ds/types.h>
#include <3ds/services/soc.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

/* ---------------------------------------------------------------- IPv6 constants
 * Declared by this port's netinet/in.h wrapper (compat/include/netinet/in.h). */

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

/* ---------------------------------------------------------------- interfaces */

struct CtrIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    struct sockaddr_in broadcast;
    char name[8];
};

/* The 3DS has exactly one network interface with one IPv4 address; the SOC service reports its configuration. */
int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    struct in_addr ip, netmask, broadcast;
    memset(&ip, 0, sizeof ip);
    memset(&netmask, 0, sizeof netmask);
    memset(&broadcast, 0, sizeof broadcast);
    if (SOCU_GetIPInfo(&ip, &netmask, &broadcast) < 0 || ip.s_addr == 0) return 0; /* offline: no interfaces */
    struct CtrIfAddr* c = (struct CtrIfAddr*)calloc(1, sizeof *c);
    if (!c) {
        errno = ENOMEM;
        return -1;
    }
    strcpy(c->name, "wlan0");
    c->addr.sin_family = AF_INET;
    c->addr.sin_addr = ip;
    c->mask.sin_family = AF_INET;
    c->mask.sin_addr = netmask;
    c->broadcast.sin_family = AF_INET;
    c->broadcast.sin_addr = broadcast;
    c->ifa.ifa_name = c->name;
    c->ifa.ifa_flags = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
    c->ifa.ifa_addr = (struct sockaddr*)&c->addr;
    c->ifa.ifa_netmask = (struct sockaddr*)&c->mask;
    c->ifa.ifa_broadaddr = (struct sockaddr*)&c->broadcast;
    *ifap = &c->ifa;
    return 0;
}

void freeifaddrs(struct ifaddrs* ifa) { free(ifa); }

/* ---------------------------------------------------------------- getaddrinfo()
 * The console's network stack is IPv4 only, but libjuice asks for AF_UNSPEC: it then tries to bind an IPv6 socket
 * (ENODEV) and sends STUN requests to the servers' IPv6 addresses (EAFNOSUPPORT) when the resolver returns any, which
 * only produces warnings and wasted attempts. Resolve IPv4 only. Linked with --wrap=getaddrinfo (see platform.cmake). */

extern int __real_getaddrinfo(const char* node, const char* service, const struct addrinfo* hints,
                              struct addrinfo** res);

int __wrap_getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res) {
    struct addrinfo ipv4;
    memset(&ipv4, 0, sizeof ipv4);
    if (hints) ipv4 = *hints;
    if (ipv4.ai_family == AF_UNSPEC) ipv4.ai_family = AF_INET;
    return __real_getaddrinfo(node, service, &ipv4, res);
}

/* ---------------------------------------------------------------- fcntl()
 * libjuice and libdatachannel put both ends of their pipe() into non-blocking mode. The emulated pipes are always
 * non-blocking, so there is nothing to do for them; libctru's fcntl() only knows its own sockets. Linked with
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
