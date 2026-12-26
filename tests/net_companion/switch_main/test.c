#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "switch.h"
#include "io_shim.h"
#include "release_manifest.h"
#include "companion/switch_ipc_client.h"
#include "net_companion/connection_pool.h"
#include "platform/host/mem_storage.h"
#include "platform/switch/fs_storage.h"
#include "platform/switch/time_client.h"
#include "platform/switch/time_provider.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define ROOT PLAYWISE_RELEASE_SD_ROOT
#define FLAG "sdmc:/atmosphere/contents/" PLAYWISE_NET_TITLE_ID "/flags/boot2.flag"
#define RUNTIME ROOT "/handover/net-runtime.json"
#define PAGE ROOT "/" PTC_NET_PAGE_PATH
#define DEVICE "kid-switch"
#define SECRET "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define CLIENT_NONCE "0102030405060708"
#define RESULTS_PATH "/api/v1/results/req-1"
#define SEC UINT64_C(1000000000)
#define PORT 8787
#define PID 42

_Static_assert(sizeof(PtcNetConnection) <= sizeof(PtcNetHttpParser) + sizeof(PtcNetResponse) + 1024,
    "each slot must reuse the request buffer for page streaming");

int net_companion_switch_main(void);
void __appInit(void);
void __appExit(void);
void *fake_heap_start, *fake_heap_end;

typedef struct { unsigned initialized, exited; } Resource;
typedef enum { FD_CLOSED, FD_LISTENER, FD_PEER } FdKind;
typedef struct { FdKind kind; bool nonblocking, reuse, bound; } Descriptor;
typedef struct { FILE token; bool open; size_t offset; } Page;
typedef struct {
    bool active, hold_page, received;
    int fd;
    const char *request;
    char response[2048];
    size_t received_bytes;
} Exchange;

static const char *scenario;
static unsigned step, samples, refresh_after, iterations;
static u64 ticks;
static int64_t wall_offset;
static bool connected;
static uint32_t ipv4;
static Resource sm, fs, sd, time_service, nifm, bsd, ipc;
static Descriptor descriptors[64];
static int next_fd = 3, listening = -1, old_listener, old_peer, second_peer;
static unsigned accepted, reads, sends, opened_pages, closed_pages, result_queries;
static unsigned stale_accepts, stale_reads, stale_sends;
static unsigned bind_failures, binds;
static u64 bind_ticks[8], error_at;
static uint32_t bound_ip;
static uint16_t bound_port;
static Page pages[PTC_NET_MAX_CONNECTIONS];
static const unsigned char page_bytes[] = {0x1f, 0x8b, 0x08, 0x00};
static Exchange exchange;
static PtcMemStorage storage;
static unsigned runtime_writes;
static unsigned heartbeats;
static char request[1024], session_id[33], challenge[33];
static uint8_t lan_key[32], session_key[32];

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s step %u tick %" PRIu64 " line %d: %s\n", \
            scenario, step, ticks, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static bool active(const Resource *resource)
{
    return resource->initialized != resource->exited;
}

static Result start(Resource *resource)
{
    CHECK(!active(resource));
    ++resource->initialized;
    return 0;
}

static void stop(Resource *resource)
{
    CHECK(active(resource));
    ++resource->exited;
}

static void put(const char *path, const char *text)
{
    CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, path, text));
}

static void set_config(bool enabled, uint16_t port, uint32_t epoch)
{
    PtcNetConfig config = {enabled, port, epoch};
    char text[128];
    CHECK(ptc_net_config_format(&config, text, sizeof(text)));
    put(ROOT "/remote.json", text);
}

static void check_status(bool running, const char *state, const char *ip, unsigned port, unsigned epoch)
{
    char text[512], expected[128];
    CHECK(storage.storage.vtable->read_text(&storage.storage, RUNTIME, text, sizeof(text)));
    CHECK(strstr(text, "\"release_id\":\"" PLAYWISE_BUILD_RELEASE_ID "\""));
    CHECK(strstr(text, "\"pid\":42,"));
    CHECK(strstr(text, running ? "\"running\":true," : "\"running\":false,"));
    CHECK(snprintf(expected, sizeof(expected), "\"ip\":\"%s\",\"port\":%u,\"key_epoch\":%u,\"state\":\"%s\"",
        ip, port, epoch, state) > 0);
    CHECK(strstr(text, expected));
}

