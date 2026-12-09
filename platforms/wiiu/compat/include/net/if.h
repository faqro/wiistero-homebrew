/* Wii U compat: WUT has no <net/if.h>. libjuice only includes it (interface names come from getifaddrs()). */
#ifndef WIISTERO_WIIU_COMPAT_NET_IF_H
#define WIISTERO_WIIU_COMPAT_NET_IF_H

#define IF_NAMESIZE 16
#define IFNAMSIZ IF_NAMESIZE

#endif
