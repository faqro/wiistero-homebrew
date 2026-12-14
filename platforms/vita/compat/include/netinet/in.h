/* Vita compat: VitaSDK's <netinet/in.h> declares the IPv6 types but none of the IPv6 constants and helpers that libjuice,
 * usrsctp and libdatachannel mention. This wrapper adds them on top of the SDK's header; the Vita network stack is IPv4
 * only and IPv6 sockets are never created. Found before the SDK's include directory (see platform.cmake). */
#ifndef WIISTERO_VITA_COMPAT_NETINET_IN_H
#define WIISTERO_VITA_COMPAT_NETINET_IN_H

#include_next <netinet/in.h>

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef IPPROTO_ICMPV6
#define IPPROTO_ICMPV6 58
#endif
#ifndef IPPROTO_RAW
#define IPPROTO_RAW 255
#endif

#define INET6_ADDRSTRLEN 46

#define IPV6_UNICAST_HOPS 4
#define IPV6_MULTICAST_IF 9
#define IPV6_MULTICAST_HOPS 10
#define IPV6_MULTICAST_LOOP 11
#define IPV6_JOIN_GROUP 12
#define IPV6_LEAVE_GROUP 13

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