static uint32_t address(unsigned char last)
{
    const unsigned char bytes[] = {192, 0, 2, last};
    uint32_t value;
    memcpy(&value, bytes, sizeof(value));
    return value;
}

static int64_t wall_now(void)
{
    return INT64_C(1796780000) + (int64_t)(ticks / SEC) + wall_offset;
}

Result smInitialize(void) { return start(&sm); }
void smExit(void) { CHECK(!active(&fs) && !active(&ipc)); stop(&sm); }
Result fsInitialize(void) { CHECK(active(&sm)); return start(&fs); }
void fsExit(void) { CHECK(!active(&sd)); stop(&fs); }
Result fsdevMountSdmc(void) { CHECK(active(&fs)); return start(&sd); }
void fsdevUnmountAll(void) { CHECK(!active(&time_service) && opened_pages == closed_pages); stop(&sd); }
Result ptc_switch_time_init(void) { CHECK(active(&sd)); return start(&time_service); }
void ptc_switch_time_exit(void) { stop(&time_service); }
Result nifmInitialize(u32 type) { CHECK(type == NifmServiceType_User); return start(&nifm); }
void nifmExit(void) { CHECK(!active(&bsd)); stop(&nifm); }

Result nifmGetInternetConnectionStatus(void *type, void *strength, NifmInternetConnectionStatus *status)
{
    CHECK(active(&nifm) && !type && !strength);
    ++samples;
    *status = connected ? NifmInternetConnectionStatus_Connected : NifmInternetConnectionStatus_Disconnected;
    return 0;
}

Result nifmGetCurrentIpAddress(u32 *value)
{
    CHECK(active(&nifm) && connected);
    *value = ipv4;
    return 0;
}

Result socketInitialize(const SocketInitConfig *cfg)
{
    CHECK(connected && active(&nifm));
    CHECK(cfg->tcp_tx_buf_size == 0x2000 && cfg->tcp_rx_buf_size == 0x2000);
    CHECK(cfg->tcp_tx_buf_max_size == 0 && cfg->tcp_rx_buf_max_size == 0);
    CHECK(cfg->udp_tx_buf_size == 0 && cfg->udp_rx_buf_size == 0);
    CHECK(cfg->sb_efficiency == 4 && cfg->num_bsd_sessions == 2 && cfg->bsd_service_type == BsdServiceType_User);
    return start(&bsd);
}

void socketExit(void)
{
    int fd;
    for (fd = 3; fd < next_fd; ++fd) CHECK(descriptors[fd].kind == FD_CLOSED);
    CHECK(opened_pages == closed_pages);
    stop(&bsd);
}

Result svcGetProcessId(u64 *pid, u32 process)
{
    CHECK(process == CUR_PROCESS_HANDLE);
    *pid = PID;
    return 0;
}

void svcSleepThread(int64_t ns)
{
    CHECK(ns > 0 && ns <= (int64_t)(3 * SEC) && ++iterations < 400);
    CHECK(listening < 0 && !active(&bsd));
    if (!connected) {
        CHECK(samples == 1 && bsd.initialized == 0 && binds == 0);
        check_status(true, "waiting_network", "", PORT, 1);
        connected = true;
    } else if (bsd.exited) {
        check_status(true, "backoff", "", PORT, 1);
    }
    ticks += (u64)ns;
}

u64 armGetSystemTick(void) { return ticks; }
u64 armTicksToNs(u64 value) { return value; }

void randomGet(void *out, size_t size)
{
    static unsigned call;
    CHECK(size == 16 || size == 32);
    memset(out, ++call, size);
}

