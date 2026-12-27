#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "common/time/ptc_time.h"
#include "net_companion/connection_pool.h"
#include "net_companion/net_recovery.h"
#include "platform/host/fake_time.h"
#include "platform/host/operation_mode_file.h"
#include "platform/host/pctl_stub.h"
#include "platform/switch/fs_storage.h"
#include "sysmodule/sysmodule_core.h"

#define POLL_MS 20
#define NS_PER_MS INT64_C(1000000)
#define RESULTS_PREFIX "/api/v1/results/"
#define SYNC_PAGES ".test-sync-pages"

typedef struct {
    PtcFsStorage fs;
    PtcStorage *storage;
    PtcPctlStub pctl;
    PtcFileOperationMode mode_file;
    PtcOperationModeProvider mode;
    PtcFakeTime clock;
    PtcSysmodule core;
    PtcNetApi api;
    PtcNetConnectionPool pool;
    PtcNetRecovery recovery;
    /* Callbacks run synchronously. Only an explicit HTTP lookup releases a
       deferred request, even while the pool is polling for its POST reply. */
    const PtcNetHttpRequest *routing;
    char deferred_id[80];
    uint64_t random_counter;
    int64_t initial_time;
    int64_t tick_jump_ms;
    int listener;
    int peers[PTC_NET_MAX_CONNECTIONS];
} HostServer;

static volatile sig_atomic_t stop_requested;

