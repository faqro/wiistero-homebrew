/* mbedTLS configuration for devkitARM / calico (Nintendo DS and DS Lite). EXPERIMENTAL. */
#ifndef WIISTERO_MBEDTLS_CONFIG_NDS_H
#define WIISTERO_MBEDTLS_CONFIG_NDS_H

#include "../common/mbedtls_config_console.h"

/* 4 MiB of RAM shared by code, heap and thread stacks: keep the TLS buffers small. Servers may send records up to 16 KiB, so
 * only the outgoing buffer shrinks. The elliptic-curve tables (window size, fixed-point comb) stay at mbedTLS' defaults: they
 * cost a few KiB and make ECDSA/ECDHE several times faster, which matters a lot on a 67 MHz ARM9. */
#undef MBEDTLS_SSL_MAX_CONTENT_LEN
#define MBEDTLS_SSL_IN_CONTENT_LEN 16384
#define MBEDTLS_SSL_OUT_CONTENT_LEN 4096

#endif