static bool count_write(PtcStorage *s, const char *path, const char *text)
{
    if (!strcmp(path, RUNTIME)) ++runtime_writes;
    return storage.storage.vtable->write_text_atomic(s, path, text);
}

void ptc_fs_storage_init(PtcFsStorage *adapter)
{
    static PtcStorageVTable counted;
    CHECK(active(&sd));
    adapter->storage = storage.storage;
    counted = *storage.storage.vtable;
    counted.write_text_atomic = count_write;
    adapter->storage.vtable = &counted;
}

PtcStorage *ptc_fs_storage_as_storage(PtcFsStorage *adapter) { return &adapter->storage; }

static PtcClockSnapshot clock_now(PtcTimeProvider *provider)
{
    CHECK(provider && active(&time_service));
    return (PtcClockSnapshot){wall_now(), 2380, 600, 0};
}

void ptc_switch_time_provider_init(PtcSwitchTimeProvider *provider)
{
    static const PtcTimeProviderVTable vtable = {.now = clock_now};
    provider->provider.vtable = &vtable;
}

PtcTimeProvider *ptc_switch_time_provider_as_provider(PtcSwitchTimeProvider *provider)
{
    return &provider->provider;
}

void ptc_switch_ipc_client_init(PtcSwitchIpcClient *client)
{
    CHECK(active(&sm) && !client->initialized);
    (void)start(&ipc);
    client->initialized = true;
}

void ptc_switch_ipc_client_exit(PtcSwitchIpcClient *client)
{
    CHECK(client->initialized && listening < 0 && opened_pages == closed_pages);
    client->initialized = false;
    stop(&ipc);
}

bool ptc_switch_ipc_client_probe(PtcSwitchIpcClient *client)
{
    CHECK(client->initialized && active(&ipc));
    return true;
}

bool ptc_switch_ipc_net_heartbeat(PtcSwitchIpcClient *client, const PtcIpcNetHeartbeat *beat)
{
    CHECK(client->initialized && beat->pid == PID && beat->updated_at == wall_now());
    CHECK(!strcmp(beat->release, PLAYWISE_BUILD_RELEASE_ID));
    ++heartbeats;
    return !strcmp(scenario, "ipc_idle") || !strcmp(scenario, "ipc_repair");
}

bool ptc_switch_ipc_net_submit(PtcSwitchIpcClient *client, const char *json, PtcIpcSubmitStatus *status)
{
    (void)client;
    (void)json;
    (void)status;
    CHECK(false);
    return false;
}

bool ptc_switch_ipc_net_get_result(PtcSwitchIpcClient *client, const char *id,
    PtcIpcResultStatus *status, char *out, size_t size)
{
    CHECK(client->initialized && active(&ipc) && !strcmp(id, "req-1") && out && size);
    ++result_queries;
    *status = PTC_IPC_RESULT_PENDING;
    return true;
}

static Descriptor *descriptor(int fd)
{
    CHECK(active(&bsd) && fd >= 3 && fd < next_fd && descriptors[fd].kind != FD_CLOSED);
    return &descriptors[fd];
}

static int open_fd(FdKind kind)
{
    CHECK(active(&bsd) && (size_t)next_fd < COUNT(descriptors));
    descriptors[next_fd] = (Descriptor){.kind = kind};
    return next_fd++;
}

int test_socket(int domain, int type, int protocol)
{
    int fd;
    CHECK(domain == AF_INET && type == SOCK_STREAM && protocol == IPPROTO_TCP);
    CHECK(listening < 0);
    for (fd = 3; fd < next_fd; ++fd) CHECK(descriptors[fd].kind == FD_CLOSED);
    return open_fd(FD_LISTENER);
}

int test_fcntl(int fd, int command, int flags)
{
    CHECK(command == F_SETFL && flags == O_NONBLOCK);
    descriptor(fd)->nonblocking = true;
    return 0;
}

