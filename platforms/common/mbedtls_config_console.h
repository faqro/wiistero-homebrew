/* mbedTLS configuration shared by the console ports (platforms/wii, platforms/3ds): no OS entropy source,
 * no POSIX clock, no networking/filesystem helpers. A port's own mbedtls_config.h includes this file and adds its
 * memory budget. Extends the core's base configuration, shared by every platform. */
#ifndef WIISTERO_MBEDTLS_CONFIG_CONSOLE_H
#define WIISTERO_MBEDTLS_CONFIG_CONSOLE_H

/* Defined by the core's dependencies.cmake: the path of cmake/wiistero_mbedtls_config.h. */
#include WIISTERO_BASE_MBEDTLS_CONFIG

/* No /dev/urandom, getrandom() or BCrypt on a console: Wiistero registers its own entropy source (the port's
 * platform_<name>.cpp, gatherEntropy()) with the entropy collector. */
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_NO_DEFAULT_ENTROPY_SOURCES

/* mbedtls_ms_time() is provided by the port's platform_<name>.cpp. */
#define MBEDTLS_PLATFORM_MS_TIME_ALT

/* Random numbers requested through PSA Crypto (libdatachannel's DTLS and TLS 1.3 call psa_crypto_init()) come from
 * Wiistero's own CSPRNG: mbedtls_psa_external_get_random() in platforms/common/console_mbedtls.cpp. It mixes
 * the console's entropy source with anything the game feeds to wiistero::addEntropy(). */
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG

/* Networking, filesystem and timing helpers are provided by Wiistero's platform layer. */
#undef MBEDTLS_NET_C
#undef MBEDTLS_TIMING_C
#undef MBEDTLS_PSA_ITS_FILE_C
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C

#endif
