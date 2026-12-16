#ifndef VITA_COMPAT_SYS_IOCTL_H
#define VITA_COMPAT_SYS_IOCTL_H
#include <sys/socket.h>
#define FIONBIO 0x5421
#ifdef __cplusplus
extern "C" {
#endif
int vita_compat_ioctl(int fd, unsigned long request, void *arg);
#ifdef __cplusplus
}
#endif
#define ioctl(fd, req, arg) vita_compat_ioctl((fd), (req), (void *)(arg))
#endif