int test_setsockopt(int fd, int level, int name, const void *value, size_t size)
{
    CHECK(descriptor(fd)->kind == FD_LISTENER && level == SOL_SOCKET && name == SO_REUSEADDR);
    CHECK(size == sizeof(int) && *(const int *)value == 1);
    descriptor(fd)->reuse = true;
    return 0;
}

uint16_t test_htons(uint16_t host)
{
    unsigned char bytes[] = {(unsigned char)(host >> 8), (unsigned char)host};
    uint16_t network;
    memcpy(&network, bytes, sizeof(network));
    return network;
}

int test_bind(int fd, const struct sockaddr *input, size_t size)
{
    const struct sockaddr_in *in = (const struct sockaddr_in *)input;
    Descriptor *entry = descriptor(fd);
    CHECK(entry->kind == FD_LISTENER && entry->nonblocking && entry->reuse);
    CHECK(size == sizeof(*in) && in->sin_family == AF_INET && in->sin_addr.s_addr == ipv4);
    CHECK(binds < COUNT(bind_ticks));
    bind_ticks[binds++] = ticks;
    if (bind_failures) {
        --bind_failures;
        errno = EADDRINUSE;
        return -1;
    }
    bound_ip = in->sin_addr.s_addr;
    bound_port = test_htons(in->sin_port);
    entry->bound = true;
    return 0;
}

int test_listen(int fd, int backlog)
{
    CHECK(descriptor(fd)->bound && listening < 0 && backlog == (int)PTC_NET_MAX_CONNECTIONS);
    listening = fd;
    return 0;
}

int test_accept(int fd, struct sockaddr *peer_address, void *size)
{
    CHECK(fd == listening && descriptor(fd)->bound && !peer_address && !size);
    if (!exchange.active || exchange.fd >= 0) {
        errno = EAGAIN;
        return -1;
    }
    ++accepted;
    exchange.fd = open_fd(FD_PEER);
    return exchange.fd;
}

ssize_t test_recv(int fd, void *buffer, size_t size, int flags)
{
    size_t length;
    CHECK(fd == exchange.fd && exchange.active && !exchange.received);
    CHECK(descriptor(fd)->nonblocking && !flags);
    length = strlen(exchange.request);
    CHECK(length <= size);
    memcpy(buffer, exchange.request, length);
    exchange.received = true;
    ++reads;
    return (ssize_t)length;
}

ssize_t test_send(int fd, const void *buffer, size_t size, int flags)
{
    CHECK(descriptor(fd)->kind == FD_PEER && !flags && size > 0);
    CHECK(fd == exchange.fd && exchange.active && exchange.received);
    if (exchange.hold_page && exchange.received_bytes) {
        CHECK(size == sizeof(page_bytes) && !memcmp(buffer, page_bytes, size));
        CHECK(strstr(exchange.response, "HTTP/1.1 200 OK\r\n") && strstr(exchange.response, "Content-Encoding: gzip"));
        exchange.active = false;
        size = 1; /* Leave the peer and its page stream open for recovery or shutdown. */
    }
    CHECK(size < sizeof(exchange.response) - exchange.received_bytes);
    memcpy(exchange.response + exchange.received_bytes, buffer, size);
    exchange.received_bytes += size;
    exchange.response[exchange.received_bytes] = '\0';
    ++sends;
    return (ssize_t)size;
}

int test_close(int fd)
{
    descriptor(fd)->kind = FD_CLOSED;
    if (fd == listening) listening = -1;
    return 0;
}

const char *test_inet_ntop(int family, const void *input, char *out, size_t size)
{
    const unsigned char *p = input;
    CHECK(family == AF_INET);
    CHECK(snprintf(out, size, "%u.%u.%u.%u",
        (unsigned)p[0], (unsigned)p[1], (unsigned)p[2], (unsigned)p[3]) < (int)size);
    return out;
}

static Page *find_page(FILE *file)
{
    size_t i;
    for (i = 0; i < COUNT(pages); ++i) {
        if (file == &pages[i].token) {
            CHECK(pages[i].open);
            return &pages[i];
        }
    }
    CHECK(false);
    return NULL;
}

