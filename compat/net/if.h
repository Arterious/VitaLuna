#ifndef VITA_COMPAT_NET_IF_H
#define VITA_COMPAT_NET_IF_H
#include <sys/socket.h>
#define IFF_UP 0x1
#define IFF_BROADCAST 0x2
#define IFF_LOOPBACK 0x8
#define IFF_RUNNING 0x40
#define IFF_MULTICAST 0x8000
#define IF_NAMESIZE 16
#define IFNAMSIZ IF_NAMESIZE
static inline unsigned int if_nametoindex(const char *name) { (void)name; return 0; }
static inline char *if_indextoname(unsigned int idx, char *buf) { (void)idx; (void)buf; return 0; }
#endif
