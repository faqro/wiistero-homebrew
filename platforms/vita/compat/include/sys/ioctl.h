/* Vita compat: VitaSDK's newlib has no <sys/ioctl.h>. usrsctp only includes it; sockets are switched to
 * non-blocking mode with fcntl() or SO_NONBLOCK. */
#ifndef WIISTERO_VITA_COMPAT_SYS_IOCTL_H
#define WIISTERO_VITA_COMPAT_SYS_IOCTL_H

#ifdef __cplusplus
extern "C" {
#endif

#define FIONREAD 0x4004667f
#define FIONBIO 0x8004667e

int ioctl(int fd, unsigned long request, ...);

#ifdef __cplusplus
}
#endif

#endif
