/* dswifi's <arpa/inet.h> has no inet_pton()/inet_ntop(); mbedTLS (x509_crt.c) and libdatachannel use them.
 * Implemented in ../nds_compat.c for IPv4: dswifi has no IPv6. */
#ifndef WIISTERO_NDS_COMPAT_ARPA_INET_H
#define WIISTERO_NDS_COMPAT_ARPA_INET_H

#include_next <arpa/inet.h>
#include <sys/socket.h>

#ifndef INET_ADDRSTRLEN
#define INET_ADDRSTRLEN 16
#endif
#ifndef INET6_ADDRSTRLEN
#define INET6_ADDRSTRLEN 46
#endif

#ifdef __cplusplus
extern "C" {
#endif

int inet_pton(int af, const char* src, void* dst);
const char* inet_ntop(int af, const void* src, char* dst, socklen_t size);

#ifdef __cplusplus
}
#endif

#endif