static void stop_server(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static bool exists(HostServer *server, const char *path)
{
    return server->storage->vtable->exists(server->storage, path);
}

static bool parse_integer(const char *text, int64_t *value)
{
    char *end;
    intmax_t number;
    errno = 0;
    number = strtoimax(text, &end, 10);
    if (end == text || errno == ERANGE || number < INT64_MIN || number > INT64_MAX) return false;
    while (isspace((unsigned char)*end)) ++end;
    if (*end) return false;
    *value = (int64_t)number;
    return true;
}

static int64_t control_number(HostServer *server, const char *path)
{
    char text[64];
    int64_t value;
    return server->storage->vtable->read_text(server->storage, path, text, sizeof(text)) &&
        parse_integer(text, &value) ? value : 0;
}

static bool set_wall_clock(HostServer *server, int64_t offset)
{
    const int64_t first = PTC_DAY_INDEX_EPOCH_UNIX + PTC_SECONDS_PER_DAY;
    const int64_t last = PTC_DAY_INDEX_EPOCH_UNIX + INT64_C(65536) * PTC_SECONDS_PER_DAY - 1;
    int64_t now, minute;
    if (offset < first - server->initial_time || offset > last - server->initial_time) return false;
    now = server->initial_time + offset;
    minute = now % PTC_SECONDS_PER_DAY;
    server->clock.snapshot = (PtcClockSnapshot){now, ptc_day_index_from_unix(now),
        (uint16_t)(minute / 60), (uint8_t)(minute % 60)};
    return true;
}

static int64_t now_unix(void *ctx)
{
    HostServer *server = ctx;
    return server->clock.snapshot.unix_seconds;
}

static uint16_t current_day(void *ctx)
{
    HostServer *server = ctx;
    return server->clock.snapshot.day_index;
}

static bool fill_random(void *ctx, uint8_t *out, size_t size)
{
    HostServer *server = ctx;
    size_t i;
    /* Distinct deterministic blocks for challenge IDs, values and sessions. */
    for (i = 0; i < size; ++i) {
        if (i % 8u == 0) ++server->random_counter;
        out[i] = (uint8_t)(server->random_counter >> (8u * (i % 8u)));
    }
    return true;
}

static bool queue_path(char path[128], const char *directory, const char *id)
{
    int length = snprintf(path, 128, "%s/%s.json", directory, id);
    return length > 0 && length < 128;
}

static bool read_result(HostServer *server, const char *id, PtcIpcResultStatus *status,
    char *out, size_t size)
{
    char path[128];
    if (!ptc_request_id_is_valid(id) || !queue_path(path, "results", id)) return false;
    if (exists(server, path)) {
        *status = PTC_IPC_RESULT_READY;
        return server->storage->vtable->read_text(server->storage, path, out, size);
    }
    if (!queue_path(path, "inbox/pending", id)) return false;
    if (exists(server, path)) {
        *status = PTC_IPC_RESULT_PENDING;
        return true;
    }
    if (!queue_path(path, "inbox/processing", id)) return false;
    if (exists(server, path)) {
        *status = PTC_IPC_RESULT_PENDING;
        return true;
    }
    if (!queue_path(path, "inbox/done", id)) return false;
    *status = exists(server, path) ? PTC_IPC_RESULT_NOT_PERSISTED : PTC_IPC_RESULT_NOT_FOUND;
    return true;
}

static bool get_result(void *ctx, const char *id, PtcIpcResultStatus *status, char *out, size_t size)
{
    HostServer *server = ctx;
    const PtcNetHttpRequest *request = server->routing;
    if (*server->deferred_id && !strcmp(server->deferred_id, id) && request &&
        !strcmp(request->method, "GET") &&
        !strncmp(request->path, RESULTS_PREFIX, sizeof(RESULTS_PREFIX) - 1u) &&
        !exists(server, ".test-quiescing")) {
        server->deferred_id[0] = '\0';
        (void)ptc_sysmodule_scheduler_tick(&server->core, true);
    }
    return read_result(server, id, status, out, size);
}

static bool submit_and_wait(void *ctx, const char *id, const char *json, PtcIpcSubmitStatus *submit,
    PtcIpcResultStatus *result, char *out, size_t size)
{
    HostServer *server = ctx;
    PtcStorage *storage = server->storage;
    char pending[128], processing[128], receipt[128], existing[PTC_IPC_MAX_REQUEST_SIZE + 1u];
    *result = PTC_IPC_RESULT_PENDING;
    if (exists(server, ".test-quiescing")) {
        *submit = PTC_IPC_SUBMIT_QUIESCING;
        return true;
    }
    if (!ptc_request_id_is_valid(id) || !queue_path(pending, "inbox/pending", id) ||
        !queue_path(processing, "inbox/processing", id) || !queue_path(receipt, "results", id)) {
        *submit = PTC_IPC_SUBMIT_INVALID;
        return true;
    }
    if (storage->vtable->read_text(storage, pending, existing, sizeof(existing)) ||
        storage->vtable->read_text(storage, processing, existing, sizeof(existing))) {
        *submit = strcmp(existing, json) == 0 ? PTC_IPC_SUBMIT_DUPLICATE : PTC_IPC_SUBMIT_CONFLICT;
    } else if (exists(server, receipt)) {
        *submit = PTC_IPC_SUBMIT_DUPLICATE;
    } else if (!storage->vtable->write_text_atomic(storage, pending, json)) {
        *submit = PTC_IPC_SUBMIT_STORAGE_FAILED;
    } else {
        *submit = PTC_IPC_SUBMIT_ACCEPTED;
        if (!*server->deferred_id && unlink(".test-defer-once") == 0)
            (void)snprintf(server->deferred_id, sizeof(server->deferred_id), "%s", id);
        if (!*server->deferred_id) (void)ptc_sysmodule_scheduler_tick(&server->core, true);
        return read_result(server, id, result, out, size);
    }
    return true;
}

static const PtcNetBackendOps BACKEND = {
    submit_and_wait, get_result, now_unix, current_day, fill_random,
};

static void *open_page(void *ctx, uint64_t *length)
{
    struct stat info;
    FILE *file = fopen(PTC_NET_PAGE_PATH, "rb");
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

static void close_peer(HostServer *server, unsigned slot)
{
    ptc_net_pool_close(&server->pool, slot);
    if (server->peers[slot] >= 0) close(server->peers[slot]);
    server->peers[slot] = -1;
}

static bool temporary_error(void)
{
    return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK;
}

static bool start_listener(HostServer *server, int64_t now, unsigned *port)
{
    struct sockaddr_in address = {0};
    socklen_t length = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(0);
    if (ptc_net_recovery_sample(&server->recovery, now, true, address.sin_addr.s_addr, false) !=
        PTC_NET_CLOSE_ALL_AND_REBIND) return false;
    server->listener = socket(AF_INET, SOCK_STREAM, 0);
    if (server->listener < 0 || fcntl(server->listener, F_SETFL, O_NONBLOCK) < 0 ||
        bind(server->listener, (const struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(server->listener, PTC_NET_MAX_CONNECTIONS) < 0 ||
        getsockname(server->listener, (struct sockaddr *)&address, &length) < 0) return false;
    ptc_net_recovery_bound(&server->recovery);
    *port = ntohs(address.sin_port);
    return true;
}

static bool accept_peer(HostServer *server, int64_t now)
{
    int slot = ptc_net_pool_accept(&server->pool, now);
    int fd;
    if (slot < 0) return true;
    fd = accept(server->listener, NULL, NULL);
    if (fd < 0) {
        ptc_net_pool_close(&server->pool, (unsigned)slot);
        return temporary_error();
    }
    server->peers[slot] = fd;
    return fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

static void service_peer(HostServer *server, unsigned slot, short events, int64_t now)
{
    PtcNetConnection *conn = &server->pool.slots[slot];
    int fd = server->peers[slot];
    if (events & (POLLERR | POLLNVAL)) {
        close_peer(server, slot);
        return;
    }
    if (conn->phase == PTC_NET_CONNECTION_READ && (events & (POLLIN | POLLHUP))) {
        uint8_t buffer[PTC_NET_IO_SIZE];
        ssize_t received = recv(fd, buffer, sizeof(buffer), 0);
        if (received > 0) {
            server->routing = &conn->parser.request;
            ptc_net_pool_input(&server->pool, slot, buffer, (size_t)received, now);
            server->routing = NULL;
        } else if (received == 0) ptc_net_pool_eof(&server->pool, slot);
        else if (!temporary_error()) close_peer(server, slot);
    } else if (conn->phase == PTC_NET_CONNECTION_WRITE && (events & (POLLOUT | POLLHUP))) {
        const void *data;
        size_t size = ptc_net_pool_output(&server->pool, slot, &data);
        if (size) {
            ssize_t sent = send(fd, data, size, 0);
            if (sent > 0) ptc_net_pool_sent(&server->pool, slot, (size_t)sent);
            else if (sent == 0 || !temporary_error()) close_peer(server, slot);
        }
    }
}

static int64_t monotonic_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    return (int64_t)now.tv_sec * INT64_C(1000000000) + now.tv_nsec;
}

static bool page_group_ready(const HostServer *server)
{
    unsigned i;
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
        if (!server->pool.slots[i].stream) return false;
    }
    return true;
}

static bool run_server(HostServer *server)
{
    for (;;) {
        struct pollfd fds[PTC_NET_MAX_CONNECTIONS + 1u] = {0};
        unsigned i;
        int result;
        int64_t now, jump;
        bool sync_pages = exists(server, SYNC_PAGES);
        /* Release the first page writes together, once all four streams are open.
           This keeps loopback buffering and client scheduling out of the test. */
        if (sync_pages && page_group_ready(server)) {
            if (unlink(SYNC_PAGES) != 0) return false;
            sync_pages = false;
        }
        fds[0].fd = server->listener;
        for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
            const PtcNetConnection *conn = &server->pool.slots[i];
            PtcNetConnectionPhase phase = conn->phase;
            if (phase == PTC_NET_CONNECTION_FREE) fds[0].events = POLLIN;
            fds[i + 1u].fd = phase == PTC_NET_CONNECTION_WAIT || (sync_pages && conn->stream)
                ? -1 : server->peers[i];
            fds[i + 1u].events = phase == PTC_NET_CONNECTION_WRITE ? POLLOUT : POLLIN;
        }
        result = poll(fds, PTC_NET_MAX_CONNECTIONS + 1u, POLL_MS);
        if (result < 0 && errno != EINTR) return false;
        now = monotonic_ns();
        if (now < 0) return false;
        if (stop_requested || exists(server, ".test-stop")) {
            return ptc_net_recovery_tick(&server->recovery, now, POLL_MS * NS_PER_MS, true) ==
                PTC_NET_STOP_GRACEFULLY;
        }
        if (!set_wall_clock(server, control_number(server, ".test-clock-offset"))) return false;
        jump = control_number(server, ".test-tick-jump-ms");
        if (jump > server->tick_jump_ms && jump <= (INT64_MAX / 2 - now) / NS_PER_MS)
            server->tick_jump_ms = jump;
        now += server->tick_jump_ms * NS_PER_MS;
        /* Python replaces config files atomically. Read before handling any
           polled request, so the very next request sees a rotated identity. */
        if (ptc_net_api_sync_config(&server->api) & PTC_NET_CONFIG_REVOKED) {
            for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) close_peer(server, i);
        }
        for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) {
            if (server->peers[i] < 0) continue;
            ptc_net_pool_tick(&server->pool, i, now);
            if (fds[i + 1u].revents) service_peer(server, i, fds[i + 1u].revents, now);
            if (server->pool.slots[i].phase == PTC_NET_CONNECTION_FREE) close_peer(server, i);
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) return false;
        if ((fds[0].revents & POLLIN) && !accept_peer(server, now)) return false;
    }
}

