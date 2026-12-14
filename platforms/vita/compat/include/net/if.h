/* Vita compat: VitaSDK's newlib has no <net/if.h>. libjuice only includes it (interface names come from getifaddrs()). */
#ifndef WIISTERO_VITA_COMPAT_NET_IF_H
#define WIISTERO_VITA_COMPAT_NET_IF_H

#define IF_NAMESIZE 16
#define IFNAMSIZ IF_NAMESIZE

#endif
