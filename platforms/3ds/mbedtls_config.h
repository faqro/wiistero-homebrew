/* mbedTLS configuration for devkitARM / libctru (Nintendo 3DS). */
#ifndef WIISTERO_MBEDTLS_CONFIG_3DS_H
#define WIISTERO_MBEDTLS_CONFIG_3DS_H

#include "../common/mbedtls_config_console.h"

/* An Old 3DS application has as little as 64 MB shared between its heap and linear memory, and a game needs most of
 * that: keep TLS buffers small. */
#undef MBEDTLS_SSL_MAX_CONTENT_LEN
#define MBEDTLS_SSL_MAX_CONTENT_LEN 8192

#endif
