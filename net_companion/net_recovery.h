#ifndef PTC_NET_RECOVERY_H
#define PTC_NET_RECOVERY_H

#include <stdbool.h>
#include <stdint.h>

#define PTC_NET_NETWORK_CHECK_NS INT64_C(3000000000)

typedef enum {
    PTC_NET_WAITING_NETWORK,
    PTC_NET_LISTENING,
    PTC_NET_BACKOFF,
    PTC_NET_STOPPED,
} PtcNetNetworkState;

typedef enum {
    PTC_NET_NO_ACTION,
    PTC_NET_CHECK_NETWORK,
    PTC_NET_CLOSE_ALL_AND_REBIND,
    PTC_NET_CLOSE_ALL,
    PTC_NET_STOP_GRACEFULLY,
} PtcNetRecoveryAction;

typedef struct {
    int64_t last_tick_ns;
    int64_t last_sample_ns;
    int64_t retry_at_ns;
    uint32_t ipv4_be;
    unsigned failures;
    PtcNetNetworkState state;
    bool tick_seen;
    bool sample_seen;
    bool wake_detected;
} PtcNetRecovery;

PtcNetRecoveryAction ptc_net_recovery_tick(PtcNetRecovery *r, int64_t now_ns,
    int64_t expected_wait_ns, bool should_stop);
PtcNetRecoveryAction ptc_net_recovery_sample(PtcNetRecovery *r, int64_t now_ns,
    bool connected, uint32_t ipv4_be, bool listener_changed);
PtcNetRecoveryAction ptc_net_recovery_socket_error(PtcNetRecovery *r, int64_t now_ns);
void ptc_net_recovery_bound(PtcNetRecovery *r);
const char *ptc_net_recovery_state_name(PtcNetNetworkState state);

#endif
