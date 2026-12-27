#include <switch.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../connection_pool.h"
#include "../../common/crypto/sha256.h"
#include "../net_recovery.h"
#include "../../companion/switch_ipc_client.h"
#include "../../platform/switch/fs_storage.h"
#include "../../platform/switch/time_client.h"
#include "../../platform/switch/time_provider.h"
#include "release_manifest.h"

#define NET_ROOT PLAYWISE_RELEASE_SD_ROOT
#define NET_BOOT_FLAG "sdmc:/atmosphere/contents/" PLAYWISE_NET_TITLE_ID "/flags/boot2.flag"
#define NET_RUNTIME_PATH NET_ROOT "/handover/net-runtime.json"
/* Single-threaded router with shared response scratch; 160 KiB leaves >2.5x headroom
   for concurrent large JSON snapshots (activity/calendar/issued) without hitting pool limits. */
#define NET_INNER_HEAP_SIZE 0x28000
#define NET_ACTIVE_POLL_MS 1000
#define NET_HEARTBEAT_NS INT64_C(9000000000)
#define NS_PER_MS INT64_C(1000000)
#define NS_PER_SEC INT64_C(1000000000)

__attribute__((used)) const char PLAYWISE_EMBEDDED_MANIFEST[] = PLAYWISE_RELEASE_MANIFEST_JSON;

u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;

static bool sm_ready, fs_ready, sd_ready, time_ready, nifm_ready, sockets_ready;
static PtcFsStorage fs;
static PtcSwitchTimeProvider clock_provider;
static PtcSwitchIpcClient ipc;
static PtcNetApi api;
static PtcNetConnectionPool pool;
static PtcNetRecovery recovery;
static uint8_t read_buffer[PTC_NET_IO_SIZE];
static int listener = -1;
static int peers[PTC_NET_MAX_CONNECTIONS];
static u64 pid;
static PtcClockSnapshot clock_sample;
static int64_t last_wall_ns;
static bool clock_rebased;

void __libnx_initheap(void)
{
    static u8 inner_heap[NET_INNER_HEAP_SIZE] __attribute__((aligned(0x1000)));
    extern void *fake_heap_start;
    extern void *fake_heap_end;
    fake_heap_start = inner_heap;
    fake_heap_end = inner_heap + sizeof(inner_heap);
}

void __appInit(void)
{
    sm_ready = R_SUCCEEDED(smInitialize());
    if (!sm_ready) return;
    fs_ready = R_SUCCEEDED(fsInitialize());
    if (!fs_ready) return;
    sd_ready = R_SUCCEEDED(fsdevMountSdmc());
    if (sd_ready) time_ready = R_SUCCEEDED(ptc_switch_time_init());
}

void __appExit(void)
{
    if (sockets_ready) socketExit();
    if (nifm_ready) nifmExit();
    if (time_ready) ptc_switch_time_exit();
    if (sd_ready) fsdevUnmountAll();
    if (fs_ready) fsExit();
    if (sm_ready) smExit();
}

static int64_t monotonic_ns(void)
{
    return (int64_t)armTicksToNs(armGetSystemTick());
}

static int64_t now_unix(void *ctx)
{
    PtcTimeProvider *provider = ptc_switch_time_provider_as_provider(&clock_provider);
    PtcClockSnapshot current = provider->vtable->now(provider);
    int64_t now = monotonic_ns();
    (void)ctx;
    if (clock_sample.unix_seconds > 0) {
        int64_t elapsed = (now - last_wall_ns) / NS_PER_SEC;
        int64_t wall = current.unix_seconds - clock_sample.unix_seconds;
        if (wall < 0 || wall - elapsed < -5 || wall - elapsed > 5) {
            ptc_remote_auth_revoke_all(&api.auth);
            clock_rebased = true;
        }
    }
    clock_sample = current;
    last_wall_ns = now;
    return current.unix_seconds;
}

static uint16_t current_day_index(void *ctx)
{
    (void)ctx;
    return clock_sample.day_index;
}

static bool fill_random(void *ctx, uint8_t *out, size_t size)
{
    (void)ctx;
    randomGet(out, size);
    return true;
}

static bool get_result(void *ctx, const char *id, PtcIpcResultStatus *result, char *out, size_t size)
{
    return ptc_switch_ipc_net_get_result(ctx, id, result, out, size);
}

