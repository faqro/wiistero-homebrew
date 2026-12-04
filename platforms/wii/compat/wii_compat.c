/* POSIX functions that libjuice/usrsctp/libdatachannel call and libogc does not provide: interface enumeration,
 * name resolution on top of net_gethostbyname() and ioctl(FIONBIO). The pipe() emulation and the random source
 * shared with the 3DS port live in platforms/common/compat. Pure C and independent of the rest of Wiistero.
 * IPv4 only, like libogc. */
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <network.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/filio.h>
#include <sys/ioctl.h>
#include <sys/iosupport.h>
#include <unistd.h>

/* ---------------------------------------------------------------- interfaces */

struct WiiIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    char name[8];
};

/* The Wii has exactly one network interface with one IPv4 address. */
int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    u32 ip = net_gethostip();
    if (ip == 0) return 0;
    struct WiiIfAddr* w = (struct WiiIfAddr*)calloc(1, sizeof *w);
    if (!w) return -1;
    strcpy(w->name, "wl0");
    w->addr.sin_len = sizeof w->addr;
    w->addr.sin_family = AF_INET;
    w->addr.sin_addr.s_addr = ip;
    w->mask.sin_len = sizeof w->mask;
    w->mask.sin_family = AF_INET;
    w->mask.sin_addr.s_addr = 0xFFFFFF00u; /* libogc does not expose the netmask; /24 is the common home-LAN case */
    w->ifa.ifa_name = w->name;
    w->ifa.ifa_flags = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
    w->ifa.ifa_addr = (struct sockaddr*)&w->addr;
    w->ifa.ifa_netmask = (struct sockaddr*)&w->mask;
    *ifap = &w->ifa;
    return 0;
}

void freeifaddrs(struct ifaddrs* ifa) { free(ifa); }

/* ---------------------------------------------------------------- name resolution */

static pthread_mutex_t gResolveLock = PTHREAD_MUTEX_INITIALIZER; /* net_gethostbyname() returns static storage */

struct WiiAddrInfo {
    struct addrinfo ai; /* must stay first: freeaddrinfo() frees the node through this pointer */
    struct sockaddr_in sin;
};

int getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res) {
    int flags = hints ? hints->ai_flags : 0;
    int family = hints ? hints->ai_family : AF_UNSPEC;
    int socktype = hints ? hints->ai_socktype : 0;
    int protocol = hints ? hints->ai_protocol : 0;
    if (!node && !service) return EAI_NONAME;
    if (family != AF_UNSPEC && family != AF_INET) return EAI_FAMILY;

    unsigned port = 0;
    if (service) {
        char* end = NULL;
        unsigned long p = strtoul(service, &end, 10);
        if (end == service || *end || p > 65535) return EAI_SERVICE;
        port = (unsigned)p;
    }

    uint32_t addrs[8];
    int count = 0;
    if (!node) {
        addrs[count++] = (flags & AI_PASSIVE) ? INADDR_ANY : htonl(INADDR_LOOPBACK);
    } else {
        struct in_addr numeric;
        if (inet_aton(node, &numeric)) {
            addrs[count++] = numeric.s_addr;
        } else {
            if (flags & AI_NUMERICHOST) return EAI_NONAME;
            pthread_mutex_lock(&gResolveLock);
            struct hostent* he = net_gethostbyname(node);
            if (he && he->h_addrtype == AF_INET && he->h_addr_list) {
                for (int i = 0; he->h_addr_list[i] && count < 8; i++) memcpy(&addrs[count++], he->h_addr_list[i], 4);
            }
            pthread_mutex_unlock(&gResolveLock);
            if (count == 0) return EAI_NONAME;
        }
    }

    struct addrinfo* head = NULL;
    struct addrinfo** tail = &head;
    for (int i = 0; i < count; i++) {
        struct WiiAddrInfo* w = (struct WiiAddrInfo*)calloc(1, sizeof *w);
        if (!w) {
            freeaddrinfo(head);
            return EAI_MEMORY;
        }
        w->sin.sin_len = sizeof w->sin;
        w->sin.sin_family = AF_INET;
        w->sin.sin_port = htons((uint16_t)port);
        w->sin.sin_addr.s_addr = addrs[i];
        w->ai.ai_family = AF_INET;
        w->ai.ai_socktype = socktype;
        w->ai.ai_protocol = protocol;
        w->ai.ai_addrlen = sizeof w->sin;
        w->ai.ai_addr = (struct sockaddr*)&w->sin;
        *tail = &w->ai;
        tail = &w->ai.ai_next;
    }
    *res = head;
    return 0;
}

void freeaddrinfo(struct addrinfo* ai) {
    while (ai) {
        struct addrinfo* next = ai->ai_next;
        free(ai);
        ai = next;
    }
}

int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv,
                socklen_t servlen, int flags) {
    (void)flags; /* no reverse DNS on the Wii: always numeric */
    /* libogc's recvfrom() may report a shorter length than sizeof(sockaddr_in): only the family, port and address
     * (8 bytes) are meaningful, so do not insist on more. */
    if (!sa || salen < 8 || sa->sa_family != AF_INET) return EAI_FAMILY;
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

const char* gai_strerror(int code) {
    switch (code) {
    case EAI_NONAME: return "name or service not known";
    case EAI_FAMILY: return "address family not supported";
    case EAI_SERVICE: return "service not supported";
    case EAI_MEMORY: return "out of memory";
    case EAI_OVERFLOW: return "buffer overflow";
    default: return "resolver error";
    }
}

/* ---------------------------------------------------------------- ioctl(FIONBIO)
 * libogc's POSIX socket() returns a descriptor whose handle wraps a net_socket() id; its fcntl() does not reach
 * IOS, so a socket would stay blocking. Set the mode on the wrapped id instead. */

static int soc_net_fd(int fd) {
    const __handle* h = __get_handle(fd);
    if (!h || !h->fileStruct) return -1;
    return *(const int*)h->fileStruct;
}

int ioctl(int fd, int request, ...) {
    if ((unsigned)request == (unsigned)FIONBIO) {
        __builtin_va_list ap;
        __builtin_va_start(ap, request);
        const int* on = __builtin_va_arg(ap, const int*);
        __builtin_va_end(ap);
        int netFd = soc_net_fd(fd);
        if (netFd < 0) {
            errno = EBADF;
            return -1;
        }
        u32 value = (on && *on) ? 1 : 0;
        s32 rc = net_ioctl(netFd, FIONBIO, &value);
        if (rc < 0) {
            errno = -rc;
            return -1;
        }
        return 0;
    }
    errno = ENOTSUP;
    return -1;
}
