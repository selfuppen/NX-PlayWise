#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../net_companion/connection_pool.h"
#include "../../net_companion/net_recovery.h"
#include "../../platform/host/fake_time.h"
#include "../../platform/host/mem_storage.h"
#include "../../platform/host/pctl_stub.h"
#include "../../sysmodule/sysmodule_internal.h"
#include "../../third_party/cjson/cJSON.h"

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "test_net_companion:%d: %s\n", __LINE__, #expr); exit(1); } \
} while (0)

#define DAY 2380
#define DEVICE "kid-switch"
#define SECRET "e1a969d17fb64423b0f405bcc058f418e1a969d17fb64423b0f405bcc058f418"
#define ROTATED_SECRET "e1a969d17fb64423b0f405bcc058f418e1a969d17fb64423b0f405bcc058f417"
#define CONFIG(epoch) "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":" epoch "}"
#define WEEK(last_minutes) "[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60}," \
    "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60}," \
    "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60}," \
    "{\"mode\":\"limit\",\"minutes\":" last_minutes "}]"

static PtcNetHttpParser parser;
static PtcNetConnectionPool pool;
static PtcNetApi api;
static PtcNetResponse response;
static PtcMemStorage mem;
static PtcSysmodule core;
static PtcPctlStub pctl;
static PtcFakeTime clock_fake;
static uint8_t session_key[32];
static char session_id[33];
static uint64_t nonce_counter, seq;
static unsigned random_counter, duplicates, accepted;
static bool quiescing, defer_processing;

static void seed(const char *path, const char *text)
{
    CHECK(mem.storage.vtable->write_text_atomic(&mem.storage, path, text));
}

static void test_parser(void)
{
    const char *request = "POST /api/v1/actions HTTP/1.1\r\ncontent-LENGTH: 2\r\n"
        "Content-Type: application/json\r\nAccept-Encoding: gzip\r\nX-PlayWise-Session: key\r\n"
        "x-playwise-timestamp: 123\r\nX-PlayWise-Nonce: 1234\r\nx-playwise-signature: sig\r\n\r\n{}";
    static const struct { const char *wire; PtcNetHttpParseResult result; } cases[] = {
        {"GET / HTTP/1.1\r\nContent-Length: 6145\r\n\r\n", PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE},
        {"POST / HTTP/1.1\r\nContent-Length: 999999999999999999999999999\r\n\r\n", PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE},
        {"DELETE / HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_METHOD_NOT_ALLOWED},
        {"GET / HTTP/1.1\r\nContent-Length: 0\r\ncontent-length: 0\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"POST / HTTP/1.1\r\nContent-Length: +1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET /web/../private HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET /%2e%2e/private HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET /x%00 HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET http://127.0.0.1/ HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET / HTTP/1.0\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET / HTTP/1.1\r\nX-Bad: a\x01\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET / HTTP/1.1\r\n X-Folded: a\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
        {"GET / HTTP/1.1\r\n\r\nGET / HTTP/1.1\r\n\r\n", PTC_NET_HTTP_ERROR_BAD_REQUEST},
    };
    static char huge[PTC_NET_HTTP_MAX_BODY_BYTES];
    size_t i, length = strlen(request);
    ptc_net_http_init(&parser);
    for (i = 0; i < length; ++i) {
        CHECK(ptc_net_http_feed(&parser, request + i, 1) ==
            (i + 1 == length ? PTC_NET_HTTP_COMPLETE : PTC_NET_HTTP_NEED_MORE));
    }
    CHECK(!strcmp(parser.request.method, "POST") && !strcmp(parser.request.path, "/api/v1/actions"));
    CHECK(!strcmp(parser.request.content_type, "application/json") && !strcmp(parser.request.accept_encoding, "gzip"));
    CHECK(!strcmp(parser.request.session, "key") && !strcmp(parser.request.timestamp, "123") &&
        !strcmp(parser.request.nonce, "1234") && !strcmp(parser.request.signature, "sig"));
    CHECK(parser.request.body_len == 2 && !strcmp((const char *)parser.request.body, "{}"));
    CHECK(ptc_net_http_eof(&parser) == PTC_NET_HTTP_COMPLETE);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        ptc_net_http_init(&parser);
        CHECK(ptc_net_http_feed(&parser, cases[i].wire, strlen(cases[i].wire)) == cases[i].result);
    }

    memset(huge, 'X', sizeof(huge));
    ptc_net_http_init(&parser);
    CHECK(ptc_net_http_feed(&parser, huge, sizeof(huge)) == PTC_NET_HTTP_ERROR_HEADERS_TOO_LARGE);
    ptc_net_http_init(&parser);
    memcpy(huge, "GET / HTTP/1.1\r\nX-Large: ", sizeof("GET / HTTP/1.1\r\nX-Large: ") - 1);
    memcpy(huge + PTC_NET_HTTP_MAX_HEADER_BYTES - 4, "\r\n\r\n", 4);
    CHECK(ptc_net_http_feed(&parser, huge, PTC_NET_HTTP_MAX_HEADER_BYTES) == PTC_NET_HTTP_COMPLETE);
    memset(huge, 'X', sizeof(huge));
    ptc_net_http_init(&parser);
    request = "POST / HTTP/1.1\r\nContent-Length: 6144\r\n\r\n";
    CHECK(ptc_net_http_feed(&parser, request, strlen(request)) == PTC_NET_HTTP_NEED_MORE);
    CHECK(ptc_net_http_feed(&parser, huge, sizeof(huge)) == PTC_NET_HTTP_COMPLETE);
    ptc_net_http_init(&parser);
    CHECK(ptc_net_http_feed(&parser, request, strlen(request)) == PTC_NET_HTTP_NEED_MORE);
    CHECK(ptc_net_http_feed(&parser, huge, 1) == PTC_NET_HTTP_NEED_MORE);
    CHECK(ptc_net_http_eof(&parser) == PTC_NET_HTTP_ERROR_BAD_REQUEST);
}

static void test_config(void)
{
    static const char *const invalid[] = {
        "{\"version\":2,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":1}",
        "{\"version\":1,\"lan_enabled\":1,\"lan_port\":8787,\"key_epoch\":1}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":1023,\"key_epoch\":1}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":65536,\"key_epoch\":1}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":0}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":4294967296}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":1.0}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":1,\"key_\\u0065poch\":2}",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":1,\"extra\":false}",
        CONFIG("1") " trailing",
    };
    PtcNetConfig config;
    char text[512];
    cJSON *json;
    size_t i;
    ptc_mem_storage_init(&mem);
    CHECK(ptc_net_load_config(&mem.storage, "app", &config));
    CHECK(!config.lan_enabled && config.lan_port == 8787 && config.key_epoch == 1);
    CHECK(ptc_net_config_format(&config, text, sizeof(text)) && ptc_net_config_parse(text, &config));
    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) CHECK(!ptc_net_config_parse(invalid[i], &config));
    CHECK(ptc_net_config_parse(CONFIG("1"), &config));
    CHECK(ptc_net_format_runtime_status(&config, "release-test", 42, true,
        "192.168.1.4", "listening", 1234, text, sizeof(text)));
    json = cJSON_ParseWithOpts(text, NULL, true);
    CHECK(json && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "running")));
    CHECK(cJSON_GetObjectItemCaseSensitive(json, "pid")->valueint == 42);
    CHECK(cJSON_GetObjectItemCaseSensitive(json, "updated_at")->valueint == 1234);
    cJSON_Delete(json);
    CHECK(!ptc_net_config_format(&config, text, 5) && !text[0]);
}

/* Mirror the IPC queue/result boundary and run the actual core with
   deterministic storage, clock and PCTL adapters. */
static bool test_get(void *ctx, const char *id, PtcIpcResultStatus *status, char *out, size_t size)
{
    char path[320];
    PtcStorage *storage = &mem.storage;
    (void)ctx;
    snprintf(path, sizeof(path), "app/results/%s.json", id);
    if (storage->vtable->read_text(storage, path, out, size)) *status = PTC_IPC_RESULT_READY;
    else {
        snprintf(path, sizeof(path), "app/inbox/pending/%s.json", id);
        *status = storage->vtable->exists(storage, path) ? PTC_IPC_RESULT_PENDING : PTC_IPC_RESULT_NOT_FOUND;
    }
    return true;
}

