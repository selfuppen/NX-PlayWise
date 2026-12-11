#ifndef PTC_NET_TEST_SOCKET_H
#define PTC_NET_TEST_SOCKET_H

#include <stdint.h>

enum { AF_INET = 2, SOCK_STREAM = 1, IPPROTO_TCP = 6, SOL_SOCKET = 0xffff, SO_REUSEADDR = 4 };
struct sockaddr { uint16_t sa_family; };
struct in_addr { uint32_t s_addr; };
struct sockaddr_in {
    uint16_t sin_family;
    uint16_t sin_port;
    struct in_addr sin_addr;
};

#endif