FILE *test_fopen(const char *path, const char *mode)
{
    size_t i;
    CHECK(active(&sd) && !strcmp(path, PAGE) && !strcmp(mode, "rb"));
    for (i = 0; i < COUNT(pages); ++i) {
        if (!pages[i].open) {
            pages[i].open = true;
            pages[i].offset = 0;
            ++opened_pages;
            return &pages[i].token;
        }
    }
    CHECK(false);
    return NULL;
}

int test_fileno(FILE *file) { return 1000 + (int)(find_page(file) - pages); }

int test_fstat(int fd, struct stat *info)
{
    CHECK(fd >= 1000 && (size_t)(fd - 1000) < COUNT(pages) && pages[fd - 1000].open);
    *info = (struct stat){PTC_TEST_S_IFREG, (long)sizeof(page_bytes)};
    return 0;
}

int test_setvbuf(FILE *file, char *buffer, int mode, size_t size)
{
    CHECK(find_page(file) && !buffer && mode == _IONBF && !size);
    return 0;
}

size_t test_fread(void *out, size_t size, size_t count, FILE *file)
{
    Page *page = find_page(file);
    CHECK(size == 1 && count <= sizeof(page_bytes) - page->offset);
    memcpy(out, page_bytes + page->offset, count);
    page->offset += count;
    return count;
}

int test_fclose(FILE *file)
{
    find_page(file)->open = false;
    ++closed_pages;
    return 0;
}

static int mark_event(struct pollfd *fds, int fd, short event)
{
    size_t i;
    for (i = 0; i <= PTC_NET_MAX_CONNECTIONS; ++i) {
        if (fds[i].fd == fd) {
            CHECK((fds[i].events & event) || event == POLLERR);
            fds[i].revents = event;
            return 1;
        }
    }
    CHECK(false);
    return 0;
}

static int begin_request(struct pollfd *fds, const char *wire, bool hold_page)
{
    CHECK(!exchange.active);
    exchange = (Exchange){.active = true, .hold_page = hold_page, .fd = -1, .request = wire};
    ++step;
    return mark_event(fds, listening, POLLIN);
}

static int begin_page(struct pollfd *fds)
{
    return begin_request(fds, "GET / HTTP/1.1\r\nAccept-Encoding: gzip\r\n\r\n", true);
}

static int remove_boot_flag(void)
{
    CHECK(storage.storage.vtable->remove_path(&storage.storage, FLAG));
    ++step;
    return 0;
}

static int network_step(struct pollfd *fds)
{
    int events;
    switch (step) {
    case 0:
        CHECK(connected && samples >= 2 && binds == 1);
        CHECK(bound_ip == address(10) && bound_port == PORT);
        check_status(true, "listening", "192.0.2.10", PORT, 1);
        return begin_page(fds);
    case 1:
        CHECK(opened_pages == closed_pages + 1);
        old_listener = listening;
        old_peer = exchange.fd;
        stale_accepts = accepted;
        stale_reads = reads;
        stale_sends = sends;
        refresh_after = samples;
        ++step;
        ticks += 4 * SEC;
        events = mark_event(fds, old_listener, POLLIN);
        return events + mark_event(fds, old_peer, POLLOUT);
    case 2:
        CHECK(samples > refresh_after && listening != old_listener && binds == 2);
        CHECK(descriptors[old_listener].kind == FD_CLOSED && descriptors[old_peer].kind == FD_CLOSED);
        CHECK(accepted == stale_accepts && reads == stale_reads && sends == stale_sends);
        CHECK(opened_pages == closed_pages && bound_ip == address(10));
        check_status(true, "listening", "192.0.2.10", PORT, 1);
        return begin_page(fds);
    case 3:
        CHECK(opened_pages == closed_pages + 1);
        old_listener = listening;
        old_peer = exchange.fd;
        ipv4 = address(11);
        refresh_after = samples;
        ++step;
        return 0;
    case 4:
        if (samples == refresh_after) return 0;
        CHECK(listening != old_listener && binds == 3 && bound_ip == address(11));
        CHECK(descriptors[old_listener].kind == FD_CLOSED && descriptors[old_peer].kind == FD_CLOSED);
        CHECK(opened_pages == closed_pages && bsd.initialized == 1);
        check_status(true, "listening", "192.0.2.11", PORT, 1);
        return begin_page(fds);
    case 5:
        CHECK(opened_pages == closed_pages + 1 && descriptor(exchange.fd)->kind == FD_PEER);
        return remove_boot_flag();
    default:
        return 0;
    }
}

