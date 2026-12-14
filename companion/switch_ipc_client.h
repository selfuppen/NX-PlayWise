#ifndef PTC_COMPANION_SWITCH_IPC_CLIENT_H
#define PTC_COMPANION_SWITCH_IPC_CLIENT_H

#ifdef __SWITCH__
#include <switch.h>

#include "transport_client.h"
#include "../platform/reason_detail.h"
#include "../common/protocol/ipc_protocol.h"

typedef struct {
    Service service;
    bool initialized;
    bool sm_initialized;
} PtcSwitchIpcClient;

void ptc_switch_ipc_client_init(PtcSwitchIpcClient *client);
void ptc_switch_ipc_client_exit(PtcSwitchIpcClient *client);
bool ptc_switch_ipc_client_probe(PtcSwitchIpcClient *client);
#ifdef PTC_IPC_CLIENT_NET
bool ptc_switch_ipc_net_heartbeat(PtcSwitchIpcClient *client, const PtcIpcNetHeartbeat *heartbeat);

bool ptc_switch_ipc_net_submit(PtcSwitchIpcClient *client, const char *json, PtcIpcSubmitStatus *status);
bool ptc_switch_ipc_net_get_result(PtcSwitchIpcClient *client, const char *id,
    PtcIpcResultStatus *status, char *out, size_t size);
#endif
#ifdef PTC_IPC_CLIENT_NRO
bool ptc_switch_ipc_query_net_heartbeat(PtcSwitchIpcClient *client, PtcIpcNetHeartbeat *out);
bool ptc_switch_ipc_input_blocked(void *ctx, const char *boot, uint64_t now_ns);
#endif
#ifdef PTC_IPC_CLIENT_OVERLAY
bool ptc_switch_ipc_input_renew(void *ctx, const char *boot, const char *owner, uint64_t expires_ns);
bool ptc_switch_ipc_subscribe_reason(PtcSwitchIpcClient *client, const char *release, const char *boot, Event *event);
bool ptc_switch_ipc_update_reason_ready(PtcSwitchIpcClient *client, const PtcReasonDetail *ready);
void ptc_switch_ipc_clear_reason_ready(PtcSwitchIpcClient *client);
bool ptc_switch_ipc_request_wake_reason_recheck(PtcSwitchIpcClient *client, const char *release, const char *boot);
#endif
bool ptc_switch_ipc_query_reason_ready(PtcSwitchIpcClient *client, const char *release, const char *boot,
    PtcReasonDetail *out);
const PtcCompanionIpcBackend *ptc_switch_ipc_backend(void);
#endif

#endif
