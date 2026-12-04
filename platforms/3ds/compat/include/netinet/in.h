/* 3DS compat: libctru's <netinet/in.h> has no IPv6 (the console's network stack is IPv4 only), but libjuice,
 * usrsctp and libdatachannel still mention the IPv6 types and constants. This wrapper adds them on top of libctru's
 * header; IPv6 sockets are never created. Found before libctru's include directory (see cmake/3DSToolchain.cmake). */
#ifndef WIISTERO_3DS_COMPAT_NETINET_IN_H
#define WIISTERO_3DS_COMPAT_NETINET_IN_H

#include_next <netinet/in.h>

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IPPROTO_ICMP 1
#define IPPROTO_IPV6 41
#define IPPROTO_ICMPV6 58
#define IPPROTO_RAW 255

#define INET6_ADDRSTRLEN 46

#define IPV6_UNICAST_HOPS 4
#define IPV6_MULTICAST_IF 9
#define IPV6_MULTICAST_HOPS 10
#define IPV6_MULTICAST_LOOP 11
#define IPV6_JOIN_GROUP 12
#define IPV6_LEAVE_GROUP 13
#define IPV6_V6ONLY 26

/* Only 8- and 16-bit views: libctru's struct sockaddr_storage is 2-byte aligned, and sockaddr_in6 must fit in it. */
struct in6_addr {
    union {
        uint8_t __u6_addr8[16];
        uint16_t __u6_addr16[8];
    } __u6_addr;
};
#define s6_addr __u6_addr.__u6_addr8
#define s6_addr16 __u6_addr.__u6_addr16

/* Packed so that it can live inside a sockaddr_storage (28 bytes, 2-byte aligned) without alignment faults. */
struct __attribute__((packed)) sockaddr_in6 {
    sa_family_t sin6_family;
    in_port_t sin6_port;
    uint32_t sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t sin6_scope_id;
};

struct ipv6_mreq {
    struct in6_addr ipv6mr_multiaddr;
    unsigned int ipv6mr_interface;
};

extern const struct in6_addr in6addr_any;
extern const struct in6_addr in6addr_loopback;
#define IN6ADDR_ANY_INIT {{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}
#define IN6ADDR_LOOPBACK_INIT {{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}}}

#define IN6_IS_ADDR_UNSPECIFIED(a) (memcmp((a), &in6addr_any, sizeof(struct in6_addr)) == 0)
#define IN6_IS_ADDR_LOOPBACK(a) (memcmp((a), &in6addr_loopback, sizeof(struct in6_addr)) == 0)
#define IN6_IS_ADDR_MULTICAST(a) (((const uint8_t*)(a))[0] == 0xff)
#define IN6_IS_ADDR_LINKLOCAL(a) (((const uint8_t*)(a))[0] == 0xfe && (((const uint8_t*)(a))[1] & 0xc0) == 0x80)
#define IN6_IS_ADDR_SITELOCAL(a) (((const uint8_t*)(a))[0] == 0xfe && (((const uint8_t*)(a))[1] & 0xc0) == 0xc0)
#define IN6_IS_ADDR_V4MAPPED(a) (memcmp((a), "\0\0\0\0\0\0\0\0\0\0\xff\xff", 12) == 0)

#ifdef __cplusplus
}
#endif

#endif