static int backoff_step(struct pollfd *fds)
{
    static const unsigned expected_seconds[] = {1, 3, 8, 23};
    size_t i;
    switch (step) {
    case 0:
        check_status(true, "listening", "192.0.2.10", PORT, 1);
        return begin_page(fds);
    case 1:
        bind_failures = 3;
        error_at = ticks;
        old_listener = listening;
        old_peer = exchange.fd;
        ++step;
        return mark_event(fds, listening, POLLERR);
    case 2:
        CHECK(binds == 5 && bsd.initialized == 5 && bsd.exited == 4 && !bind_failures);
        CHECK(descriptors[old_listener].kind == FD_CLOSED && descriptors[old_peer].kind == FD_CLOSED);
        CHECK(opened_pages == 1 && closed_pages == 1);
        for (i = 0; i < COUNT(expected_seconds); ++i)
            CHECK(bind_ticks[i + 1u] == error_at + expected_seconds[i] * SEC);
        check_status(true, "listening", "192.0.2.10", PORT, 1);
        return remove_boot_flag();
    default:
        return 0;
    }
}

static void response_id(const char *key, char out[33])
{
    const char *value = strstr(exchange.response, key);
    CHECK(value);
    value += strlen(key);
    CHECK(strlen(value) >= 33 && value[32] == '"');
    memcpy(out, value, 32);
    out[32] = '\0';
}

static void session_request(void)
{
    char challenge_id[33], proof[65], body[256];
    int length;
    CHECK(strstr(exchange.response, "HTTP/1.1 200 OK"));
    response_id("\"challenge_id\":\"", challenge_id);
    response_id("\"challenge\":\"", challenge);
    CHECK(ptc_remote_derive_lan_key(SECRET, DEVICE, lan_key));
    CHECK(ptc_remote_compute_session_proof(lan_key, DEVICE, challenge_id, challenge, CLIENT_NONCE, proof));
    length = snprintf(body, sizeof(body),
        "{\"device_id\":\"" DEVICE "\",\"challenge_id\":\"%s\",\"client_nonce\":\"" CLIENT_NONCE "\",\"proof\":\"%s\"}",
        challenge_id, proof);
    CHECK(length > 0 && (size_t)length < sizeof(body));
    length = snprintf(request, sizeof(request),
        "POST /api/v1/session HTTP/1.1\r\nContent-Length: %d\r\nContent-Type: application/json\r\n\r\n%s", length, body);
    CHECK(length > 0 && (size_t)length < sizeof(request));
}

static void signed_request(const char *nonce)
{
    char signature[65];
    int length;
    CHECK(ptc_remote_compute_http_signature(session_key, "GET", RESULTS_PATH, wall_now(), nonce, NULL, 0, signature));
    length = snprintf(request, sizeof(request), "GET " RESULTS_PATH " HTTP/1.1\r\n"
        "X-PlayWise-Session: %s\r\nX-PlayWise-Timestamp: %" PRId64 "\r\n"
        "X-PlayWise-Nonce: %s\r\nX-PlayWise-Signature: %s\r\n\r\n", session_id, wall_now(), nonce, signature);
    CHECK(length > 0 && (size_t)length < sizeof(request));
}

