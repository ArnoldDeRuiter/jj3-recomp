/* The Switch lists no network interfaces to a game: gethostbyname of the host's own name finds none. */
#pragma once
#include <sys/socket.h>
#include <net/if.h>

struct ifaddrs {
    struct ifaddrs *ifa_next;
    char *ifa_name;
    unsigned int ifa_flags;
    struct sockaddr *ifa_addr;
};
static inline int getifaddrs(struct ifaddrs **list) { *list = 0; return -1; }
static inline void freeifaddrs(struct ifaddrs *list) { (void)list; }