static bool test_submit(void *ctx, const char *id, const char *payload, PtcIpcSubmitStatus *status,
    PtcIpcResultStatus *result, char *out, size_t size)
{
    char path[320], existing[PTC_IPC_MAX_REQUEST_SIZE + 1u];
    CHECK(test_get(ctx, id, result, out, size));
    if (quiescing) {
        *status = PTC_IPC_SUBMIT_QUIESCING;
        return true;
    }
    snprintf(path, sizeof(path), "app/inbox/pending/%s.json", id);
    if (*result != PTC_IPC_RESULT_NOT_FOUND) {
        if (*result == PTC_IPC_RESULT_PENDING &&
            mem.storage.vtable->read_text(&mem.storage, path, existing, sizeof(existing)) &&
            strcmp(existing, payload) != 0) *status = PTC_IPC_SUBMIT_CONFLICT;
        else {
            *status = PTC_IPC_SUBMIT_DUPLICATE;
            ++duplicates;
        }
        return true;
    }
    seed(path, payload);
    *status = PTC_IPC_SUBMIT_ACCEPTED;
    ++accepted;
    if (!defer_processing) CHECK(ptc_sysmodule_process_all(&core) == 1);
    return test_get(ctx, id, result, out, size);
}

static int64_t test_now(void *ctx)
{
    (void)ctx;
    return clock_fake.snapshot.unix_seconds;
}

static uint16_t test_day(void *ctx)
{
    (void)ctx;
    return clock_fake.snapshot.day_index;
}

static bool test_random(void *ctx, uint8_t *out, size_t size)
{
    size_t i;
    (void)ctx;
    for (i = 0; i < size; ++i) out[i] = (uint8_t)(++random_counter);
    return true;
}

static const PtcNetBackendOps BACKEND = {test_submit, test_get, test_now, test_day, test_random};

static void fixture(void)
{
    PtcRules rules;
    unsigned i;
    ptc_mem_storage_init(&mem);
    ptc_pctl_stub_init(&pctl);
    pctl.model_elapsed_time = true;
    pctl.configured_minutes = 60;
    pctl.status.limited_today = true;
    pctl.status.remaining_available = true;
    pctl.status.remaining_minutes = 60;
    pctl.status.configured_minutes_available = true;
    pctl.status.configured_minutes = 60;
    pctl.status.play_timer_enabled = true;
    ptc_fake_time_init(&clock_fake, 1783526401, DAY, 720);
    ptc_sysmodule_init(&core, "app", &mem.storage, &pctl.pctl, &clock_fake.provider);
    seed("app/config.json", "{\"version\":1,\"device_id\":\"" DEVICE "\",\"max_add_minutes\":240}");
    seed("app/credentials.json", "{\"version\":1,\"grant_secret\":\"" ROTATED_SECRET "\",\"remote_secret\":\"" SECRET "\"}");
    seed("app/auth.json", "{\"pin_hash\":\"secret-pin\",\"pin_salt\":\"hidden\"}");
    seed("app/remote.json", CONFIG("1"));
    seed("app/rules.json", "{\"version\":1,\"week\":" WEEK("60") "}");
    seed("app/setup.json", "{\"version\":1,\"phase\":\"active\",\"compatibility_status\":\"verified\","
        "\"restriction_cleared\":true,\"snapshot_available\":true,\"activate_after\":0,\"last_error\":\"\"}");
    seed("app/environment.json", "{\"read_ok\":true,\"hos\":\"22.5.0\",\"model\":\"mariko-oled\"}");
    CHECK(load_rules(&core, &rules));
    rules.bedtime.enabled = true;
    for (i = 0; i < 7; ++i) rules.bedtime.week[i] = (PtcBedtimeWindow){true, 1260, 420};
    CHECK(save_rules(&core, &rules));
    accepted = duplicates = random_counter = 0;
    quiescing = defer_processing = false;
    nonce_counter = seq = 0;
    session_id[0] = '\0';
    ptc_net_api_init(&api, &mem.storage, "app", &BACKEND, NULL);
    CHECK(ptc_net_api_sync_config(&api) & PTC_NET_CONFIG_REVOKED);
    CHECK(api.identity_ready);
    api.backend_ready = true;
}

static void nonce(char out[17])
{
    snprintf(out, 17, "%016" PRIx64, ++nonce_counter);
}

static void route(const char *method, const char *path, const char *body, const char *http_nonce, bool corrupt)
{
    char header[1024], signature[65];
    int length;
    size_t body_size = strlen(body);
    length = snprintf(header, sizeof(header), "%s %s HTTP/1.1\r\nHost: test\r\nContent-Length: %zu\r\n",
        method, path, body_size);
    CHECK(length > 0 && (size_t)length < sizeof(header));
    if (http_nonce) {
        int appended;
        CHECK(ptc_remote_compute_http_signature(session_key, method, path, test_now(NULL), http_nonce,
            (const uint8_t *)body, body_size, signature));
        if (corrupt) signature[0] = signature[0] == '0' ? '1' : '0';
        appended = snprintf(header + length, sizeof(header) - (size_t)length,
            "X-PlayWise-Session: %s\r\nX-PlayWise-Timestamp: %" PRId64 "\r\n"
            "X-PlayWise-Nonce: %s\r\nX-PlayWise-Signature: %s\r\n",
            session_id, test_now(NULL), http_nonce, signature);
        CHECK(appended > 0 && (size_t)appended < sizeof(header) - (size_t)length);
        length += appended;
    }
    memcpy(header + length, "\r\n", 2);
    ptc_net_http_init(&parser);
    CHECK(ptc_net_http_feed(&parser, header, (size_t)length + 2) ==
        (body_size ? PTC_NET_HTTP_NEED_MORE : PTC_NET_HTTP_COMPLETE));
    if (body_size) CHECK(ptc_net_http_feed(&parser, body, body_size) == PTC_NET_HTTP_COMPLETE);
    ptc_net_api_route(&api, &parser.request, &response);
}

static void expect(unsigned http, const char *contents)
{
    if (response.status != http || (contents && !strstr(response.body, contents))) {
        fprintf(stderr, "expected HTTP %u containing %s, received HTTP %u: %.480s\n",
            http, contents ? contents : "(anything)", response.status, response.body);
        exit(1);
    }
}

static void member_string(const char *key, char *out, size_t size)
{
    cJSON *json = cJSON_ParseWithOpts(response.body, NULL, true);
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, key));
    CHECK(value && strlen(value) < size);
    memcpy(out, value, strlen(value) + 1u);
    cJSON_Delete(json);
}

static void handshake(const char *secret, bool valid, unsigned http)
{
    char id[33], value[33], proof[65], body[512];
    const char *client_nonce = "732db0442fe0802a";
    uint8_t lan_key[32];
    route("GET", "/api/v1/challenge", "", NULL, false);
    expect(200, "\"server_time\":");
    member_string("challenge_id", id, sizeof(id));
    member_string("challenge", value, sizeof(value));
    CHECK(ptc_remote_derive_lan_key(secret, DEVICE, lan_key));
    CHECK(ptc_remote_compute_session_proof(lan_key, DEVICE, id, value, client_nonce, proof));
    if (!valid) proof[0] = proof[0] == '0' ? '1' : '0';
    snprintf(body, sizeof(body), "{\"device_id\":\"" DEVICE "\",\"challenge_id\":\"%s\","
        "\"client_nonce\":\"%s\",\"proof\":\"%s\"}", id, client_nonce, proof);
    route("POST", "/api/v1/session", body, NULL, false);
    expect(http, http == 200 ? "\"ok\":true" : (http == 429 ? "\"error_code\":604" : "\"error_code\":601"));
    if (valid) {
        member_string("session_id", session_id, sizeof(session_id));
        CHECK(ptc_remote_derive_session_key(lan_key, session_id, value, client_nonce, session_key));
    }
}

