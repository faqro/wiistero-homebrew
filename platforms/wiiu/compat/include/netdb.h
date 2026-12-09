/* Wii U compat: WUT's <netdb.h> lacks AI_NUMERICSERV, which libjuice passes to getaddrinfo(). nsysnet parses a numeric
 * service string anyway, and compat/wiiu_compat.c strips the flag before calling the system library. Found before
 * WUT's include directory (see platform.cmake). */
#ifndef WIISTERO_WIIU_COMPAT_NETDB_H
#define WIISTERO_WIIU_COMPAT_NETDB_H

#include_next <netdb.h>

#ifndef AI_NUMERICSERV
#define AI_NUMERICSERV 0x0400
#endif

#endif