int main(int argc, char **argv)
{
    static HostServer server;
    struct sigaction stop = {.sa_handler = stop_server};
    struct sigaction ignore = {.sa_handler = SIG_IGN};
    unsigned i, port;
    int64_t now;
    bool ok;
    if (argc != 5 || strcmp(argv[1], "--root") || strcmp(argv[3], "--now") ||
        !parse_integer(argv[4], &server.initial_time) ||
        server.initial_time < PTC_DAY_INDEX_EPOCH_UNIX + PTC_SECONDS_PER_DAY ||
        server.initial_time >= PTC_DAY_INDEX_EPOCH_UNIX + INT64_C(65536) * PTC_SECONDS_PER_DAY) {
        fputs("usage: net_companion_host_server --root <app_root> --now <unix_seconds>\n", stderr);
        return 2;
    }
    /* Keep all storage paths relative to the supplied root, including when
       the absolute TemporaryDirectory path exceeds the core's root buffer. */
    if (chdir(argv[2]) != 0 || sigemptyset(&stop.sa_mask) != 0 || sigemptyset(&ignore.sa_mask) != 0 ||
        sigaction(SIGTERM, &stop, NULL) != 0 ||
        sigaction(SIGINT, &stop, NULL) != 0 || sigaction(SIGPIPE, &ignore, NULL) != 0) {
        perror("host server setup");
        return 1;
    }
    ptc_fs_storage_init(&server.fs);
    server.storage = ptc_fs_storage_as_storage(&server.fs);
    ptc_pctl_stub_init(&server.pctl);
    server.pctl.model_elapsed_time = true;
    server.pctl.configured_minutes = 60;
    server.pctl.status.unrestricted_today = false;
    server.pctl.status.limited_today = true;
    server.pctl.status.remaining_available = true;
    server.pctl.status.remaining_minutes = 60;
    server.pctl.status.configured_minutes_available = true;
    server.pctl.status.configured_minutes = 60;
    server.pctl.status.play_timer_enabled = true;
    ptc_pctl_stub_reset_daily_usage(&server.pctl);
    ptc_fake_time_init(&server.clock, server.initial_time, 0, 0);
    if (!set_wall_clock(&server, control_number(&server, ".test-clock-offset"))) return 1;
    ptc_sysmodule_init(&server.core, ".", server.storage, &server.pctl.pctl, &server.clock.provider);
    server.core.config_random = fill_random;
    server.core.config_random_ctx = &server;
    server.mode_file = (PtcFileOperationMode){server.storage, "."};
    server.mode = (PtcOperationModeProvider){ptc_file_operation_mode_read, &server.mode_file};
    server.core.operation_mode_provider = &server.mode;
    ptc_net_api_init(&server.api, server.storage, ".", &BACKEND, &server);
    (void)ptc_net_api_sync_config(&server.api);
    server.api.backend_ready = true;
    ptc_net_pool_init(&server.pool, &server.api, &PAGES, NULL);
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) server.peers[i] = -1;
    server.listener = -1;
    now = monotonic_ns();
    if (now < 0 || !start_listener(&server, now, &port)) {
        perror("host server listener");
        if (server.listener >= 0) close(server.listener);
        return 1;
    }
    printf("READY %u\n", port);
    ok = fflush(stdout) == 0 && run_server(&server);
    if (!ok) fputs("host server loop failed\n", stderr);
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) close_peer(&server, i);
    close(server.listener);
    ptc_remote_auth_revoke_all(&server.api.auth);
    return ok && ptc_sysmodule_flush_state(&server.core) ? 0 : 1;
}
