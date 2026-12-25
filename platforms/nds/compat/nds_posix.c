/* POSIX functions that libjuice, usrsctp and libdatachannel call and dswifi does not provide: poll(), getaddrinfo(),
 * getnameinfo(), getifaddrs(), and socket-aware close()/fcntl(). Pure C, IPv4 only, like dswifi.
 *
 * dswifi sockets are small integers private to dswifi (not newlib file descriptors), so close() and fcntl() must go
 * to dswifi for them. The emulated pipe() descriptors of platforms/common/compat/fake_pipe.c are above 0x6000 and
 * are handled there; this file defines the "real" poll() and close() that fake_pipe.c chains to (it is linked with
 * --wrap=poll,--wrap=read,--wrap=write,--wrap=close). */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <nds.h>
#include <dswifi9.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

const struct in6_addr in6addr_any = IN6ADDR_ANY_INIT;
const struct in6_addr in6addr_loopback = IN6ADDR_LOOPBACK_INIT;

extern int wiistero_is_fake_pipe_fd(int fd);

/* ---------------------------------------------------------------- poll()
 * dswifi has no poll()/select(): readability is probed with a non-blocking recv(MSG_PEEK), writability is assumed.
 * The probe needs the socket to be non-blocking, which libjuice and usrsctp arrange through fcntl() (see below). */
/* Threads that poll sockets (libjuice's connection thread) get a priority above the crypto workers: calico does not time-slice,
 * so at equal priority they would wait out a whole DTLS handshake before answering the peer's STUN consent checks, and the
 * peer would drop the connection. */
#define POLLER_PRIO 0x38

int poll(struct pollfd* fds, nfds_t nfds, int timeout) {
    Thread* self = threadGetSelf();
    if (self->baseprio > POLLER_PRIO) threadSetPrio(self, POLLER_PRIO);
    unsigned waited = 0;
    for (;;) {
        int ready = 0;
        for (nfds_t k = 0; k < nfds; k++) {
            fds[k].revents = 0;
            if (fds[k].fd < 0) continue;
            if (fds[k].events & POLLOUT) fds[k].revents |= POLLOUT;
            if (fds[k].events & POLLIN) {
                char c;
                struct sockaddr_in from;
                socklen_t fromLen = sizeof from;
                ssize_t n = recvfrom(fds[k].fd, &c, 1, MSG_PEEK, (struct sockaddr*)&from, &fromLen);
                if (n > 0) fds[k].revents |= POLLIN;
                else if (n == 0) fds[k].revents |= POLLIN | POLLHUP; /* closed (TCP) */
                else if (errno == EMSGSIZE) fds[k].revents |= POLLIN; /* dswifi: a datagram is waiting but is longer than the 1-byte probe */
                else if (errno == EINVAL) { /* dswifi: nothing to read yet on this socket */ }
                else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINPROGRESS) fds[k].revents |= POLLERR;
            }
            if (fds[k].revents) ready++;
        }
        if (ready > 0) return ready;
        if (timeout >= 0 && waited >= (unsigned)timeout) return 0;
        unsigned slice = 5;
        if (timeout >= 0 && (unsigned)timeout - waited < slice) slice = (unsigned)timeout - waited;
        threadSleep(slice * 1000u);
        waited += slice;
    }
}

/* ---------------------------------------------------------------- close(), fcntl() */
int close(int fd) {
    if (wiistero_is_fake_pipe_fd(fd)) return 0;
    return closesocket(fd);
}

/* Linked with --wrap=fcntl. libjuice and libdatachannel set O_NONBLOCK on sockets and on their pipes. */
int __wrap_fcntl(int fd, int cmd, ...) {
    if (wiistero_is_fake_pipe_fd(fd)) return cmd == F_GETFL ? O_NONBLOCK : 0;
    if (cmd == F_SETFL) {
        va_list ap;
        va_start(ap, cmd);
        int flags = va_arg(ap, int);
        va_end(ap);
        int nb = (flags & O_NONBLOCK) ? 1 : 0;
        return ioctl(fd, FIONBIO, &nb);
    }
    if (cmd == F_GETFL) return 0;
    return 0;
}

/* ---------------------------------------------------------------- name resolution */
static int parsePort(const char* service, int* port) {
    *port = 0;
    if (!service) return 0;
    char* end = NULL;
    long v = strtol(service, &end, 10);
    if (end == service || *end != '\0' || v < 0 || v > 65535) return EAI_SERVICE;
    *port = (int)v;
    return 0;
}

int getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res) {
    int family = hints ? hints->ai_family : AF_UNSPEC;
    int socktype = hints ? hints->ai_socktype : 0;
    int protocol = hints ? hints->ai_protocol : 0;
    int flags = hints ? hints->ai_flags : 0;
    if (family != AF_UNSPEC && family != AF_INET) return EAI_FAMILY;
    int port;
    int rc = parsePort(service, &port);
    if (rc) return rc;

    struct in_addr ip;
    if (!node) {
        ip.s_addr = (flags & AI_PASSIVE) ? htonl(INADDR_ANY) : htonl(0x7F000001u);
    } else if (inet_aton(node, &ip) == 0) {
        if (flags & AI_NUMERICHOST) return EAI_NONAME;
        struct hostent* he = gethostbyname(node);
        if (!he || !he->h_addr_list || !he->h_addr_list[0]) return EAI_NONAME;
        memcpy(&ip.s_addr, he->h_addr_list[0], sizeof ip.s_addr);
    }
    /* One entry per requested socket type, so that callers that leave it unset still find the one they want. */
    int types[2] = {socktype, 0};
    int count = 1;
    if (!socktype) {
        types[0] = SOCK_STREAM;
        types[1] = SOCK_DGRAM;
        count = 2;
    }
    struct addrinfo* head = NULL;
    struct addrinfo** tail = &head;
    for (int i = 0; i < count; i++) {
        struct addrinfo* ai = (struct addrinfo*)calloc(1, sizeof *ai + sizeof(struct sockaddr_in));
        if (!ai) {
            freeaddrinfo(head);
            return EAI_MEMORY;
        }
        struct sockaddr_in* sin = (struct sockaddr_in*)(ai + 1);
        sin->sin_family = AF_INET;
        sin->sin_port = htons((uint16_t)port);
        sin->sin_addr = ip;
        ai->ai_family = AF_INET;
        ai->ai_socktype = types[i];
        ai->ai_protocol = protocol ? protocol : (types[i] == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP);
        ai->ai_addrlen = sizeof *sin;
        ai->ai_addr = (struct sockaddr*)sin;
        *tail = ai;
        tail = &ai->ai_next;
    }
    *res = head;
    return 0;
}

void freeaddrinfo(struct addrinfo* res) {
    while (res) {
        struct addrinfo* next = res->ai_next;
        free(res);
        res = next;
    }
}

int getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, socklen_t hostlen, char* serv, socklen_t servlen,
                int flags) {
    (void)salen;
    (void)flags;
    if (sa->sa_family != AF_INET) return EAI_FAMILY;
    const struct sockaddr_in* sin = (const struct sockaddr_in*)sa;
    if (host && hostlen) {
        const unsigned char* b = (const unsigned char*)&sin->sin_addr;
        snprintf(host, hostlen, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    }
    if (serv && servlen) snprintf(serv, servlen, "%u", (unsigned)ntohs(sin->sin_port));
    return 0;
}

const char* gai_strerror(int code) {
    (void)code;
    return "name resolution failed";
}

/* ---------------------------------------------------------------- interfaces
 * One interface with one IPv4 address, from dswifi. */
struct NdsIfAddr {
    struct ifaddrs ifa;
    struct sockaddr_in addr;
    struct sockaddr_in mask;
    char name[8];
};

int getifaddrs(struct ifaddrs** ifap) {
    *ifap = NULL;
    struct in_addr gateway, mask;
    struct in_addr ip = Wifi_GetIPInfo(&gateway, &mask, NULL, NULL);
    if (ip.s_addr == 0) return 0;
    struct NdsIfAddr* c = (struct NdsIfAddr*)calloc(1, sizeof *c);
    if (!c) {
        errno = ENOMEM;
        return -1;
    }
    strcpy(c->name, "wifi0");
    c->addr.sin_family = AF_INET;
    c->addr.sin_addr = ip;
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

/* ---------------------------------------------------------------- socket(), bind()
 * Linked with --wrap=socket,--wrap=bind. dswifi's socket() fails with EINVAL unless the protocol is 0, and libjuice asks
 * for IPPROTO_UDP. Its bind() does not choose a port for port 0, which libjuice uses for its ICE sockets. */
extern int __real_socket(int domain, int type, int protocol);
extern int __real_bind(int fd, const struct sockaddr* addr, socklen_t len);

int __wrap_socket(int domain, int type, int protocol) {
    (void)protocol;
    return __real_socket(domain, type, 0);
}

int __wrap_bind(int fd, const struct sockaddr* addr, socklen_t len) {
    if (addr && addr->sa_family == AF_INET && len >= sizeof(struct sockaddr_in) &&
        ((const struct sockaddr_in*)addr)->sin_port == 0) {
        static unsigned short next = 0;
        struct sockaddr_in sin = *(const struct sockaddr_in*)addr;
        if (next == 0) next = (unsigned short)(49152u + (tickGetCount() % 8000u));
        for (int attempt = 0; attempt < 64; attempt++) {
            sin.sin_port = htons(next);
            next = next >= 65000 ? 49152 : next + 1;
            if (__real_bind(fd, (const struct sockaddr*)&sin, sizeof sin) == 0) return 0;
        }
        return -1;
    }
    return __real_bind(fd, addr, len);
}

/* dswifi's recvfrom() and getsockname() leave sa_family at 0 in the address they return; libjuice rejects such addresses
 * ("Unknown address family 0") and so cannot match ICE connectivity checks to their senders. Linked with
 * --wrap=recvfrom,--wrap=getsockname. */
extern ssize_t __real_recvfrom(int fd, void* buf, size_t len, int flags, struct sockaddr* addr, socklen_t* alen);
extern int __real_getsockname(int fd, struct sockaddr* addr, socklen_t* alen);

ssize_t __wrap_recvfrom(int fd, void* buf, size_t len, int flags, struct sockaddr* addr, socklen_t* alen) {
    ssize_t n = __real_recvfrom(fd, buf, len, flags, addr, alen);
    if (n >= 0 && addr && addr->sa_family == 0) addr->sa_family = AF_INET;
    return n;
}

int __wrap_getsockname(int fd, struct sockaddr* addr, socklen_t* alen) {
    int rc = __real_getsockname(fd, addr, alen);
    if (rc == 0 && addr && addr->sa_family == 0) addr->sa_family = AF_INET;
    return rc;
}
