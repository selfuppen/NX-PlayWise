#ifndef PTC_IPC_PROTOCOL_H
#define PTC_IPC_PROTOCOL_H

#include <stdint.h>

#include "../version.h"

#define PTC_IPC_SERVICE_NAME PLAYWISE_IPC_SERVICE
#define PTC_IPC_INTERFACE_VERSION 2u
#define PTC_IPC_MAX_REQUEST_SIZE 4096u
#define PTC_IPC_MAX_RESULT_SIZE 8192u
#define PTC_IPC_MAX_WAITERS 16u
#define PTC_IPC_RESULT_CACHE_SIZE 8u

typedef enum {
    PTC_IPC_CMD_GET_VERSION = 0,
    PTC_IPC_CMD_SUBMIT_REQUEST = 1,
    PTC_IPC_CMD_GET_RESULT = 2,
    PTC_IPC_CMD_NOTIFY_STORAGE_CHANGED = 3,
    PTC_IPC_CMD_SUBSCRIBE_REASON_WAKE = 4,
    PTC_IPC_CMD_UPDATE_REASON_READY = 5,
    PTC_IPC_CMD_QUERY_REASON_READY = 6,
    PTC_IPC_CMD_REQUEST_WAKE_REASON_RECHECK = 7,
    PTC_IPC_CMD_UPDATE_NET_HEARTBEAT = 8,
    PTC_IPC_CMD_QUERY_NET_HEARTBEAT = 9,
    PTC_IPC_CMD_UPDATE_INPUT_OWNER = 10,
    PTC_IPC_CMD_QUERY_INPUT_OWNER = 11,
} PtcIpcCommand;

/* Only renew the exact SD snapshot previously published by this process. */
typedef struct {
    uint64_t pid;
    int64_t updated_at;
    uint8_t digest[32];
    char release[128];
} PtcIpcNetHeartbeat;

typedef struct {
    uint64_t expires_ns;
    char boot[17];
    char owner[33];
} PtcIpcInputOwner;

typedef struct {
    char release[128];
    char boot[17];
} PtcIpcReasonSubscription;

typedef struct {
    char release[128];
    char boot[17];
    uint64_t ui_instance;
    uint64_t issued_ms;
    uint64_t expires_ms;
} PtcIpcReasonReadyLease;

typedef enum {
    PTC_IPC_SUBMIT_ACCEPTED = 0,
    PTC_IPC_SUBMIT_DUPLICATE = 1,
    PTC_IPC_SUBMIT_CONFLICT = 2,
    PTC_IPC_SUBMIT_INVALID = 3,
    PTC_IPC_SUBMIT_STORAGE_FAILED = 4,
    PTC_IPC_SUBMIT_TOO_MANY_WAITERS = 5,
    PTC_IPC_SUBMIT_QUIESCING = 6,
} PtcIpcSubmitStatus;

typedef enum {
    PTC_IPC_RESULT_READY = 0,
    PTC_IPC_RESULT_PENDING = 1,
    PTC_IPC_RESULT_NOT_FOUND = 2,
    PTC_IPC_RESULT_NOT_PERSISTED = 3,
    PTC_IPC_RESULT_BUFFER_TOO_SMALL = 4,
} PtcIpcResultStatus;

#endif