static void signed_get(const char *path)
{
    char http_nonce[17];
    nonce(http_nonce);
    route("GET", path, "", http_nonce, false);
}

static void action_with_hash(const char *id, const char *type, const char *arguments,
    unsigned expected_day, const char *expected_rules, const char *inner_hash, bool same_nonce)
{
    char payload[1024], envelope[1600], signature[65], body_nonce[17], http_nonce[17];
    int written = snprintf(payload, sizeof(payload),
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"created_at\":%" PRId64 ",\"payload\":%s%s%s%s}",
        id, type, test_now(NULL), arguments, inner_hash ? ",\"expected_rules_sha256\":\"" : "",
        inner_hash ? inner_hash : "", inner_hash ? "\"" : "");
    CHECK(written > 0 && (size_t)written < sizeof(payload));
    nonce(body_nonce);
    if (same_nonce) memcpy(http_nonce, body_nonce, sizeof(http_nonce));
    else nonce(http_nonce);
    PtcRemoteEnvelopeMeta meta = {DEVICE, id, test_now(NULL), body_nonce, ++seq,
        (uint16_t)expected_day, expected_rules};
    CHECK(ptc_remote_compute_envelope_signature(session_key, &meta, payload, strlen(payload), signature));
    snprintf(envelope, sizeof(envelope),
        "{\"envelope_version\":1,\"device_id\":\"" DEVICE "\",\"request_id\":\"%s\","
        "\"timestamp\":%" PRId64 ",\"nonce\":\"%s\",\"seq\":%" PRIu64 ",\"expected_day_index\":%u,"
        "\"expected_rules_sha256\":\"%s\",\"payload\":%s,\"signature\":\"%s\"}",
        id, meta.timestamp, body_nonce, meta.seq, expected_day, expected_rules, payload, signature);
    route("POST", "/api/v1/actions", envelope, http_nonce, false);
}

static void action(const char *id, const char *type, const char *arguments,
    unsigned expected_day, const char *expected_rules, bool same_nonce)
{
    action_with_hash(id, type, arguments, expected_day, expected_rules, NULL, same_nonce);
}

static void test_snapshot(char hash[65])
{
    char raw[6145], expected_hash[65], small[13], receipt[PTC_IPC_MAX_RESULT_SIZE + 1u];
    cJSON *json, *activity;
    PtcIpcResultStatus status;
    unsigned i;
    for (i = 0; i < 35; ++i) {
        char line[256];
        snprintf(line, sizeof(line), "{\"version\":1,\"occurred_at\":%u,\"day_index\":2380,"
            "\"action\":\"today_add\",\"minutes\":5,\"effective_minutes\":5,\"pin_hash\":\"hidden\"}", i + 1);
        CHECK(mem.storage.vtable->append_line(&mem.storage, "app/activity/history.jsonl", line));
    }
    CHECK(mem.storage.vtable->read_text(&mem.storage, "app/activity/history.jsonl", raw, sizeof(raw)));
    const char tail[] = "{\"version\":1,\"occurred_at\":998,\"day_index\":2380,\"action\":\"today_add\","
        "\"minutes\":5,\"effective_minutes\":5}";
    CHECK(strlen(raw) + sizeof(tail) <= sizeof(raw));
    strcat(raw, tail);
    seed("app/activity/history.jsonl", raw);
    signed_get("/api/v1/dashboard");
    expect(200, "\"remaining_minutes\":60");
    CHECK(!strstr(response.body, "pin_hash") && !strstr(response.body, "grant_secret") &&
        !strstr(response.body, "remote_secret") && !strstr(response.body, SECRET));
    CHECK(!strstr(response.body, "bedtime_confirmed_environment") &&
        !strstr(response.body, "bedtime_confirmation_version") && !strstr(response.body, "used_nonces"));
    CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", hash));
    CHECK(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", raw, sizeof(raw)));
    CHECK(ptc_remote_sha256_hex((const uint8_t *)raw, strlen(raw), expected_hash));
    CHECK(!strcmp(hash, expected_hash) && strstr(response.body, hash));
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    CHECK(json && cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(json, "setup")) &&
        cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(json, "environment")));
    CHECK(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(json, "recent_events")));
    CHECK(cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(json, "rules_summary"), "daily_buffer_minutes")));
    CHECK(cJSON_IsString(cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(json, "state"), "calendar_day_type")));
    CHECK(cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(json, "rules_summary"), "today")));
    activity = cJSON_GetObjectItemCaseSensitive(json, "activity");
    CHECK(cJSON_GetArraySize(activity) == 30);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(activity, 0), "occurred_at")->valueint == 6);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(activity, 29), "occurred_at")->valueint == 35);
    cJSON_Delete(json);
    CHECK(test_get(NULL, response.request_id, &status, receipt, sizeof(receipt)) && status == PTC_IPC_RESULT_READY);
    CHECK(!ptc_net_build_dashboard_json(&mem.storage, "app", receipt, &api.config, DEVICE, test_now(NULL),
        &api.snapshot, small, sizeof(small)) && !small[0]);
}

static void test_snapshot_usage(void)
{
    const char receipt[] = "{\"status\":\"ok\",\"state\":{\"day_index\":2380}}";
    const char *history = "app/stats/daily-summaries.jsonl";
    const char *current = "app/stats/daily-summaries-current.jsonl";
    char line[PTC_DAILY_SUMMARY_LINE_SIZE];
    PtcDailySummaryRecord sample = {.day_index = DAY, .captured_at = 1, .consumed_available = true,
        .consumed_minutes = 37, .rule_source = "weekly"};
    fixture();
    CHECK(ptc_daily_summary_format_line(line, sizeof(line), &sample));
    CHECK(mem.storage.vtable->append_line(&mem.storage, history, line));
    sample.direct_source = sample.latest_available = true;
    sample.observed_at = 1;
    sample.consumed_minutes = 0;
    sample.day_index = DAY - 2;
    CHECK(ptc_daily_summary_format_line(line, sizeof(line), &sample));
    CHECK(mem.storage.vtable->append_line(&mem.storage, history, line));
    sample.day_index = DAY;
    sample.consumed_minutes = 20;
    sample.total_ns = UINT64_C(1200000000000);
    CHECK(ptc_daily_summary_format_line(line, sizeof(line), &sample));
    CHECK(mem.storage.vtable->append_line(&mem.storage, history, line));
    sample.captured_at = sample.observed_at = 2;
    sample.consumed_minutes = 21;
    sample.total_ns = UINT64_C(1260000000000);
    CHECK(ptc_daily_summary_format_line(line, sizeof(line), &sample));
    CHECK(mem.storage.vtable->append_line(&mem.storage, current, line));
    CHECK(ptc_net_build_dashboard_json(&mem.storage, "app", receipt, &api.config, DEVICE, test_now(NULL),
        &api.snapshot, response.body, sizeof(response.body)));
    cJSON *json = cJSON_ParseWithOpts(response.body, NULL, true);
    const cJSON *usage = cJSON_GetObjectItemCaseSensitive(json, "usage_days");
    const cJSON *direct = cJSON_GetObjectItemCaseSensitive(usage, "direct");
    const cJSON *estimate = cJSON_GetObjectItemCaseSensitive(usage, "estimate");
    CHECK(cJSON_GetArraySize(direct) == 30 && cJSON_GetArraySize(estimate) == 30);
    CHECK(cJSON_IsNumber(cJSON_GetArrayItem(direct, 27)) && cJSON_GetArrayItem(direct, 27)->valueint == 0);
    CHECK(cJSON_IsNull(cJSON_GetArrayItem(direct, 28)) && cJSON_GetArrayItem(direct, 29)->valueint == 21);
    CHECK(cJSON_GetArrayItem(estimate, 29)->valueint == 37 && !strstr(response.body, "total_ns"));
    cJSON_Delete(json);
    seed(current, "broken\n");
    CHECK(ptc_net_build_dashboard_json(&mem.storage, "app", receipt, &api.config, DEVICE, test_now(NULL),
        &api.snapshot, response.body, sizeof(response.body)));
    CHECK(!strstr(response.body, "usage_days") && strstr(response.body, "rules_summary"));
}

