#ifndef PTC_NET_TEST_IO_SHIM_H
#define PTC_NET_TEST_IO_SHIM_H

#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int test_socket(int domain, int type, int protocol);
int test_fcntl(int fd, int command, int flags);
int test_setsockopt(int fd, int level, int name, const void *value, size_t size);
int test_bind(int fd, const struct sockaddr *address, size_t size);
int test_listen(int fd, int backlog);
int test_accept(int fd, struct sockaddr *address, void *size);
ssize_t test_recv(int fd, void *buffer, size_t size, int flags);
ssize_t test_send(int fd, const void *buffer, size_t size, int flags);
int test_close(int fd);
int test_poll(struct pollfd *fds, size_t count, int milliseconds);
uint16_t test_htons(uint16_t host);
const char *test_inet_ntop(int family, const void *address, char *out, size_t size);
FILE *test_fopen(const char *path, const char *mode);
int test_fileno(FILE *file);
int test_fstat(int fd, struct stat *info);
int test_setvbuf(FILE *file, char *buffer, int mode, size_t size);
size_t test_fread(void *out, size_t size, size_t count, FILE *file);
int test_fclose(FILE *file);

/* Apply after host headers so MinGW import declarations keep their real names. */
#ifdef PTC_NET_TEST_WRAP_IO
#define socket test_socket
#define fcntl test_fcntl
#define setsockopt test_setsockopt
#define bind test_bind
#define listen test_listen
#define accept test_accept
#define recv test_recv
#define send test_send
#define close test_close
#define poll test_poll
#define htons test_htons
#define inet_ntop test_inet_ntop
#define fopen test_fopen
#define fileno test_fileno
#define fstat test_fstat
#define setvbuf test_setvbuf
#define fread test_fread
#define fclose test_fclose
#endif

#endif
