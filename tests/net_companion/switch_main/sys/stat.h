#ifndef PTC_NET_TEST_STAT_H
#define PTC_NET_TEST_STAT_H

enum { PTC_TEST_S_IFREG = 0x8000 };
struct stat { unsigned st_mode; long st_size; };
#define S_ISREG(mode) ((mode) == PTC_TEST_S_IFREG)

#endif