static void test_snapshot_activity_capacity(void)
{
    char rules[6145] = "{\"school\":{\"windows\":[0";
    char receipt[PTC_IPC_MAX_RESULT_SIZE + 1u] = "{\"status\":\"ok\",\"state\":{\"large_field\":\"";
    const char receipt_end[] = "\"}}";
    size_t used = strlen(rules);
    while (used + sizeof(",1440]}}") <= sizeof(rules)) {
        memcpy(rules + used, ",1440", sizeof(",1440") - 1u);
        used += sizeof(",1440") - 1u;
    }
    strcpy(rules + used, "]}}");
    used = strlen(receipt);
    memset(receipt + used, 'x', sizeof(receipt) - used - sizeof(receipt_end));
    memcpy(receipt + sizeof(receipt) - sizeof(receipt_end), receipt_end, sizeof(receipt_end));
    fixture();
    seed("app/rules.json", rules);
    for (unsigned i = 0; i < PTC_NET_ACTIVITY_COUNT; ++i) {
        char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
        PtcActivityHistoryRecord record = {0};
        record.occurred_at = INT64_MAX - PTC_NET_ACTIVITY_COUNT + i;
        record.day_index = UINT16_MAX;
        record.minutes = record.effective_minutes = 1440;
        strcpy(record.action, "bedtime_skip_cleared");
        CHECK(ptc_activity_history_format_line(line, sizeof(line), &record));
        CHECK(mem.storage.vtable->append_line(&mem.storage, "app/activity/history.jsonl", line));
    }
    CHECK(sizeof(response.body) == 16384u);
    CHECK(ptc_net_build_dashboard_json(&mem.storage, "app", receipt, &api.config, DEVICE, test_now(NULL),
        &api.snapshot, response.body, sizeof(response.body)));
    cJSON *json = cJSON_ParseWithOpts(response.body, NULL, true);
    CHECK(json && cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(json, "remote")));
    const cJSON *activity = cJSON_GetObjectItemCaseSensitive(json, "activity");
    int count = cJSON_GetArraySize(activity);
    CHECK(count > 0 && (unsigned)count < PTC_NET_ACTIVITY_COUNT);
    const char *line = strstr(response.body, "\"activity\":[");
    CHECK(line);
    line += sizeof("\"activity\":[") - 1u;
    for (int i = 0; i < count; ++i) {
        char time_field[64];
        snprintf(time_field, sizeof(time_field), "{\"version\":1,\"occurred_at\":%" PRId64 ",",
            INT64_MAX - count + i);
        CHECK(strncmp(line, time_field, strlen(time_field)) == 0);
        line = strchr(line, '}');
        CHECK(line);
        ++line;
        if (i + 1 < count) { CHECK(*line == ','); ++line; }
    }
    CHECK(*line == ']');
    cJSON_Delete(json);
}

static void test_api(void)
{
    static const struct { const char *type, *arguments; } forbidden[] = {
        {"complete_setup", "{}"}, {"restore_install_snapshot", "{}"}, {"create_config_backup", "{}"},
        {"restore_config_backup", "{\"groups\":1,\"stage_id\":\"forbidden\",\"sha256\":\""
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}"},
        {"confirm_bedtime_requirements", "{\"official_setting_confirmed\":true,\"overlay_risk_accepted\":true,"
            "\"confirmation_version\":1,\"environment_fingerprint\":\"fixture\"}"},
    };
    char hash[65], http_nonce[17], args[80], headers[640];
    unsigned i, before;
    fixture();
    route("GET", "/api/v1/health", "", NULL, false);
    CHECK(!strcmp(response.body, "{\"ok\":true,\"protocol_version\":1,\"lan_port\":8787,"
        "\"backend_ready\":true,\"quiescing\":false}"));
    route("GET", "/", "", NULL, false);
    expect(503, "web_unavailable");
    seed("app/web/index.html.gz", "test");
    route("GET", "/", "", NULL, false);
    CHECK(response.kind == PTC_NET_STATIC_PAGE && response.status == 200);
    CHECK(ptc_net_response_headers(&response, 4, headers, sizeof(headers)));
    CHECK(strstr(headers, "Content-Encoding: gzip\r\n") && strstr(headers, PTC_NET_CSP) &&
        strstr(headers, "Cache-Control: no-store\r\n") && strstr(headers, "X-Content-Type-Options: nosniff\r\n") &&
        strstr(headers, "X-Frame-Options: DENY\r\n") && strstr(headers, "Referrer-Policy: no-referrer\r\n") &&
        strstr(headers, "Connection: close\r\n"));
    route("GET", "/api/v1/dashboard", "", NULL, false);
    expect(401, "\"error_code\":600");

    for (i = 0; i < 5; ++i) handshake(SECRET, false, i == 4 ? 429 : 401);
    CHECK(response.retry_after == 60);
    route("GET", "/api/v1/challenge", "", NULL, false);
    expect(429, "\"retry_after\":60");
    clock_fake.snapshot.unix_seconds += 60;
    handshake(SECRET, true, 200);
    nonce(http_nonce);
    route("GET", "/api/v1/dashboard", "", http_nonce, true);
    expect(401, "\"error_code\":601");
    route("GET", "/api/v1/dashboard", "", http_nonce, false);
    expect(200, "\"ok\":true");
    route("GET", "/api/v1/dashboard", "", http_nonce, false);
    expect(409, "\"error_code\":603");
    test_snapshot(hash);

    before = accepted;
    action("uses-same-nonce", "add_today_minutes", "{\"minutes\":10}", DAY, "", true);
    expect(409, "\"error_code\":603");
    for (i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); ++i) {
        action(forbidden[i].type, forbidden[i].type, forbidden[i].arguments, DAY, "", false);
        expect(403, "\"error_code\":605");
    }
    action("old-day", "add_today_minutes", "{\"minutes\":10}", DAY - 1, "", false);
    expect(409, "\"error_code\":103");
    action("rule-conflict", "add_today_minutes", "{\"minutes\":10}", DAY,
        "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", false);
    expect(409, "\"error_code\":606");
    mem.fail_read_path_contains = "rules.json";
    action("missing-hash", "add_today_minutes", "{\"minutes\":10}", DAY, hash, false);
    expect(500, "\"error_code\":500");
    mem.fail_read_path_contains = NULL;
    CHECK(before == accepted);

    action("add-1", "add_today_minutes", "{\"minutes\":10}", DAY, hash, false);
    expect(200, "\"status\":\"ready\"");
    expect(200, "\"remaining_minutes\":70");
    before = pctl.apply_target_calls;
    action("add-1", "add_today_minutes", "{\"minutes\":10}", DAY, "", false);
    expect(200, "\"remaining_minutes\":70");
    CHECK(duplicates == 1 && pctl.apply_target_calls == before);
    signed_get("/api/v1/results/add-1");
    expect(200, "\"status\":\"ready\",\"receipt\":");
    signed_get("/api/v1/results/missing");
    expect(404, "not_found");
    signed_get("/api/v1/results/bad/id");
    expect(400, "\"error_code\":101");
    seed("app/results/local.json", "{\"type\":\"create_config_backup\",\"request_id\":\"local\",\"status\":\"ok\"}");
    signed_get("/api/v1/results/local");
    expect(404, "not_found");

    defer_processing = true;
    action("set-1", "set_today_limit", "{\"minutes\":90}", DAY, "", false);
    CHECK(response.kind == PTC_NET_WAIT_ACTION);
    ptc_net_api_poll_result(&api, &response, true);
    expect(202, "\"request_id\":\"set-1\"");
    signed_get("/api/v1/results/set-1");
    expect(202, "\"status\":\"pending\"");
    CHECK(ptc_sysmodule_process_all(&core) == 1);
    signed_get("/api/v1/results/set-1");
    expect(200, "\"remaining_minutes\":90");
    defer_processing = false;
    action("unlimited-1", "disable_today_limit", "{}", DAY, "", false);
    expect(200, "\"unrestricted_today\":1");
    action("restore-1", "restore_today_policy", "{}", DAY, "", false);
    expect(200, "\"remaining_minutes\":60");

    seed("app/flags/disable.flag", "manual-protection\n");
    action("disabled-add", "add_today_minutes", "{\"minutes\":10}", DAY, "", false);
    expect(200, "\"code\":300,\"reason\":\"disabled\"");
    signed_get("/api/v1/dashboard");
    expect(200, "\"disable_flag_present\":true");
    snprintf(args, sizeof(args), "{\"window_instance_id\":%" PRIu64 "}", ptc_bedtime_window_instance_id(DAY, 1260));
    action("skip-1", "skip_bedtime", args, DAY, "", false);
    expect(200, "\"type\":\"skip_bedtime\",\"status\":\"ok\"");
    action("waive-1", "waive_dock_policy_today", "{\"expected_day_index\":2380}", DAY, "", false);
    expect(200, "\"type\":\"waive_dock_policy_today\",\"status\":\"ok\"");

    quiescing = true;
    signed_get("/api/v1/dashboard");
    expect(503, "\"error_code\":607");
    action("maintenance", "add_today_minutes", "{\"minutes\":10}", DAY, "", false);
    expect(503, "\"error_code\":607");
    route("GET", "/api/v1/health", "", NULL, false);
    expect(200, "\"quiescing\":true");
    quiescing = false;
    signed_get("/api/v1/dashboard");
    expect(200, "\"ok\":true");

    seed("app/remote.json", CONFIG("2"));
    CHECK(ptc_net_api_sync_config(&api) & PTC_NET_CONFIG_REVOKED);
    signed_get("/api/v1/dashboard");
    expect(401, "\"error_code\":600");
    handshake(SECRET, true, 200);
    seed("app/credentials.json", "{\"version\":1,\"remote_secret\":\"" ROTATED_SECRET "\"}");
    CHECK(ptc_net_api_sync_config(&api) & PTC_NET_CONFIG_REVOKED);
    signed_get("/api/v1/dashboard");
    expect(401, "\"error_code\":600");
    handshake(ROTATED_SECRET, true, 200);
    seed("app/remote.json", "{\"version\":1,\"lan_enabled\":true,\"lan_port\":9000,\"key_epoch\":2}");
    CHECK(ptc_net_api_sync_config(&api) == PTC_NET_CONFIG_REBIND);
    signed_get("/api/v1/dashboard");
    expect(200, "\"lan_port\":9000");
    seed("app/credentials.json", "{\"version\":1,\"remote_secret\":\"bad\"}");
    CHECK(ptc_net_api_sync_config(&api) == (PTC_NET_CONFIG_REVOKED | PTC_NET_CONFIG_UNAVAILABLE));
    CHECK(!api.identity_ready && !api.identity.secret_sha256[0]);
}

