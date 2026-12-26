/* NDS compat (BlocksDS): picolibc only exposes CLOCK_MONOTONIC under _POSIX_MONOTONIC_CLOCK or _GNU_SOURCE. */
#ifndef WIISTERO_NDS_COMPAT_TIME_H
#define WIISTERO_NDS_COMPAT_TIME_H

#include_next <time.h>

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC (4)
#endif

#endif