static bool submit_and_wait(void *ctx, const char *id, const char *json, PtcIpcSubmitStatus *submit,
    PtcIpcResultStatus *result, char *out, size_t size)
{
    if (!ptc_switch_ipc_net_submit(ctx, json, submit)) return false;
    *result = PTC_IPC_RESULT_PENDING;
    if (*submit == PTC_IPC_SUBMIT_ACCEPTED) (void)get_result(ctx, id, result, out, size);
    return true;
}

static const PtcNetBackendOps BACKEND = {
    submit_and_wait, get_result, now_unix, current_day_index, fill_random,
};

static void *open_page(void *ctx, uint64_t *length)
{
    struct stat info;
    FILE *file = fopen(NET_ROOT "/" PTC_NET_PAGE_PATH, "rb");
    (void)ctx;
    if (!file) return NULL;
    if (fstat(fileno(file), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        setvbuf(file, NULL, _IONBF, 0) != 0) {
        fclose(file);
        return NULL;
    }
    *length = (uint64_t)info.st_size;
    return file;
}

static size_t read_page(void *ctx, void *stream, void *out, size_t size)
{
    (void)ctx;
    return fread(out, 1, size, stream);
}

static void close_page(void *ctx, void *stream)
{
    (void)ctx;
    fclose(stream);
}

static const PtcNetPageOps PAGES = {open_page, read_page, close_page};

static void close_peer(unsigned slot)
{
    ptc_net_pool_close(&pool, slot);
    if (peers[slot] >= 0) close(peers[slot]);
    peers[slot] = -1;
}

static void close_all(void)
{
    unsigned i;
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) close_peer(i);
    if (listener >= 0) close(listener);
    listener = -1;
}

static bool temporary_socket_error(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

static bool start_listener(uint32_t ipv4_be)
{
    /* Keep BSD transfer memory at 64 KiB (4 * 16 KiB) while increasing concurrency efficiency. */
    static const SocketInitConfig minimal_cfg = {
        .tcp_tx_buf_size = 0x2000,
        .tcp_rx_buf_size = 0x2000,
        .sb_efficiency = 4,
        .num_bsd_sessions = 2,
        .bsd_service_type = BsdServiceType_User,
    };
    struct sockaddr_in address = {0};
    int reuse = 1;
    if (!sockets_ready) sockets_ready = R_SUCCEEDED(socketInitialize(&minimal_cfg));
    if (!sockets_ready) return false;
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener < 0) return false;
    address.sin_family = AF_INET;
    address.sin_port = htons(api.config.lan_port);
    address.sin_addr.s_addr = ipv4_be;
    return fcntl(listener, F_SETFL, O_NONBLOCK) == 0 &&
        setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == 0 &&
        bind(listener, (const struct sockaddr *)&address, sizeof(address)) == 0 &&
        listen(listener, PTC_NET_MAX_CONNECTIONS) == 0;
}

static void socket_failed(int64_t now)
{
    if (ptc_net_recovery_socket_error(&recovery, now) == PTC_NET_CLOSE_ALL) close_all();
    if (sockets_ready) {
        socketExit();
        sockets_ready = false;
    }
}

static void accept_peer(int64_t now)
{
    for (;;) {
        int slot = ptc_net_pool_accept(&pool, now);
        int fd;
        if (slot < 0) return;
        fd = accept(listener, NULL, NULL);
        if (fd < 0) {
            ptc_net_pool_close(&pool, (unsigned)slot);
            if (!temporary_socket_error()) socket_failed(now);
            return;
        }
        peers[slot] = fd;
        if (fcntl(fd, F_SETFL, O_NONBLOCK) != 0) {
            socket_failed(now);
            return;
        }
    }
}

static void service_peer(unsigned slot, short events, int64_t now)
{
    int fd = peers[slot];
    PtcNetConnectionPhase phase = pool.slots[slot].phase;
    if (events & (POLLERR | POLLNVAL)) {
        close_peer(slot);
        return;
    }
    if (phase == PTC_NET_CONNECTION_READ && (events & (POLLIN | POLLHUP))) {
        ssize_t size = recv(fd, read_buffer, sizeof(read_buffer), 0);
        if (size > 0) ptc_net_pool_input(&pool, slot, read_buffer, (size_t)size, now);
        else if (size == 0 || (events & POLLHUP)) ptc_net_pool_eof(&pool, slot);
        else if (!temporary_socket_error()) close_peer(slot);
    } else if (phase == PTC_NET_CONNECTION_WRITE && (events & (POLLOUT | POLLHUP))) {
        const void *data = NULL;
        size_t size = ptc_net_pool_output(&pool, slot, &data);
        if (size) {
            ssize_t sent = send(fd, data, size, 0);
            if (sent > 0) ptc_net_pool_sent(&pool, slot, (size_t)sent);
            else if (sent == 0 || (events & POLLHUP) || !temporary_socket_error()) close_peer(slot);
        }
    }
    if (pool.slots[slot].phase == PTC_NET_CONNECTION_FREE) close_peer(slot);
}

