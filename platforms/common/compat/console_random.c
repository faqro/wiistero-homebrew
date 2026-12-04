/* Random source for the C code of the console ports (libjuice, usrsctp): the platform layer registers Wiistero's
 * CSPRNG before any WebRTC code runs, and wiistero_console_random_buf() never falls back to something predictable.
 * Pure C and independent of the rest of Wiistero. */
#include <stdlib.h>

typedef void (*wiistero_random_fn)(void* buf, size_t len);
static wiistero_random_fn gRandom = NULL;

void wiistero_console_set_random(wiistero_random_fn fn) { gRandom = fn; }

void wiistero_console_random_buf(void* buf, size_t len) {
    if (!gRandom) abort();
    gRandom(buf, len);
}
