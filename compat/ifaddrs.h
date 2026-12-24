/* SPDW kodi-vita: compatibilita' POSIX per PS Vita */
#pragma once
#include <sys/socket.h>
#ifdef __cplusplus
extern "C" {
#endif
struct ifaddrs { struct ifaddrs* ifa_next; char* ifa_name; unsigned ifa_flags; struct sockaddr *ifa_addr, *ifa_netmask, *ifa_dstaddr; };
int getifaddrs(struct ifaddrs**); void freeifaddrs(struct ifaddrs*);
#ifdef __cplusplus
}
#endif