static void publish_status(bool running, const char *state, bool force)
{
    static int64_t last_ns, last_wall, verified_ns;
    static char published[512];
    static PtcIpcNetHeartbeat beat;
    char ip[INET_ADDRSTRLEN] = "", text[512];
    struct in_addr address = {recovery.ipv4_be};
    int64_t now = monotonic_ns();
    if (running && listener >= 0) (void)inet_ntop(AF_INET, &address, ip, sizeof(ip));
    /* Recover a removed or replaced handover file even during long IPC sessions. */
    if (!force && published[0] && now - verified_ns >= 60 * NS_PER_SEC) {
        force = !api.storage->vtable->read_text(api.storage, NET_RUNTIME_PATH, text, sizeof(text)) ||
            strcmp(text, published) != 0;
        verified_ns = now;
    }
    /* Compare all published fields except the timestamp. Keep headroom for
       one failed refresh before the NRO's 15-second freshness limit. */
    if (!force && published[0] && now >= last_ns && clock_sample.unix_seconds >= last_wall &&
        ptc_net_format_runtime_status(&api.config, PLAYWISE_BUILD_RELEASE_ID, pid, running,
            ip, state, last_wall, text, sizeof(text)) && !strcmp(text, published)) {
        beat.updated_at = clock_sample.unix_seconds;
        if (ptc_switch_ipc_net_heartbeat(&ipc, &beat) ||
            (now - last_ns < NET_HEARTBEAT_NS && clock_sample.unix_seconds - last_wall < 9)) return;
    }
    if (ptc_net_format_runtime_status(&api.config, PLAYWISE_BUILD_RELEASE_ID, pid, running,
            ip, state, clock_sample.unix_seconds, text, sizeof(text)) &&
        api.storage->vtable->write_text_atomic(api.storage, NET_RUNTIME_PATH, text)) {
        strcpy(published, text);
        verified_ns = last_ns = now;
        last_wall = clock_sample.unix_seconds;
        PtcSha256Ctx hash;
        ptc_sha256_init(&hash);
        ptc_sha256_update(&hash, (const uint8_t *)text, strlen(text));
        ptc_sha256_final(&hash, beat.digest);
        beat.pid = pid;
        snprintf(beat.release, sizeof(beat.release), "%s", PLAYWISE_BUILD_RELEASE_ID);
    } else {
        published[0] = '\0';
    }
}

static int next_wait_ms(int64_t now)
{
    int64_t left = PTC_NET_NETWORK_CHECK_NS - (now - recovery.last_sample_ns);
    if (recovery.state == PTC_NET_BACKOFF && recovery.retry_at_ns - now < left)
        left = recovery.retry_at_ns - now;
    for (unsigned i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
        const PtcNetConnection *conn = &pool.slots[i];
        if (conn->phase == PTC_NET_CONNECTION_FREE) continue;
        if (left > NET_ACTIVE_POLL_MS * NS_PER_MS) left = NET_ACTIVE_POLL_MS * NS_PER_MS;
        if (conn->deadline_ns - now < left) left = conn->deadline_ns - now;
        if (conn->phase == PTC_NET_CONNECTION_WAIT && conn->next_query_ns - now < left)
            left = conn->next_query_ns - now;
    }
    return left <= 0 ? 1 : (int)((left + NS_PER_MS - 1) / NS_PER_MS);
}

