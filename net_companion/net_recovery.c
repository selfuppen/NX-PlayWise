#include "net_recovery.h"

PtcNetRecoveryAction ptc_net_recovery_tick(PtcNetRecovery *r, int64_t now_ns,
    int64_t expected_wait_ns, bool should_stop)
{
    if (should_stop || r->state == PTC_NET_STOPPED) {
        r->state = PTC_NET_STOPPED;
        return PTC_NET_STOP_GRACEFULLY;
    }
    if (r->tick_seen && now_ns >= r->last_tick_ns && expected_wait_ns >= 0) {
        uint64_t elapsed = (uint64_t)now_ns - (uint64_t)r->last_tick_ns;
        if (elapsed >= (uint64_t)expected_wait_ns + PTC_NET_NETWORK_CHECK_NS)
            r->wake_detected = true;
    }
    r->last_tick_ns = now_ns;
    r->tick_seen = true;
    if (!r->sample_seen || r->wake_detected ||
        (now_ns >= r->last_sample_ns &&
            (uint64_t)now_ns - (uint64_t)r->last_sample_ns >= PTC_NET_NETWORK_CHECK_NS) ||
        (r->state == PTC_NET_BACKOFF && now_ns >= r->retry_at_ns)) return PTC_NET_CHECK_NETWORK;
    return PTC_NET_NO_ACTION;
}

PtcNetRecoveryAction ptc_net_recovery_sample(PtcNetRecovery *r, int64_t now_ns,
    bool connected, uint32_t ipv4_be, bool listener_changed)
{
    bool wake = r->wake_detected;
    uint32_t previous = r->ipv4_be;
    if (r->state == PTC_NET_STOPPED) return PTC_NET_STOP_GRACEFULLY;
    r->sample_seen = true;
    r->last_sample_ns = now_ns;
    r->wake_detected = false;
    r->ipv4_be = connected ? ipv4_be : 0;
    if (!r->ipv4_be) {
        r->state = PTC_NET_WAITING_NETWORK;
        return previous ? PTC_NET_CLOSE_ALL_AND_REBIND : PTC_NET_NO_ACTION;
    }
    if (r->state == PTC_NET_BACKOFF && now_ns < r->retry_at_ns && !listener_changed &&
        previous == r->ipv4_be) return PTC_NET_NO_ACTION;
    if (r->state != PTC_NET_LISTENING || listener_changed || wake || previous != r->ipv4_be)
        return PTC_NET_CLOSE_ALL_AND_REBIND;
    return PTC_NET_NO_ACTION;
}

PtcNetRecoveryAction ptc_net_recovery_socket_error(PtcNetRecovery *r, int64_t now_ns)
{
    static const int64_t delays[] = {
        INT64_C(1000000000), INT64_C(2000000000), INT64_C(5000000000), INT64_C(15000000000),
    };
    int64_t delay;
    if (r->state == PTC_NET_STOPPED) return PTC_NET_STOP_GRACEFULLY;
    delay = delays[r->failures];
    if (r->failures < 3u) ++r->failures;
    r->retry_at_ns = now_ns > INT64_MAX - delay ? INT64_MAX : now_ns + delay;
    r->state = PTC_NET_BACKOFF;
    return PTC_NET_CLOSE_ALL;
}

void ptc_net_recovery_bound(PtcNetRecovery *r)
{
    r->state = PTC_NET_LISTENING;
    r->failures = 0;
    r->retry_at_ns = 0;
}

const char *ptc_net_recovery_state_name(PtcNetNetworkState state)
{
    switch (state) {
    case PTC_NET_WAITING_NETWORK: return "waiting_network";
    case PTC_NET_LISTENING: return "listening";
    case PTC_NET_BACKOFF: return "backoff";
    case PTC_NET_STOPPED: return "stopped";
    }
    return "stopped";
}
