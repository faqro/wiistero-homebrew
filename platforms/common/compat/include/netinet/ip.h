/* Console compat: libogc and libctru lack <netinet/ip.h>. Standard BSD IPv4 header (bit-field order follows the
 * byte order: big-endian on the Wii's PowerPC, little-endian on the 3DS's ARM). */
#ifndef WIISTERO_CONSOLE_COMPAT_NETINET_IP_H
#define WIISTERO_CONSOLE_COMPAT_NETINET_IP_H

#include <stdint.h>
#include <netinet/in.h>
#include <netinet/in_systm.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IPVERSION 4
#define IP_MAXPACKET 65535
#define IP_DF 0x4000
#define IP_MF 0x2000
#define IP_OFFMASK 0x1fff

struct ip {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint8_t ip_hl : 4, ip_v : 4;
#else
    uint8_t ip_v : 4, ip_hl : 4;
#endif
    uint8_t ip_tos;
    uint16_t ip_len;
    uint16_t ip_id;
    uint16_t ip_off;
    uint8_t ip_ttl;
    uint8_t ip_p;
    uint16_t ip_sum;
    struct in_addr ip_src, ip_dst;
};

#ifdef __cplusplus
}
#endif

#endif
