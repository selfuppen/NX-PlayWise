#ifndef PTC_NET_TEST_SWITCH_H
#define PTC_NET_TEST_SWITCH_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef u32 Result;
typedef struct { u32 handle; } Service;
typedef enum { NifmInternetConnectionStatus_Disconnected, NifmInternetConnectionStatus_Connected }
    NifmInternetConnectionStatus;
enum { AppletType_None, NifmServiceType_User, BsdServiceType_User, CUR_PROCESS_HANDLE };
#define R_SUCCEEDED(rc) ((rc) == 0)

typedef struct {
    u32 tcp_tx_buf_size, tcp_rx_buf_size;
    u32 tcp_tx_buf_max_size, tcp_rx_buf_max_size;
    u32 udp_tx_buf_size, udp_rx_buf_size;
    u32 sb_efficiency, num_bsd_sessions, bsd_service_type;
} SocketInitConfig;

Result smInitialize(void);
void smExit(void);
Result fsInitialize(void);
void fsExit(void);
Result fsdevMountSdmc(void);
void fsdevUnmountAll(void);
Result nifmInitialize(u32 type);
void nifmExit(void);
Result nifmGetInternetConnectionStatus(void *type, void *strength, NifmInternetConnectionStatus *status);
Result nifmGetCurrentIpAddress(u32 *address);
Result socketInitialize(const SocketInitConfig *config);
void socketExit(void);
Result svcGetProcessId(u64 *pid, u32 process);
void svcSleepThread(int64_t ns);
u64 armGetSystemTick(void);
u64 armTicksToNs(u64 ticks);
void randomGet(void *out, size_t size);

#endif