static void test_signed_rule_edits(void)
{
#define BEDTIME_DAY "{\"enabled\":false,\"start_minute\":1320,\"end_minute\":420}"
    static const struct { const char *type, *arguments, *saved; } edits[] = {
        {"set_weekly_template", "{\"days\":" WEEK("65") "}", "\"minutes\":65"},
        {"set_autonomy_policy", "{\"daily_buffer_minutes\":10}", "\"daily_buffer_minutes\":10"},
        {"set_holiday_policy", "{\"enabled\":true,\"holiday_rule\":{\"mode\":\"limit\",\"minutes\":90},"
            "\"makeup_workday_rule\":{\"mode\":\"limit\",\"minutes\":45}}", "\"holiday_minutes\":90"},
        {"set_scheduled_override", "{\"enabled\":true,\"start_day_index\":2381,\"end_day_index\":2382,"
            "\"rule\":{\"mode\":\"limit\",\"minutes\":95}}", "\"scheduled_override_minutes\":95"},
        {"set_eye_care_policy", "{\"enabled\":false,\"play_minutes\":35,\"rest_minutes\":5}", "\"eye_care_play_minutes\":35"},
        {"set_bedtime_policy", "{\"bedtime_enabled\":false,\"bedtime_days\":[" BEDTIME_DAY "," BEDTIME_DAY ","
            BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "],"
            "\"bedtime_calendar_enabled\":false,\"bedtime_holiday_mode\":\"inherit\","
            "\"bedtime_makeup_mode\":\"inherit\",\"bedtime_scheduled_present\":false,\"activation\":\"next_window\"}",
            "\"bedtime_enabled\":false"},
        {"set_school_policy", "{\"school\":{\"enabled\":false,\"pause_on_holidays\":true,"
            "\"days\":[[],[],[],[],[],[],[]],\"date\":{\"mode\":0,\"start\":0,\"end\":0,\"windows\":[]}}}",
            "\"pause_on_holidays\":true"},
        {"set_dock_policy", "{\"force_docked\":false,\"undocked_limit_enabled\":false,\"undocked_daily_minutes\":50}",
            "\"undocked_daily_minutes\":50"},
    };
#undef BEDTIME_DAY
    char hash[65], old_hash[65], raw[6145];
    fixture();
    handshake(SECRET, true, 200);
    CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", old_hash));
    action("missing-inner-cas", edits[0].type, edits[0].arguments, DAY, old_hash, false);
    expect(400, "\"error_code\":101");
    action_with_hash("empty-inner-cas", edits[0].type, edits[0].arguments, DAY, old_hash, "", false);
    expect(400, "\"error_code\":101");
    action_with_hash("empty-envelope-cas", edits[0].type, edits[0].arguments, DAY, "", old_hash, false);
    expect(400, "\"error_code\":101");
    CHECK(accepted == 0);

    for (size_t i = 0; i < sizeof(edits) / sizeof(edits[0]); ++i) {
        CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", hash));
        action_with_hash(edits[i].type, edits[i].type, edits[i].arguments, DAY, hash, hash, false);
        expect(200, "\"status\":\"ok\"");
        CHECK(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", raw, sizeof(raw)));
        CHECK(strstr(raw, edits[i].saved));
    }
    unsigned before = accepted;
    action_with_hash("stale-rule-cas", edits[1].type, edits[1].arguments, DAY, old_hash, old_hash, false);
    expect(409, "\"error_code\":606");
    CHECK(accepted == before);

    /* The NRO request is already queued when LAN validates the same snapshot. */
    CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", hash));
    seed("app/inbox/pending/nro-first.json", "{\"version\":1,\"request_id\":\"nro-first\","
        "\"type\":\"set_autonomy_policy\",\"created_at\":1,\"payload\":{\"daily_buffer_minutes\":15}}");
    defer_processing = true;
    action_with_hash("lan-second", edits[1].type, edits[1].arguments, DAY, hash, hash, false);
    CHECK(response.kind == PTC_NET_WAIT_ACTION && accepted == before + 1u);
    ptc_net_api_poll_result(&api, &response, true);
    expect(202, "\"status\":\"pending\"");
    CHECK(ptc_sysmodule_process_all(&core) == 2);
    CHECK(mem.storage.vtable->read_text(&mem.storage, "app/results/nro-first.json", raw, sizeof(raw)));
    CHECK(strstr(raw, "\"status\":\"ok\""));
    signed_get("/api/v1/results/lan-second");
    expect(200, "\"code\":606,\"reason\":\"remote_rules_conflict\"");
    CHECK(mem.storage.vtable->read_text(&mem.storage, "app/rules.json", raw, sizeof(raw)));
    CHECK(strstr(raw, "\"daily_buffer_minutes\":15"));
}

static uint8_t web_data[PTC_NET_IO_SIZE * 2u + 31u];
static size_t web_offset;
static unsigned web_closes, web_reads;

static void *web_open(void *ctx, uint64_t *length)
{
    (void)ctx;
    web_offset = 0;
    *length = sizeof(web_data);
    return web_data;
}

static size_t web_read(void *ctx, void *stream, void *out, size_t size)
{
    (void)ctx;
    CHECK(stream == web_data && size <= PTC_NET_IO_SIZE && size <= sizeof(web_data) - web_offset);
    memcpy(out, web_data + web_offset, size);
    web_offset += size;
    ++web_reads;
    return size;
}

static void web_close(void *ctx, void *stream)
{
    (void)ctx;
    CHECK(stream == web_data);
    ++web_closes;
}

static void test_pool(void)
{
    static const PtcNetPageOps pages = {web_open, web_read, web_close};
    static const char get[] = "GET / HTTP/1.1\r\n\r\n";
    static const char head[] = "HEAD /index.html HTTP/1.1\r\n\r\n";
    const void *bytes;
    unsigned i;
    size_t length, sent = 0;
    fixture();
    ptc_net_pool_init(&pool, &api, &pages, NULL);
    for (i = 0; i < PTC_NET_MAX_CONNECTIONS; ++i) CHECK(ptc_net_pool_accept(&pool, 0) == (int)i);
    CHECK(ptc_net_pool_accept(&pool, 0) == -1);
    ptc_net_pool_input(&pool, 0, get, 1, 0);
    ptc_net_pool_eof(&pool, 0);
    CHECK(ptc_net_pool_accept(&pool, 0) == 0);
    ptc_net_pool_tick(&pool, 0, PTC_NET_CONNECTION_TIMEOUT_NS - 1);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_READ);
    ptc_net_pool_tick(&pool, 0, PTC_NET_CONNECTION_TIMEOUT_NS);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_FREE);
    for (i = 0; i < sizeof(web_data); ++i) web_data[i] = (uint8_t)i;
    seed("app/web/index.html.gz", "present");
    CHECK(ptc_net_pool_accept(&pool, 0) == 0);
    ptc_net_pool_input(&pool, 0, get, sizeof(get) - 1, 1);
    ptc_net_pool_eof(&pool, 0);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_WRITE);
    length = ptc_net_pool_output(&pool, 0, &bytes);
    CHECK(length && strstr(bytes, "Content-Length: 8223\r\n"));
    ptc_net_pool_sent(&pool, 0, length - 1);
    CHECK(ptc_net_pool_output(&pool, 0, &bytes) == 1);
    ptc_net_pool_sent(&pool, 0, 1);
    while ((length = ptc_net_pool_output(&pool, 0, &bytes))) {
        size_t count = length > 997 ? 997 : length;
        CHECK(count <= sizeof(web_data) - sent && !memcmp(bytes, web_data + sent, count));
        ptc_net_pool_sent(&pool, 0, count);
        sent += count;
    }
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_FREE && sent == sizeof(web_data));
    CHECK(web_reads == 3 && web_closes == 1);
    CHECK(ptc_net_pool_accept(&pool, 0) == 0);
    ptc_net_pool_input(&pool, 0, head, sizeof(head) - 1, 0);
    length = ptc_net_pool_output(&pool, 0, &bytes);
    CHECK(length && strstr(bytes, "Content-Length: 8223\r\n"));
    ptc_net_pool_sent(&pool, 0, length);
    CHECK(ptc_net_pool_output(&pool, 0, &bytes) == 0 && web_reads == 3 && web_closes == 2);
    CHECK(ptc_net_pool_accept(&pool, 0) == 0);
    ptc_net_pool_input(&pool, 0, get, sizeof(get) - 1, 0);
    ptc_net_pool_tick(&pool, 0, PTC_NET_CONNECTION_TIMEOUT_NS);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_FREE && web_closes == 3);
}