static bool update_network(int64_t now)
{
    NifmInternetConnectionStatus status;
    uint32_t ipv4 = 0;
    unsigned changed = ptc_net_api_sync_config(&api);
    bool should_stop = !api.storage->vtable->exists(api.storage, NET_BOOT_FLAG) ||
        (!(changed & PTC_NET_CONFIG_UNAVAILABLE) && !api.config.lan_enabled);
    PtcNetRecoveryAction action;
    bool connected;
    (void)now_unix(NULL);
    if (should_stop) {
        (void)ptc_net_recovery_tick(&recovery, now, 0, true);
        return false;
    }
    if (changed & PTC_NET_CONFIG_REVOKED) {
        unsigned i;
        for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) close_peer(i);
    }
    if (!nifm_ready) nifm_ready = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    connected = nifm_ready && !(changed & PTC_NET_CONFIG_UNAVAILABLE) &&
        R_SUCCEEDED(nifmGetInternetConnectionStatus(NULL, NULL, &status)) &&
        status == NifmInternetConnectionStatus_Connected && R_SUCCEEDED(nifmGetCurrentIpAddress(&ipv4));
    bool woke = recovery.wake_detected;
    action = ptc_net_recovery_sample(&recovery, now, connected, ipv4,
        (changed & PTC_NET_CONFIG_REBIND) != 0);
    if (action == PTC_NET_CLOSE_ALL_AND_REBIND || action == PTC_NET_CLOSE_ALL) close_all();
    if (action == PTC_NET_CLOSE_ALL_AND_REBIND && recovery.ipv4_be) {
        if (start_listener(recovery.ipv4_be)) ptc_net_recovery_bound(&recovery);
        else socket_failed(now);
    }
    publish_status(true, (changed & PTC_NET_CONFIG_UNAVAILABLE) ? "configuration_unavailable" :
        ptc_net_recovery_state_name(recovery.state), woke || clock_rebased || (changed & PTC_NET_CONFIG_REVOKED));
    api.backend_ready = ptc_switch_ipc_client_probe(&ipc);
    if (!api.backend_ready) api.quiescing = false;
    return true;
}

int main(void)
{
    unsigned i;
    int wait_ms = 0;
    if (!sd_ready) return 1;
    (void)svcGetProcessId(&pid, CUR_PROCESS_HANDLE);
    ptc_fs_storage_init(&fs);
    ptc_switch_time_provider_init(&clock_provider);
    ptc_net_api_init(&api, ptc_fs_storage_as_storage(&fs), NET_ROOT, &BACKEND, &ipc);
    if (!time_ready) {
        (void)ptc_net_load_config(api.storage, NET_ROOT, &api.config);
        publish_status(false, "stopped", true);
        return 1;
    }
    ptc_switch_ipc_client_init(&ipc);
    ptc_net_pool_init(&pool, &api, &PAGES, NULL);
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) peers[i] = -1;
    for (;;) {
        struct pollfd fds[PTC_NET_MAX_CONNECTIONS + 1u] = {0};
        int64_t now = monotonic_ns();
        bool free_slot = false;
        int result;
        PtcNetRecoveryAction action = ptc_net_recovery_tick(&recovery, now, wait_ms * NS_PER_MS, false);
        if (action == PTC_NET_CHECK_NETWORK && !update_network(now)) break;
        if (clock_rebased) {
            for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) close_peer(i);
            clock_rebased = false;
        }
        if (listener < 0) {
            wait_ms = next_wait_ms(monotonic_ns());
            svcSleepThread(wait_ms * NS_PER_MS);
            continue;
        }
        for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
            PtcNetConnectionPhase phase;
            if (peers[i] >= 0) ptc_net_pool_tick(&pool, i, now);
            phase = pool.slots[i].phase;
            if (phase == PTC_NET_CONNECTION_FREE) {
                close_peer(i);
                free_slot = true;
            }
            fds[i + 1].fd = phase == PTC_NET_CONNECTION_WAIT ? -1 : peers[i];
            fds[i + 1].events = phase == PTC_NET_CONNECTION_WRITE ? POLLOUT : POLLIN;
        }
        fds[0].fd = listener;
        fds[0].events = free_slot ? POLLIN : 0;
        wait_ms = next_wait_ms(monotonic_ns());
        result = poll(fds, PTC_NET_MAX_CONNECTIONS + 1u, wait_ms);
        if (result < 0 && errno == EINTR) continue;
        now = monotonic_ns();
        /* Run recovery before processing socket events from a pre-sleep poll. */
        if (now >= recovery.last_tick_ns &&
            now - recovery.last_tick_ns >= wait_ms * NS_PER_MS + PTC_NET_NETWORK_CHECK_NS) continue;
        if (result < 0 || (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))) {
            socket_failed(now);
            publish_status(true, ptc_net_recovery_state_name(recovery.state), true);
            continue;
        }
        for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
            if (fds[i + 1].fd >= 0 && fds[i + 1].revents) {
                ptc_net_pool_tick(&pool, i, now);
                if (pool.slots[i].phase == PTC_NET_CONNECTION_FREE) close_peer(i);
                else service_peer(i, fds[i + 1].revents, now);
            }
            if (clock_rebased) break;
        }
        if (!clock_rebased && (fds[0].revents & POLLIN)) accept_peer(now);
    }
    close_all();
    ptc_remote_auth_revoke_all(&api.auth);
    publish_status(false, "stopped", true);
    ptc_switch_ipc_client_exit(&ipc);
    return 0;
}