static int wall_step(struct pollfd *fds)
{
    switch (step) {
    case 0:
        return begin_request(fds, "GET /api/v1/challenge HTTP/1.1\r\n\r\n", false);
    case 1:
        session_request();
        return begin_request(fds, request, false);
    case 2:
        CHECK(strstr(exchange.response, "HTTP/1.1 200 OK"));
        response_id("\"session_id\":\"", session_id);
        CHECK(ptc_remote_derive_session_key(lan_key, session_id, challenge, CLIENT_NONCE, session_key));
        signed_request("1011121314151617");
        return begin_request(fds, request, false);
    case 3:
        CHECK(strstr(exchange.response, "HTTP/1.1 202 Accepted") && result_queries == 1);
        return begin_page(fds);
    case 4:
        old_peer = exchange.fd;
        return begin_page(fds);
    case 5:
        CHECK(opened_pages == closed_pages + 2);
        second_peer = exchange.fd;
        old_listener = listening;
        wall_offset += 7;
        refresh_after = samples;
        ++step;
        return 0;
    case 6:
        if (samples == refresh_after) return 0;
        CHECK(listening == old_listener && binds == 1);
        CHECK(descriptors[old_peer].kind == FD_CLOSED && descriptors[second_peer].kind == FD_CLOSED);
        CHECK(opened_pages == closed_pages);
        signed_request("2021222324252627");
        return begin_request(fds, request, false);
    case 7:
        CHECK(strstr(exchange.response, "HTTP/1.1 401 Unauthorized") &&
            strstr(exchange.response, "remote_auth_required") && result_queries == 1);
        return remove_boot_flag();
    default:
        return 0;
    }
}

static int config_step(struct pollfd *fds)
{
    switch (step) {
    case 0:
        return begin_page(fds);
    case 1:
        old_listener = listening;
        old_peer = exchange.fd;
        CHECK(opened_pages == closed_pages + 1);
        set_config(true, PORT, 2);
        refresh_after = samples;
        ++step;
        return 0;
    case 2:
        if (samples == refresh_after) return 0;
        CHECK(listening == old_listener && binds == 1 && descriptors[old_peer].kind == FD_CLOSED);
        CHECK(opened_pages == closed_pages);
        check_status(true, "listening", "192.0.2.10", PORT, 2);
        return begin_page(fds);
    case 3:
        old_peer = exchange.fd;
        CHECK(opened_pages == closed_pages + 1);
        set_config(true, 9001, 2);
        refresh_after = samples;
        ++step;
        return 0;
    case 4:
        if (samples == refresh_after) return 0;
        CHECK(listening != old_listener && binds == 2 && bound_port == 9001);
        CHECK(descriptors[old_listener].kind == FD_CLOSED && descriptors[old_peer].kind == FD_CLOSED);
        CHECK(opened_pages == closed_pages);
        check_status(true, "listening", "192.0.2.10", 9001, 2);
        return begin_page(fds);
    case 5:
        CHECK(opened_pages == closed_pages + 1 && descriptor(exchange.fd)->kind == FD_PEER);
        set_config(false, 9001, 2);
        ++step;
        return 0;
    default:
        return 0;
    }
}