static void test_recovery(void)
{
    static const int delays[] = {1, 2, 5, 15, 15};
    static const int64_t sec = INT64_C(1000000000);
    const uint32_t ip = UINT32_C(0x01020304), changed = UINT32_C(0x01020305);
    PtcNetRecovery r = {0};
    int64_t now = 0;
    unsigned i;
    CHECK(ptc_net_recovery_tick(&r, now, sec, false) == PTC_NET_CHECK_NETWORK);
    CHECK(ptc_net_recovery_sample(&r, now, true, 0, false) == PTC_NET_NO_ACTION);
    CHECK(ptc_net_recovery_sample(&r, now, true, ip, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    ptc_net_recovery_bound(&r);
    now += sec;
    CHECK(ptc_net_recovery_tick(&r, now, sec, false) == PTC_NET_NO_ACTION);
    now += 4 * sec;
    CHECK(ptc_net_recovery_tick(&r, now, sec, false) == PTC_NET_CHECK_NETWORK && r.wake_detected);
    CHECK(ptc_net_recovery_sample(&r, now, true, ip, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    ptc_net_recovery_bound(&r);
    CHECK(ptc_net_recovery_sample(&r, now, false, ip, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    CHECK(r.state == PTC_NET_WAITING_NETWORK && !r.ipv4_be);
    CHECK(ptc_net_recovery_sample(&r, now, true, ip, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    ptc_net_recovery_bound(&r);
    CHECK(ptc_net_recovery_sample(&r, now, true, changed, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    for (i = 0; i < sizeof(delays) / sizeof(delays[0]); ++i) {
        CHECK(ptc_net_recovery_socket_error(&r, now) == PTC_NET_CLOSE_ALL);
        now += delays[i] * sec;
        CHECK(r.state == PTC_NET_BACKOFF && r.retry_at_ns == now);
        CHECK(ptc_net_recovery_sample(&r, now - 1, true, changed, false) == PTC_NET_NO_ACTION);
        CHECK(ptc_net_recovery_tick(&r, now, sec, false) == PTC_NET_CHECK_NETWORK);
        CHECK(ptc_net_recovery_sample(&r, now, true, changed, false) == PTC_NET_CLOSE_ALL_AND_REBIND);
    }
    ptc_net_recovery_bound(&r);
    CHECK(r.failures == 0 && r.state == PTC_NET_LISTENING);
    CHECK(ptc_net_recovery_tick(&r, now, sec, true) == PTC_NET_STOP_GRACEFULLY);
    CHECK(r.state == PTC_NET_STOPPED);
}

static void seed_pin_auth_file(const char *pin, const char *salt_hex, int64_t cooldown_until, char out_json[512])
{
    uint8_t salt[16];
    char pin_hash[65];
    for (unsigned i = 0; i < 16u; ++i) {
        unsigned byte = 0;
        CHECK(sscanf(salt_hex + i * 2u, "%2x", &byte) == 1);
        salt[i] = (uint8_t)byte;
    }
    CHECK(ptc_remote_compute_pin_hash(pin, salt, pin_hash));
    snprintf(out_json, 512,
        "{\"version\":1,\"pin_hash\":\"%s\",\"pin_salt\":\"%s\",\"hash\":\"hmac-sha256\","
        "\"updated_at\":1,\"failed_attempts\":0,\"cooldown_until\":%" PRId64 "}\n",
        pin_hash, salt_hex, cooldown_until);
    seed("app/auth.json", out_json);
}

static void decode_key_hex(const char *hex, uint8_t out[32])
{
    for (unsigned i = 0; i < 32u; ++i) {
        unsigned byte = 0;
        CHECK(sscanf(hex + i * 2u, "%2x", &byte) == 1);
        out[i] = (uint8_t)byte;
    }
}

static void test_pin_login(void)
{
    char auth_initial[512], auth_after[512], headers[640], hash[65];
    char pin_sid[33], key_hex[65], paired_sid[33];
    uint8_t pin_key[32], paired_key[32];
    unsigned changed;
    fixture();
    route("POST", "/api/v1/pin-session", "{\"pin\":\"1234\"}", NULL, false);
    expect(503, "pin_login_unavailable");

    seed_pin_auth_file("4321", "00112233445566778899aabbccddeeff", 0, auth_initial);
    CHECK(ptc_net_api_sync_config(&api) == PTC_NET_CONFIG_PIN_REVOKED);
    route("GET", "/api/v1/pin-session", "", NULL, false);
    expect(405, "\"error_code\":101");
    CHECK(ptc_net_response_headers(&response, strlen(response.body), headers, sizeof(headers)));
    CHECK(strstr(headers, "Allow: POST\r\n"));

    route("POST", "/api/v1/pin-session", "{\"pin\":\"110\"}", NULL, false);
    expect(400, "\"error_code\":101");
    route("POST", "/api/v1/pin-session", "{\"pin\":\"4321\",\"extra\":1}", NULL, false);
    expect(400, "\"error_code\":101");
    for (unsigned i = 0; i < 3u; ++i) {
        route("POST", "/api/v1/pin-session", "{\"pin\":\"9999\"}", NULL, false);
        expect(i == 2u ? 429u : 401u, i == 2u ? "\"error_code\":604" : "\"error_code\":601");
    }
    CHECK(response.retry_after == 60);
    CHECK(mem.storage.vtable->read_text(&mem.storage, "app/auth.json", auth_after, sizeof(auth_after)));
    CHECK(strcmp(auth_initial, auth_after) == 0);

    clock_fake.snapshot.unix_seconds += 60;
    seed_pin_auth_file("4321", "00112233445566778899aabbccddeeff",
        clock_fake.snapshot.unix_seconds + 45, auth_after);
    route("POST", "/api/v1/pin-session", "{\"pin\":\"4321\"}", NULL, false);
    expect(429, "\"retry_after\":45");

    clock_fake.snapshot.unix_seconds += 45;
    route("POST", "/api/v1/pin-session", "{\"pin\":\"4321\"}", NULL, false);
    expect(200, "\"device_id\":\"" DEVICE "\"");
    CHECK(!strstr(response.body, "remote_secret") && !strstr(response.body, "grant_secret") &&
        !strstr(response.body, "pin_hash") && !strstr(response.body, "pin_salt"));
    member_string("session_id", pin_sid, sizeof(pin_sid));
    member_string("session_key", key_hex, sizeof(key_hex));
    decode_key_hex(key_hex, pin_key);

    handshake(SECRET, true, 200);
    memcpy(paired_sid, session_id, sizeof(paired_sid));
    memcpy(paired_key, session_key, sizeof(paired_key));

    memcpy(session_id, pin_sid, sizeof(session_id));
    memcpy(session_key, pin_key, sizeof(session_key));
    seq = 0;
    signed_get("/api/v1/dashboard");
    expect(200, "\"ok\":true");
    CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", hash));
    action("pin-add", "add_today_minutes", "{\"minutes\":15}", DAY, hash, false);
    expect(200, "\"remaining_minutes\":75");
    CHECK(ptc_net_compute_rules_sha256(&mem.storage, "app", hash));
    action_with_hash("pin-rule", "set_autonomy_policy", "{\"daily_buffer_minutes\":10}", DAY, hash, hash, false);
    expect(200, "\"status\":\"ok\"");

    seed_pin_auth_file("246801", "ffeeddccbbaa99887766554433221100", 0, auth_after);
    changed = ptc_net_api_sync_config(&api);
    CHECK((changed & PTC_NET_CONFIG_PIN_REVOKED) && !(changed & PTC_NET_CONFIG_REVOKED));
    signed_get("/api/v1/dashboard");
    expect(401, "\"error_code\":600");

    memcpy(session_id, paired_sid, sizeof(session_id));
    memcpy(session_key, paired_key, sizeof(session_key));
    signed_get("/api/v1/dashboard");
    expect(200, "\"ok\":true");

    route("POST", "/api/v1/pin-session", "{\"pin\":\"246801\"}", NULL, false);
    expect(200, "\"session_id\":");
}

static void test_usage_timeline_api(void)
{
    fixture();
    /* 未鉴权 401，错误方法 405 */
    route("GET", "/api/v1/usage-timeline", "", NULL, false);
    expect(401, "\"error_code\":600");
    route("POST", "/api/v1/usage-timeline", "{}", NULL, false);
    expect(405, "\"error_code\":101");

    handshake(SECRET, true, 200);
    seed("app/stats/daily-timeline.jsonl",
        "{\"version\":1,\"day_index\":2379,\"total_s\":1800,\"unattributed_s\":120,"
        "\"captured_at\":1000,\"updated_at\":1000,\"slots\":[[20,600],[21,1080]]}\n"
        "not-valid-json\n");
    seed("app/stats/daily-timeline-current.jsonl",
        "{\"version\":1,\"day_index\":2380,\"total_s\":960,\"unattributed_s\":60,"
        "\"captured_at\":2000,\"updated_at\":2000,\"slots\":[[32,900]]}\n");
    signed_get("/api/v1/usage-timeline");
    expect(200, "\"slot_minutes\":30");
    CHECK(strstr(response.body, "\"day_index\":2380") != NULL);
    CHECK(strstr(response.body, "[32,900]") != NULL);
    CHECK(strstr(response.body, "\"day_index\":2379") != NULL);
    CHECK(strstr(response.body, "[21,1080]") != NULL);
}

static void test_extended_lan_apis(void)
{
    char issued_first[16384];
    char code_a[16] = "";
    cJSON *json, *arr, *codes;
    fixture();

    /* Auth and method gates on new read-only endpoints */
    route("GET", "/api/v1/redemptions", "", NULL, false);
    expect(401, "\"error_code\":600");
    route("GET", "/api/v1/redemptions?", "", NULL, false);
    expect(401, "\"error_code\":600");
    route("GET", "/api/v1/activity", "", NULL, false);
    expect(401, "\"error_code\":600");
    route("GET", "/api/v1/calendars", "", NULL, false);
    expect(401, "\"error_code\":600");
    route("POST", "/api/v1/redemptions", "{}", NULL, false);
    expect(405, "\"error_code\":101");
    route("GET", "/?", "", NULL, false);
    expect(404, "not_found");

    handshake(SECRET, true, 200);
    seed("app/ledger/redemption-history.jsonl",
        "{\"version\":1,\"redeemed_at\":1783526000,\"day_index\":2380,\"token_version\":2,"
        "\"grant_minutes\":30,\"effective_add_minutes\":30,\"remaining_after_available\":true,"
        "\"remaining_after_minutes\":90}\n"
        "{\"version\":1,\"redeemed_at\":1783526100,\"day_index\":2380,\"token_version\":3,"
        "\"grant_minutes\":20,\"effective_add_minutes\":20,\"remaining_after_available\":true,"
        "\"remaining_after_minutes\":110,\"passcode_id\":1,\"passcode_label\":\"Kid\"}\n");
    seed("app/issued_nonces.json", "{\"version\":2,\"days\":{\"2380\":[1,2,3]}}");

    signed_get("/api/v1/redemptions");
    expect(200, "\"max_daily_nonces\":512");
    CHECK(strstr(response.body, "\"issued_today_count\":3") != NULL);
    CHECK(!strstr(response.body, ROTATED_SECRET) && !strstr(response.body, SECRET));
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    arr = cJSON_GetObjectItemCaseSensitive(json, "redemptions");
    CHECK(cJSON_GetArraySize(arr) == 2 &&
        cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(arr, 0), "redeemed_at")->valuedouble == 1783526100.0);
    cJSON_Delete(json);
    signed_get("/api/v1/redemptions?limit=1");
    expect(200, "\"token_version\":3");
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(json, "redemptions")) == 1);
    cJSON_Delete(json);
    signed_get("/api/v1/redemptions?");
    expect(400, "\"error_code\":101");
    signed_get("/api/v1/redemptions?limit=0");
    expect(400, "\"error_code\":101");

    for (unsigned i = 0; i < 15u; ++i) {
        char line[256];
        snprintf(line, sizeof(line), "{\"version\":1,\"occurred_at\":%u,\"day_index\":2380,"
            "\"action\":\"today_add\",\"minutes\":5,\"effective_minutes\":5,\"grant_secret\":\"hidden\"}", i + 1u);
        CHECK(mem.storage.vtable->append_line(&mem.storage, "app/activity/history.jsonl", line));
    }
    signed_get("/api/v1/activity?limit=10&offset=0");
    expect(200, "\"has_more\":true");
    CHECK(!strstr(response.body, "grant_secret"));
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(json, "activity")) == 10);
    cJSON_Delete(json);
    signed_get("/api/v1/activity?limit=10&offset=10");
    expect(200, "\"has_more\":false");
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(json, "activity")) == 5);
    cJSON_Delete(json);
    signed_get("/api/v1/activity?limit=101");
    expect(400, "\"error_code\":101");
    signed_get("/api/v1/activity?offset=501");
    expect(400, "\"error_code\":101");

    signed_get("/api/v1/calendars");
    expect(200, "\"active_option_id\":\"builtin-cn\"");
    signed_get("/api/v1/calendars?year=2027");
    expect(200, "\"year\":2027");
    signed_get("/api/v1/calendars?year=2019");
    expect(400, "\"error_code\":101");

    /* issue_offline_code through LAN actions + idempotent retry + zero secret exposure */
    action("lan-issue-1", "issue_offline_code", "{\"day_index\":2380,\"minutes\":30,\"count\":2}", DAY, "", false);
    expect(200, "\"type\":\"issue_offline_code\"");
    CHECK(!strstr(response.body, ROTATED_SECRET) && !strstr(response.body, SECRET));
    snprintf(issued_first, sizeof(issued_first), "%s", response.body);
    json = cJSON_ParseWithOpts(response.body, NULL, true);
    codes = cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json, "receipt"), "issued"), "codes");
    CHECK(cJSON_IsArray(codes) && cJSON_GetArraySize(codes) == 2);
    snprintf(code_a, sizeof(code_a), "%s", cJSON_GetStringValue(cJSON_GetArrayItem(codes, 0)));
    CHECK(strlen(code_a) == 8u);
    cJSON_Delete(json);

    action("lan-issue-1", "issue_offline_code", "{\"day_index\":2380,\"minutes\":30,\"count\":2}", DAY, "", false);
    expect(200, code_a);
    CHECK(strcmp(response.body, issued_first) == 0);
}

