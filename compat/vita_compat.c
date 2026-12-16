#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <psp2/net/netctl.h>
#include "ifaddrs.h"
#include "net/if.h"
#include "sys/ioctl.h"

#undef ioctl

int vita_compat_ioctl(int fd, unsigned long request, void *arg) {
	if (request == FIONBIO) {
		int on = arg ? *(int *)arg : 0;
		return setsockopt(fd, SOL_SOCKET, SO_NONBLOCK, &on, sizeof(on));
	}
	return -1;
}

struct vita_ifaddrs_block {
	struct ifaddrs ifa;
	struct sockaddr_in addr;
	struct sockaddr_in mask;
	char name[8];
};

int getifaddrs(struct ifaddrs **ifap) {
	SceNetCtlInfo info;
	*ifap = NULL;
	if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) < 0)
		return -1;
	struct vita_ifaddrs_block *b = calloc(1, sizeof(*b));
	if (!b)
		return -1;
	b->addr.sin_family = AF_INET;
	b->addr.sin_len = sizeof(b->addr);
	inet_pton(AF_INET, info.ip_address, &b->addr.sin_addr);
	b->mask.sin_family = AF_INET;
	b->mask.sin_len = sizeof(b->mask);
	b->mask.sin_addr.s_addr = htonl(0xffffff00);
	strcpy(b->name, "wlan0");
	b->ifa.ifa_name = b->name;
	b->ifa.ifa_flags = IFF_UP | IFF_RUNNING;
	b->ifa.ifa_addr = (struct sockaddr *)&b->addr;
	b->ifa.ifa_netmask = (struct sockaddr *)&b->mask;
	*ifap = &b->ifa;
	return 0;
}

void freeifaddrs(struct ifaddrs *ifa) {
	free(ifa);
}
