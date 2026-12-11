#ifndef PTC_NET_TEST_POLL_H
#define PTC_NET_TEST_POLL_H

enum { POLLIN = 1, POLLOUT = 4, POLLERR = 8, POLLHUP = 16, POLLNVAL = 32 };
struct pollfd { int fd; short events, revents; };

#endif
