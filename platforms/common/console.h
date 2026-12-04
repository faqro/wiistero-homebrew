/* Interface of the console helpers in platforms/common (libogc / libctru modules). */
#ifndef WIISTERO_PLATFORM_COMMON_CONSOLE_H
#define WIISTERO_PLATFORM_COMMON_CONSOLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* compat/console_random.c: registers the CSPRNG that libjuice and usrsctp draw their random numbers from. */
void wiistero_console_set_random(void (*fn)(void* buf, size_t len));

/* console_mbedtls.cpp: does nothing. Calling it from the platform layer makes the linker pull the object that
 * provides mbedtls_psa_external_get_random() out of the static library; mbedTLS comes later on the link line. */
void wiistero_console_mbedtls_init(void);

#ifdef __cplusplus
}
#endif

#endif