int test_poll(struct pollfd *fds, size_t count, int milliseconds)
{
    size_t i;
    int events;
    CHECK(++iterations < 3700 && milliseconds > 0 && milliseconds <= 3000 && count == PTC_NET_MAX_CONNECTIONS + 1u);
    CHECK(listening >= 0 && fds[0].fd == listening);
    for (i = 0; i < count; ++i) {
        CHECK(!fds[i].revents);
        if (i && fds[i].fd >= 0) CHECK(milliseconds <= 1000);
        if (fds[i].fd >= 0) CHECK(descriptor(fds[i].fd)->kind == (i ? FD_PEER : FD_LISTENER));
    }
    if (exchange.active) CHECK(exchange.fd >= 3 && exchange.fd < next_fd);
    if (exchange.active && descriptors[exchange.fd].kind != FD_CLOSED)
        events = mark_event(fds, exchange.fd, exchange.received ? POLLOUT : POLLIN);
    else {
        exchange.active = false;
        if (!strcmp(scenario, "ipc_repair")) {
            events = 0;
            if (ticks == 57 * SEC) {
                CHECK(storage.storage.vtable->remove_path(&storage.storage, RUNTIME));
                storage.fail_write_path_contains = "net-runtime.json";
            } else if (ticks == 60 * SEC) {
                CHECK(runtime_writes == 2 && !storage.storage.vtable->exists(&storage.storage, RUNTIME));
                storage.fail_write_path_contains = NULL;
            } else if (!step && ticks == 63 * SEC) {
                CHECK(runtime_writes == 3);
                check_status(true, "listening", "192.0.2.10", PORT, 1);
                events = begin_page(fds);
            } else if (step == 1) events = remove_boot_flag();
        } else if (!strcmp(scenario, "idle") || !strcmp(scenario, "ipc_idle")) {
            events = 0;
            if (!step && ticks == 3600 * SEC) {
                CHECK(iterations == 1201 && samples == 1201 && heartbeats == 1200);
                CHECK(runtime_writes == (!strcmp(scenario, "idle") ? 401u : 1u));
                check_status(true, "listening", "192.0.2.10", PORT, 1);
                CHECK(milliseconds == 3000);
                old_listener = listening;
                ticks += 1 * SEC;
            } else if (!step && ticks == 3604 * SEC) {
                CHECK(listening == old_listener && binds == 1 && !accepted && milliseconds == 3000);
                CHECK(runtime_writes == (!strcmp(scenario, "idle") ? 401u : 1u));
                ticks += 6 * SEC;
                events = mark_event(fds, listening, POLLIN);
            } else if (!step && ticks == 3610 * SEC) {
                CHECK(listening != old_listener && binds == 2 && !accepted);
                events = begin_page(fds);
            } else if (step == 1) events = remove_boot_flag();
        } else if (!strcmp(scenario, "network")) events = network_step(fds);
        else if (!strcmp(scenario, "backoff")) events = backoff_step(fds);
        else if (!strcmp(scenario, "wall")) events = wall_step(fds);
        else events = config_step(fds);
    }
    if (!events) ticks += (u64)milliseconds * 1000000;
    return events;
}

int main(int argc, char **argv)
{
    const Resource *const resources[] = {&sm, &fs, &sd, &time_service, &nifm, &bsd, &ipc};
    size_t i;
    int fd;
    bool disabled;
    PtcNetConfig config;
    scenario = argc == 2 ? argv[1] : "(missing scenario)";
    disabled = !strcmp(scenario, "config");
    CHECK(!strcmp(scenario, "network") || !strcmp(scenario, "backoff") ||
        !strcmp(scenario, "wall") || !strcmp(scenario, "idle") || !strcmp(scenario, "ipc_idle") ||
        !strcmp(scenario, "ipc_repair") || disabled);
    connected = strcmp(scenario, "network") != 0;
    ipv4 = address(10);
    ptc_mem_storage_init(&storage);
    set_config(true, PORT, 1);
    put(FLAG, "");
    put(PAGE, "present");
    put(ROOT "/config.json", "{\"device_id\":\"" DEVICE "\"}");
    put(ROOT "/credentials.json", "{\"remote_secret\":\"" SECRET "\"}");

    __appInit();
    CHECK(net_companion_switch_main() == 0);
    CHECK(listening < 0 && !active(&ipc) && opened_pages > 0 && opened_pages == closed_pages);
    CHECK(storage.storage.vtable->exists(&storage.storage, FLAG) == disabled);
    CHECK(ptc_net_load_config(&storage.storage, ROOT, &config) && config.lan_enabled != disabled);
    check_status(false, "stopped", "", disabled ? 9001 : PORT, disabled ? 2 : 1);
    __appExit();
    for (i = 0; i < COUNT(resources); ++i) CHECK(resources[i]->initialized && !active(resources[i]));
    for (fd = 3; fd < next_fd; ++fd) CHECK(descriptors[fd].kind == FD_CLOSED);
    printf("PASS: net Switch main %s\n", scenario);
    return 0;
}