static void drain_pool_response(unsigned slot, char *out, size_t out_cap, size_t *out_len)
{
    const void *bytes;
    size_t length, total = 0;
    while ((length = ptc_net_pool_output(&pool, slot, &bytes))) {
        CHECK(total + length < out_cap);
        memcpy(out + total, bytes, length);
        total += length;
        ptc_net_pool_sent(&pool, slot, length);
    }
    out[total] = '\0';
    *out_len = total;
}

static size_t format_signed_pool_get(const char *path, char *out, size_t out_cap)
{
    char http_nonce[17], signature[65];
    int length;
    nonce(http_nonce);
    CHECK(ptc_remote_compute_http_signature(session_key, "GET", path, test_now(NULL), http_nonce,
        (const uint8_t *)"", 0, signature));
    length = snprintf(out, out_cap,
        "GET %s HTTP/1.1\r\n"
        "X-PlayWise-Session: %s\r\nX-PlayWise-Timestamp: %" PRId64 "\r\n"
        "X-PlayWise-Nonce: %s\r\nX-PlayWise-Signature: %s\r\n\r\n",
        path, session_id, test_now(NULL), http_nonce, signature);
    CHECK(length > 0 && (size_t)length < out_cap);
    return (size_t)length;
}

static void test_pool_shared_response_buffers(void)
{
    static const PtcNetPageOps pages = {web_open, web_read, web_close};
    static const char health_req[] = "GET /api/v1/health HTTP/1.1\r\n\r\n";
    static char req_large[1024], req_dash[1024];
    static char wire0[2048], wire1[PTC_NET_RESPONSE_SIZE + 1024u], wire2[PTC_NET_RESPONSE_SIZE + 1024u];
    const char *body1, *body0, *body2;
    size_t len_req, len0, len1, len2;
    unsigned i;

    CHECK(sizeof(PtcNetConnectionPool) <= 65536u);

    fixture();
    handshake(SECRET, true, 200);
    for (i = 0; i < 100u; ++i) {
        char line[256];
        snprintf(line, sizeof(line),
            "{\"version\":1,\"occurred_at\":%u,\"day_index\":2380,"
            "\"action\":\"today_add\",\"minutes\":30,\"effective_minutes\":30,"
            "\"label\":\"Kid%02uLongLabelText12\"}",
            1783526000u + i, i);
        CHECK(mem.storage.vtable->append_line(&mem.storage, "app/activity/history.jsonl", line));
    }

    ptc_net_pool_init(&pool, &api, &pages, NULL);

    /* Slot 0: small JSON response uses inline_body without heap allocation. */
    CHECK(ptc_net_pool_accept(&pool, 0) == 0);
    ptc_net_pool_input(&pool, 0, health_req, sizeof(health_req) - 1u, 1);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_WRITE);
    CHECK(pool.slots[0].heap_body == NULL && pool.slots[0].body_length > 0);
    CHECK(pool.slots[0].body_length <= sizeof(pool.slots[0].inline_body));

    /* Slot 1: large signed activity response spills cleanly to heap_body. */
    len_req = format_signed_pool_get("/api/v1/activity?limit=100&offset=0", req_large, sizeof(req_large));
    CHECK(ptc_net_pool_accept(&pool, 0) == 1);
    ptc_net_pool_input(&pool, 1, req_large, len_req, 2);
    CHECK(pool.slots[1].phase == PTC_NET_CONNECTION_WRITE);
    CHECK(pool.slots[1].body_length > sizeof(pool.slots[1].inline_body));
    CHECK(pool.slots[1].heap_body != NULL);

    /* Slot 2: deferred dashboard enters WAIT, then polls to WRITE without clobbering slots 0/1. */
    defer_processing = true;
    len_req = format_signed_pool_get("/api/v1/dashboard", req_dash, sizeof(req_dash));
    CHECK(ptc_net_pool_accept(&pool, 0) == 2);
    ptc_net_pool_input(&pool, 2, req_dash, len_req, 3);
    CHECK(pool.slots[2].phase == PTC_NET_CONNECTION_WAIT);
    defer_processing = false;
    CHECK(ptc_sysmodule_process_all(&core) == 1);
    ptc_net_pool_tick(&pool, 2, INT64_C(200000000));
    CHECK(pool.slots[2].phase == PTC_NET_CONNECTION_WRITE);

    /* Verify all three concurrent outputs stay intact and properly freed on close. */
    drain_pool_response(0, wire0, sizeof(wire0), &len0);
    drain_pool_response(1, wire1, sizeof(wire1), &len1);
    drain_pool_response(2, wire2, sizeof(wire2), &len2);
    CHECK(len0 > 0 && len1 > 0 && len2 > 0);
    CHECK(pool.slots[0].phase == PTC_NET_CONNECTION_FREE && pool.slots[0].heap_body == NULL);
    CHECK(pool.slots[1].phase == PTC_NET_CONNECTION_FREE && pool.slots[1].heap_body == NULL);
    CHECK(pool.slots[2].phase == PTC_NET_CONNECTION_FREE && pool.slots[2].heap_body == NULL);

    body0 = strstr(wire0, "\r\n\r\n");
    body1 = strstr(wire1, "\r\n\r\n");
    body2 = strstr(wire2, "\r\n\r\n");
    CHECK(body0 && strstr(wire0, "HTTP/1.1 200 OK") && strstr(body0 + 4, "\"backend_ready\":true"));
    CHECK(body1 && strstr(wire1, "HTTP/1.1 200 OK") && strstr(body1 + 4, "\"activity\":[") &&
        strstr(body1 + 4, "Kid99LongLabelText12") && strlen(body1 + 4) > sizeof(pool.slots[1].inline_body));
    CHECK(body2 && strstr(wire2, "HTTP/1.1 200 OK") && strstr(body2 + 4, "\"device_id\":\"" DEVICE "\""));
}

int main(void)
{
    test_parser();
    test_config();
    test_api();
    test_snapshot_usage();
    test_usage_timeline_api();
    test_extended_lan_apis();
    test_snapshot_activity_capacity();
    test_signed_rule_edits();
    test_pool();
    test_pool_shared_response_buffers();
    test_recovery();
    test_pin_login();
    puts("net companion tests passed");
    return 0;
}
