/* Console compat: libogc and libctru lack <netinet/in_systm.h>. Standard BSD definitions. */
#ifndef WIISTERO_CONSOLE_COMPAT_IN_SYSTM_H
#define WIISTERO_CONSOLE_COMPAT_IN_SYSTM_H

#include <stdint.h>

typedef uint16_t n_short;
typedef uint32_t n_long;
typedef uint32_t n_time;

#endif
