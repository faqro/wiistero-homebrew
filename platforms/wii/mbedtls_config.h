/* mbedTLS configuration for devkitPPC / libogc (Nintendo Wii). */
#ifndef WIISTERO_MBEDTLS_CONFIG_WII_H
#define WIISTERO_MBEDTLS_CONFIG_WII_H

#include "../common/mbedtls_config_console.h"

/* The Wii has ~88 MB of usable RAM: keep TLS buffers small. */
#undef MBEDTLS_SSL_MAX_CONTENT_LEN
#define MBEDTLS_SSL_MAX_CONTENT_LEN 8192

#endif
