/* POSIX functions that libjuice/usrsctp/libdatachannel call and VitaSDK's newlib does not provide: IPv6 constants,
 * interface enumeration, and wrappers: an IPv4-only getaddrinfo(), an fcntl() that leaves the emulated pipe()
 * descriptors of platforms/common/compat/fake_pipe.c alone and a pthread_create() that gives worker threads a bigger
 * stack. The pipe() emulation and the random source shared with the other console ports live in platforms/common/compat.
 * Pure C and independent of the rest of Wiistero. IPv4 only, like the Vita network stack. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#include <psp2/net/netctl.h>

/* Build-time tuning: stack size of worker threads (std::thread) in bytes. */
#ifndef WIISTERO_VITA_THREAD_STACK_SIZE
#define WIISTERO_VITA_THREAD_STACK_SIZE (256u * 1024u)
#endif

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

/* ---------------------------------------------------------------- interfaces */

struct VitaIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    char name[8];
};

static int ipFromInfo(int code, struct in_addr* out) {
    SceNetCtlInfo info;
    memset(&info, 0, sizeof info);
    if (sceNetCtlInetGetInfo(code, &info) < 0) return -1;
    return inet_pton(AF_INET, code == SCE_NETCTL_INFO_GET_IP_ADDRESS ? info.ip_address : info.netmask, out) == 1 ? 0 : -1;
}

/* The Vita has exactly one network interface with one IPv4 address; SceNetCtl reports its configuration. */
int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    struct in_addr ip, netmask;
    if (ipFromInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &ip) < 0 || ip.s_addr == 0) return 0; /* offline: no interfaces */
    if (ipFromInfo(SCE_NETCTL_INFO_GET_NETMASK, &netmask) < 0) netmask.s_addr = htonl(0xFFFFFF00u);
    struct VitaIfAddr* c = (struct VitaIfAddr*)calloc(1, sizeof *c);
    if (!c) {
        errno = ENOMEM;
        return -1;
    }
    strcpy(c->name, "wlan0");
    c->addr.sin_len = sizeof c->addr;
    c->addr.sin_family = AF_INET;
    c->addr.sin_addr = ip;
    c->mask.sin_len = sizeof c->mask;
    c->mask.sin_family = AF_INET;
    c->mask.sin_addr = netmask;
    c->ifa.ifa_name = c->name;
    c->ifa.ifa_flags = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
    c->ifa.ifa_addr = (struct sockaddr*)&c->addr;
    c->ifa.ifa_netmask = (struct sockaddr*)&c->mask;
    *ifap = &c->ifa;
    return 0;
}

void freeifaddrs(struct ifaddrs* ifa) { free(ifa); }

/* ---------------------------------------------------------------- ioctl()
 * libjuice switches its sockets to non-blocking mode with ioctl(FIONBIO), which newlib lacks: SceNet's equivalent is
 * the SO_NONBLOCK socket option. */

int ioctl(int fd, unsigned long request, ...) {
    if (request != FIONBIO) {
        errno = EINVAL;
        return -1;
    }
    va_list ap;
    va_start(ap, request);
    const int* enable = va_arg(ap, const int*);
    va_end(ap);
    int on = enable && *enable ? 1 : 0;
    return setsockopt(fd, SOL_SOCKET, SO_NONBLOCK, &on, sizeof on);
}

/* ---------------------------------------------------------------- getaddrinfo()
 * The console's network stack is IPv4 only, but libjuice asks for AF_UNSPEC: resolve IPv4 only so that it never tries
 * IPv6 servers. Linked with --wrap=getaddrinfo (see platform.cmake). */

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
 * non-blocking, so there is nothing to do for them. Linked with --wrap=fcntl (see platform.cmake). */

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

/* ---------------------------------------------------------------- pthread_create()
 * std::thread creates threads with the default attributes, whose stack is too small for libdatachannel's worker
 * threads (usrsctp's call chains plus logging). Linked with --wrap=pthread_create (see platform.cmake). */

extern int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg);

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start)(void*), void* arg) {
    if (attr) return __real_pthread_create(thread, attr, start, arg);
    pthread_attr_t sized;
    pthread_attr_init(&sized);
    pthread_attr_setstacksize(&sized, WIISTERO_VITA_THREAD_STACK_SIZE);
    int rc = __real_pthread_create(thread, &sized, start, arg);
    pthread_attr_destroy(&sized);
    return rc;
}

/* Called from the platform layer so that this object is always pulled out of the static library. */
void wiistero_vita_compat_init(void) {}
