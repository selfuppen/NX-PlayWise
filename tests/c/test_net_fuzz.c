#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_companion/http_parser.h"
#include "net_companion/lan_api.h"
#include "net_companion/snapshot_reader.h"
#include "platform/host/mem_storage.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define DEVICE "kid-switch"
#define NOW INT64_C(1796780000)
#define SECRET "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define RULES_HASH "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define PAYLOAD "{\"version\":1,\"request_id\":\"req-1\",\"type\":\"status\",\"created_at\":1,\"payload\":{}}"
#define RECEIPT_FIELDS "{\"request_id\":\"req-1\",\"type\":\"status\",\"status\":\"ok\""
#define CANARY 0xa5

static const char *suite;
static unsigned iteration;
static uint64_t seed;
static PtcMemStorage storage;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s iteration %u line %d: %s\n", suite, iteration, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static uint64_t next_random(void)
{
    seed ^= seed >> 12;
    seed ^= seed << 25;
    seed ^= seed >> 27;
    return seed * UINT64_C(2685821657736338717);
}

static size_t pick(size_t count)
{
    return (size_t)(next_random() % count);
}

static void random_bytes(void *out, size_t size)
{
    unsigned char *bytes = out;
    size_t i;
    for (i = 0; i < size; ++i) bytes[i] = (unsigned char)next_random();
}

static void flip_byte(void *data, size_t size)
{
    unsigned char *bytes = data;
    size_t index = pick(size);
    unsigned char mask = (unsigned char)(1u << pick(8));
    bytes[index] ^= mask;
}

static void canary(const void *memory, size_t size)
{
    const unsigned char *bytes = memory;
    size_t i;
    for (i = 0; i < size; ++i) CHECK(bytes[i] == CANARY);
}

static bool known_http_state(PtcNetHttpParseResult result)
{
    switch (result) {
    case PTC_NET_HTTP_NEED_MORE:
    case PTC_NET_HTTP_COMPLETE:
    case PTC_NET_HTTP_ERROR_BAD_REQUEST:
    case PTC_NET_HTTP_ERROR_METHOD_NOT_ALLOWED:
    case PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE:
    case PTC_NET_HTTP_ERROR_HEADERS_TOO_LARGE:
        return true;
    }
    return false;
}

static void fuzz_http(void)
{
    static const char *const methods[] = {"GET", "POST", "HEAD"};
    static const char controls[] = {'\0', '\r', '\n'};
    struct {
        unsigned char prefix[16];
        PtcNetHttpParser parser;
        unsigned char suffix[16];
    } guarded;
    char wire[PTC_NET_HTTP_MAX_HEADER_BYTES + PTC_NET_HTTP_MAX_BODY_BYTES + 2u];
    suite = "HTTP";
    seed = UINT64_C(0xde6f53f852abc91b);
    for (iteration = 0; iteration < 2400; ++iteration) {
        unsigned kind = iteration % 12u;
        const char *method = methods[(iteration / 12u) % COUNT(methods)];
        const char *path = "/api/v1/health";
        const char *extra = "";
        size_t body = strcmp(method, "POST") == 0 ? 2u : 0u;
        size_t used, offset;
        int printed;
        PtcNetHttpParseResult expected = PTC_NET_HTTP_COMPLETE;
        bool exact = true;
        PtcNetHttpParseResult result = PTC_NET_HTTP_NEED_MORE;

        if (kind == 5) {
            extra = "content-length: 0\r\n";
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
        } else if (kind == 6) {
            extra = "tRaNsFeR-EnCoDiNg: chunked\r\n";
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
        } else if (kind == 7) {
            static const char *const paths[] = {"/x/../private", "/%2e%2E/private", "/x%00"};
            path = paths[(iteration / 12u) % COUNT(paths)];
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
        } else if (kind == 8) {
            method = (iteration / 12u) % 2u ? "PUT" : "get";
            expected = PTC_NET_HTTP_ERROR_METHOD_NOT_ALLOWED;
        } else if (kind == 10) {
            method = "POST";
            body = 6143u + (iteration / 12u) % 3u;
            if (body > 6144u) expected = PTC_NET_HTTP_ERROR_PAYLOAD_TOO_LARGE;
        } else if (kind == 11) {
            method = "POST";
            body = 2;
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
        }

        if (kind == 9) {
            const char prefix[] = "GET / HTTP/1.1\r\nX-Pad: ";
            used = 4095u + (iteration / 12u) % 3u;
            memcpy(wire, prefix, sizeof(prefix) - 1u);
            memset(wire + sizeof(prefix) - 1u, 'z', used - (sizeof(prefix) - 1u) - 4u);
            memcpy(wire + used - 4u, "\r\n\r\n", 4);
            if (used > 4096u) expected = PTC_NET_HTTP_ERROR_HEADERS_TOO_LARGE;
        } else {
            printed = snprintf(wire, sizeof(wire), "%s %s HTTP/1.1\r\n"
                "Content-Length: %zu\r\nX-Test: valid\r\n%s\r\n", method, path, body, extra);
            CHECK(printed > 0 && (size_t)printed + body < sizeof(wire));
            used = (size_t)printed + body;
            if (body == 2) memcpy(wire + printed, "{}", body);
            else memset(wire + printed, 'x', body);
        }
        switch (kind) {
        case 0:
            used = 1u + pick(512);
            random_bytes(wire, used);
            exact = false;
            break;
        case 1:
            flip_byte(wire, used);
            exact = false;
            break;
        case 2:
            used = pick(used);
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
            break;
        case 3: {
            size_t at = pick(strlen(method));
            memmove(wire + at + 1u, wire + at, used - at);
            wire[at] = controls[(iteration / 12u) % COUNT(controls)];
            ++used;
            expected = PTC_NET_HTTP_ERROR_BAD_REQUEST;
            break;
        }
        case 11:
            wire[used - 1u - pick(body)] = '\0';
            break;
        default:
            break;
        }

        memset(&guarded, CANARY, sizeof(guarded));
        ptc_net_http_init(&guarded.parser);
        for (offset = 0; offset < used;) {
            size_t chunk = 1u + pick(64);
            if (chunk > used - offset) chunk = used - offset;
            result = ptc_net_http_feed(&guarded.parser, wire + offset, chunk);
            CHECK(known_http_state(result));
            CHECK(guarded.parser.header_len <= PTC_NET_HTTP_MAX_HEADER_BYTES);
            CHECK(guarded.parser.body_used <= PTC_NET_HTTP_MAX_BODY_BYTES);
            offset += chunk;
        }
        result = ptc_net_http_eof(&guarded.parser);
        CHECK(known_http_state(result) && result != PTC_NET_HTTP_NEED_MORE);
        if (exact) CHECK(result == expected);
        if (result == PTC_NET_HTTP_COMPLETE) {
            const PtcNetHttpRequest *request = &guarded.parser.request;
            CHECK(!memchr(wire, '\0', used) && !strstr(request->path, ".."));
            CHECK(!strcmp(request->method, "GET") || !strcmp(request->method, "POST") ||
                !strcmp(request->method, "HEAD"));
            CHECK(guarded.parser.request.body_len == guarded.parser.body_used);
            CHECK(guarded.parser.body[guarded.parser.body_used] == '\0');
        }
        canary(guarded.prefix, sizeof(guarded.prefix));
        canary(guarded.suffix, sizeof(guarded.suffix));
    }
}

static void envelope(char *out, size_t size, const char *timestamp, const char *seq,
    const char *payload, const char *signature, const char *extra)
{
    int written = snprintf(out, size,
        "{\"envelope_version\":1,\"device_id\":\"" DEVICE "\",\"request_id\":\"req-1\","
        "\"timestamp\":%s,\"nonce\":\"a1b2c3d4e5f60708\",\"seq\":%s,"
        "\"expected_day_index\":2380,\"expected_rules_sha256\":\"" RULES_HASH "\","
        "\"payload\":%s,\"signature\":\"%s\"%s}", timestamp, seq, payload, signature, extra);
    CHECK(written > 0 && (size_t)written < size);
}

static void nested_json(char *out, unsigned depth, bool arrays)
{
    const char *open = arrays ? "[" : "{\"x\":";
    char *next;
    unsigned i;
    strcpy(out, "{\"payload\":{\"x\":");
    next = out + strlen(out);
    for (i = 2; i < depth; ++i) {
        memcpy(next, open, strlen(open));
        next += strlen(open);
    }
    *next++ = '0';
    for (i = 2; i < depth; ++i) *next++ = arrays ? ']' : '}';
    memcpy(next, "}}", 3);
}

static void fuzz_json(void)
{
    static const char *const broken_strings[] = {
        "\xc0\xaf", "\xe2\x82", "\xf4\x90\x80\x80", "\xed\xa0\x80", "\x80", "\\uD800", "\\uDFFF",
    };
    static const unsigned depths[] = {31, 32, 33, 64};
    static const char *const integers[] = {
        "-9223372036854775808", "9223372036854775807", "18446744073709551615",
        "-9223372036854775809", "9223372036854775808", "18446744073709551616",
    };
    static const PtcErrorCode timestamp_errors[] = {
        PTC_ERR_REMOTE_REPLAY_DETECTED, PTC_ERR_REMOTE_REPLAY_DETECTED, PTC_ERR_BAD_REQUEST,
        PTC_ERR_BAD_REQUEST, PTC_ERR_BAD_REQUEST, PTC_ERR_BAD_REQUEST,
    };
    static const PtcErrorCode seq_errors[] = {
        PTC_ERR_BAD_REQUEST, PTC_ERR_REMOTE_AUTH_INVALID, PTC_ERR_REMOTE_AUTH_INVALID,
        PTC_ERR_BAD_REQUEST, PTC_ERR_REMOTE_AUTH_INVALID, PTC_ERR_BAD_REQUEST,
    };
    static const char client_nonce[] = "0102030405060708";
    static const PtcRemoteEnvelopeMeta meta = {
        DEVICE, "req-1", NOW, "a1b2c3d4e5f60708", 1, 2380, RULES_HASH
    };
    PtcRemoteAuthState baseline, state;
    PtcRemoteVerifiedAction output;
    uint8_t lan_key[32], key[32], entropy[32] = {1};
    char challenge_id[33], challenge[33], session[33], proof[65], signature[65], wrong[65];
    char timestamp[24], good[1024], sample[1024], payload[512];
    int64_t expires;
    size_t k, session_slot = PTC_REMOTE_SESSION_SLOTS;

    suite = "JSON/action";
    seed = UINT64_C(0x90e8639f59fba1b2);
    memset(&baseline, 0, sizeof(baseline));
    ptc_remote_auth_init(&baseline);
    CHECK(ptc_remote_derive_lan_key(SECRET, DEVICE, lan_key));
    CHECK(ptc_remote_auth_issue_challenge(&baseline, NOW, entropy, challenge_id, challenge, &expires) == PTC_ERR_OK);
    CHECK(ptc_remote_compute_session_proof(lan_key, DEVICE, challenge_id, challenge, client_nonce, proof));
    CHECK(ptc_remote_auth_exchange_session(&baseline, lan_key, DEVICE, DEVICE, challenge_id,
        client_nonce, proof, NOW, entropy, session, &expires, NULL) == PTC_ERR_OK);
    CHECK(ptc_remote_derive_session_key(lan_key, session, challenge, client_nonce, key));
    CHECK(ptc_remote_compute_envelope_signature(key, &meta, PAYLOAD, sizeof(PAYLOAD) - 1u, signature));
    for (k = 0; k < COUNT(baseline.sessions); ++k) {
        if (!strcmp(baseline.sessions[k].id, session)) session_slot = k;
    }
    CHECK(session_slot < COUNT(baseline.sessions));
    strcpy(wrong, signature);
    wrong[0] = wrong[0] == '0' ? '1' : '0';
    CHECK(snprintf(timestamp, sizeof(timestamp), "%" PRId64, NOW) > 0);
    envelope(good, sizeof(good), timestamp, "1", PAYLOAD, signature, "");

    for (iteration = 0; iteration < 2400; ++iteration) {
        const char *span = NULL;
        size_t length = 0;
        size_t variant = iteration / 8u;
        bool extracted;
        int expected_extract = -1;
        PtcErrorCode expected_error = PTC_ERR_OK; /* Any error unless the case has an exact oracle. */
        PtcErrorCode result;
        switch (iteration % 8u) {
        case 0:
            k = 1u + pick(sizeof(sample) - 1u);
            random_bytes(sample, k);
            sample[k] = '\0';
            break;
        case 1:
            CHECK(snprintf(payload, sizeof(payload), "{\"bad\":\"%s\"}",
                broken_strings[variant % COUNT(broken_strings)]) > 0);
            envelope(sample, sizeof(sample), timestamp, "1", payload, signature, "");
            expected_extract = 0;
            break;
        case 2: {
            unsigned depth = depths[variant % COUNT(depths)];
            nested_json(sample, depth, (variant / COUNT(depths)) % 2u != 0);
            expected_extract = depth <= 32u;
            break;
        }
        case 3:
            envelope(sample, sizeof(sample), timestamp, "1", PAYLOAD, signature,
                variant % 2u ? ",\"\\u0070ayload\":{}" : ",\"payload\":{}");
            expected_extract = 0;
            break;
        case 4: {
            size_t edge = variant % COUNT(integers);
            const char *number = integers[edge];
            bool mutate_timestamp = (variant / COUNT(integers)) % 2u == 0;
            envelope(sample, sizeof(sample), mutate_timestamp ? number : timestamp,
                mutate_timestamp ? "1" : number, PAYLOAD, signature, "");
            expected_extract = 1;
            expected_error = mutate_timestamp ? timestamp_errors[edge] : seq_errors[edge];
            break;
        }
        case 5:
            envelope(sample, sizeof(sample), timestamp, "1", PAYLOAD, wrong, "");
            flip_byte(sample, strlen(sample));
            /* A mutation in the digest must never repair the deliberate mismatch. */
            if (!strcmp(sample, good)) sample[0] = '[';
            break;
        case 6:
            strcpy(sample, good);
            sample[pick(strlen(good))] = '\0';
            expected_extract = 0;
            break;
        default:
            strcpy(payload, PAYLOAD);
            flip_byte(payload + 1, strlen(payload) - 2u);
            envelope(sample, sizeof(sample), timestamp, "1", payload, signature, "");
            break;
        }

        extracted = ptc_remote_extract_raw_object_member(sample, "payload", &span, &length);
        if (expected_extract >= 0) CHECK(extracted == (expected_extract != 0));
        if (extracted) {
            CHECK(span && (uintptr_t)span >= (uintptr_t)sample);
            CHECK((uintptr_t)span - (uintptr_t)sample < strlen(sample));
            CHECK(length >= 2u && length <= strlen(sample) - (size_t)(span - sample));
            CHECK(span[0] == '{' && span[length - 1u] == '}');
        }

        memcpy(&state, &baseline, sizeof(state));
        result = ptc_remote_verify_action_envelope(&state, session, DEVICE, 2380, RULES_HASH, sample, NOW, &output);
        CHECK(result != PTC_ERR_OK);
        if (expected_error != PTC_ERR_OK) CHECK(result == expected_error);
        CHECK(state.sessions[session_slot].last_seq == 0);
        CHECK(memcmp(&state, &baseline, sizeof(state)) == 0);
        CHECK(ptc_remote_verify_action_envelope(&state, session, DEVICE, 2380, RULES_HASH,
            good, NOW, &output) == PTC_ERR_OK);
        CHECK(state.sessions[session_slot].last_seq == 1 && !strcmp(output.payload_json, PAYLOAD));
    }
}

#define HASH_FIELD "\"expected_rules_sha256\":"
#define OTHER_HASH "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define LIMIT_DAY "{\"mode\":\"limit\",\"minutes\":60}"
#define BEDTIME_DAY "{\"enabled\":true,\"start_minute\":1260,\"end_minute\":420}"
#define BEDTIME_ARGS(days) "{\"bedtime_enabled\":true,\"bedtime_days\":[" days "]," \
    "\"bedtime_calendar_enabled\":false,\"bedtime_holiday_mode\":\"inherit\"," \
    "\"bedtime_makeup_mode\":\"inherit\",\"bedtime_scheduled_present\":false,\"activation\":\"next_window\"}"

static void fuzz_stage2_rules(void)
{
    static const struct {
        const char *kind, *args;
    } edits[] = {
        {"set_weekly_template", "{\"days\":[" LIMIT_DAY "," LIMIT_DAY "," LIMIT_DAY "," LIMIT_DAY ","
            LIMIT_DAY "," LIMIT_DAY "," LIMIT_DAY "]}"},
        {"set_scheduled_override", "{\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":2381,"
            "\"rule\":" LIMIT_DAY "}"},
        {"set_holiday_policy", "{\"enabled\":true,\"holiday_rule\":" LIMIT_DAY ",\"makeup_workday_rule\":" LIMIT_DAY "}"},
        {"set_autonomy_policy", "{\"daily_buffer_minutes\":15}"},
        {"set_bedtime_policy", BEDTIME_ARGS(BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY ","
            BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY)},
        {"set_school_policy", "{\"school\":{\"enabled\":true,\"pause_on_holidays\":true,"
            "\"days\":[[[480,540],[600,660]],[],[],[],[],[],[]],"
            "\"date\":{\"mode\":2,\"start\":2380,\"end\":2380,\"windows\":[[750,780]]}}}"},
        {"set_eye_care_policy", "{\"enabled\":true,\"play_minutes\":30,\"rest_minutes\":8}"},
        {"set_dock_policy", "{\"force_docked\":false,\"undocked_limit_enabled\":true,\"undocked_daily_minutes\":45}"},
    };
    static const char *const bad_school_windows[] = {
        "[[0,1441]]", "[[-1,60]]", "[[1,65536]]", "[[1,18446744073709551616]]", "[[1,1.5]]",
        "[[480,540],[539,600]]", "[[0,1],[2,3],[4,5],[6,7]]", "[[[480],540]]", "[{\"start\":480}]",
    };
    static const char *const bad_bedtime_days[] = {
        "{\"enabled\":true,\"start_minute\":420,\"end_minute\":420}",
        "{\"enabled\":true,\"start_minute\":1440,\"end_minute\":420}",
        "{\"enabled\":true,\"start_minute\":1260,\"end_minute\":65536}",
        "{\"enabled\":true,\"start_minute\":1000,\"end_minute\":900},"
            "{\"enabled\":true,\"start_minute\":800,\"end_minute\":400}",
        "[]",
    };
    static const char client_nonce[] = "0102030405060708";
    static const char digest[] = HASH_FIELD "\"" RULES_HASH "\",";
    static const char escaped_digest[] = "\"\\u0065xpected_rules_sha256\":\"\\u0041" RULES_HASH "\",";
    static const char matching_escaped_digest[] =
        "\"\\u0065xpected_rules_sha256\":\"\\u0041"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\",";
    PtcRemoteAuthState baseline;
    struct {
        unsigned char prefix[16];
        PtcRemoteAuthState state;
        unsigned char suffix[16];
    } auth;
    struct {
        unsigned char prefix[16];
        PtcRemoteVerifiedAction action;
        unsigned char suffix[16];
    } output;
    struct {
        unsigned char prefix[16];
        char text[PTC_IPC_MAX_REQUEST_SIZE + 512u];
        unsigned char suffix[16];
    } wire;
    unsigned char entropy[32] = {2};
    uint8_t lan_key[32], key[32];
    char challenge_id[33], challenge[33], session[33], proof[65], signature[65];
    size_t session_slot = 0;
    int64_t expires;

    suite = "stage 2 rules";
    seed = UINT64_C(0xb033ede8f4572c1d);
    ptc_remote_auth_init(&baseline);
    CHECK(ptc_remote_derive_lan_key(SECRET, DEVICE, lan_key));
    CHECK(ptc_remote_auth_issue_challenge(&baseline, NOW, entropy, challenge_id, challenge, &expires) == PTC_ERR_OK);
    CHECK(ptc_remote_compute_session_proof(lan_key, DEVICE, challenge_id, challenge, client_nonce, proof));
    CHECK(ptc_remote_auth_exchange_session(&baseline, lan_key, DEVICE, DEVICE, challenge_id,
        client_nonce, proof, NOW, entropy, session, &expires, NULL) == PTC_ERR_OK);
    CHECK(ptc_remote_derive_session_key(lan_key, session, challenge, client_nonce, key));
    while (session_slot < COUNT(baseline.sessions) && strcmp(baseline.sessions[session_slot].id, session))
        ++session_slot;
    CHECK(session_slot < COUNT(baseline.sessions));

    for (iteration = 0; iteration < 1280; ++iteration) {
        unsigned variant = iteration % 16u;
        size_t edit = iteration / 16u % COUNT(edits);
        const char *kind = edits[edit].kind, *args = edits[edit].args;
        const char *inner = digest, *extra = "", *current = RULES_HASH;
        size_t target_size = 0, length;
        char mutated_args[1024], payload[PTC_IPC_MAX_REQUEST_SIZE + 2u];
        PtcRemoteEnvelopeMeta meta = {DEVICE, "req-1", NOW, "a1b2c3d4e5f60708", 1, 2380, RULES_HASH};
        PtcErrorCode expected = PTC_ERR_BAD_REQUEST, result;
        int written;
        switch (variant) {
        case 0: expected = PTC_ERR_OK; break;
        case 1: break; /* Flip a byte after signing. */
        case 2: break; /* Truncate at a fixed-seed offset. */
        case 3: target_size = PTC_IPC_MAX_REQUEST_SIZE; expected = PTC_ERR_OK; break;
        case 4: target_size = PTC_IPC_MAX_REQUEST_SIZE + 1u; break;
        case 5: inner = ""; break;
        case 6: meta.expected_rules_sha256 = ""; break;
        case 7: inner = HASH_FIELD "\"" OTHER_HASH "\","; break;
        case 8: inner = matching_escaped_digest; expected = PTC_ERR_OK; break;
        case 9: extra = "," HASH_FIELD "\"" RULES_HASH "\""; break;
        case 10:
            inner = HASH_FIELD "\"" RULES_HASH "\"," HASH_FIELD "\"" RULES_HASH "\",";
            if (pick(2)) inner = HASH_FIELD "\"" RULES_HASH "\"," "\"\\u0065xpected_rules_sha256\":\"\",";
            break;
        case 11:
            inner = "\"nested\":{" HASH_FIELD "\"" RULES_HASH "\"},";
            if (pick(2)) inner = HASH_FIELD "\"" RULES_HASH "\",\"nested\":{\"\\u0065xpected_rules_sha256\":\"\"},";
            break;
        case 12:
            kind = "set_school_policy";
            written = snprintf(mutated_args, sizeof(mutated_args),
                "{\"school\":{\"enabled\":true,\"pause_on_holidays\":true,\"days\":[%s,[],[],[],[],[],[]],"
                "\"date\":{\"mode\":0,\"start\":0,\"end\":0,\"windows\":[]}}}",
                bad_school_windows[(iteration / 16u) % COUNT(bad_school_windows)]);
            CHECK(written > 0 && (size_t)written < sizeof(mutated_args));
            args = mutated_args;
            break;
        case 13:
            kind = "set_bedtime_policy";
            written = snprintf(mutated_args, sizeof(mutated_args), BEDTIME_ARGS("%s," BEDTIME_DAY ","
                BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY),
                bad_bedtime_days[(iteration / 16u) % COUNT(bad_bedtime_days)]);
            CHECK(written > 0 && (size_t)written < sizeof(mutated_args));
            args = mutated_args;
            break;
        case 14: current = OTHER_HASH; expected = PTC_ERR_REMOTE_RULES_CONFLICT; break;
        case 15:
            kind = "status";
            args = "{}";
            if (pick(2)) {
                inner = escaped_digest;
            } else {
                inner = "";
                meta.expected_rules_sha256 = "";
                expected = PTC_ERR_OK;
            }
            break;
        }
        written = snprintf(payload, sizeof(payload),
            "{\"version\":1,\"request_id\":\"req-1\",\"type\":\"%s\",\"created_at\":1,%s\"payload\":%s}",
            kind, inner, args);
        CHECK(written > 0 && (size_t)written < sizeof(payload));
        length = (size_t)written;
        if (target_size) {
            CHECK(length < target_size && target_size < sizeof(payload));
            memset(payload + length - 1u, ' ', target_size - length);
            payload[target_size - 1u] = '}';
            payload[target_size] = '\0';
            length = target_size;
        }
        CHECK(ptc_remote_compute_envelope_signature(key, &meta, payload, length, signature));
        if (variant == 1) flip_byte(payload + 1, length - 2u);
        memset(&wire, CANARY, sizeof(wire));
        written = snprintf(wire.text, sizeof(wire.text),
            "{\"envelope_version\":1,\"device_id\":\"" DEVICE "\",\"request_id\":\"req-1\","
            "\"timestamp\":%" PRId64 ",\"nonce\":\"%s\",\"seq\":1,\"expected_day_index\":2380,"
            HASH_FIELD "\"%s\",\"payload\":%s,\"signature\":\"%s\"%s}",
            NOW, meta.nonce, meta.expected_rules_sha256, payload, signature, extra);
        CHECK(written > 0 && (size_t)written < sizeof(wire.text));
        if (variant == 2) wire.text[pick((size_t)written)] = '\0';

        memset(&auth, CANARY, sizeof(auth));
        memset(&output, CANARY, sizeof(output));
        memcpy(&auth.state, &baseline, sizeof(baseline));
        result = ptc_remote_verify_action_envelope(&auth.state, session, DEVICE, 2380, current,
            wire.text, NOW, &output.action);
        CHECK(result == expected || (variant == 1 && result == PTC_ERR_REMOTE_AUTH_INVALID));
        if (expected == PTC_ERR_OK) {
            CHECK(auth.state.sessions[session_slot].last_seq == 1);
            CHECK(!strcmp(output.action.payload_json, payload));
            CHECK(output.action.request.type == ptc_request_type_from_string(kind));
            CHECK(ptc_remote_verify_action_envelope(&auth.state, session, DEVICE, 2380, current,
                wire.text, NOW, &output.action) == PTC_ERR_REMOTE_REPLAY_DETECTED);
        } else {
            CHECK(auth.state.sessions[session_slot].last_seq == 0);
            CHECK(memcmp(&auth.state, &baseline, sizeof(baseline)) == 0);
        }
        canary(auth.prefix, sizeof(auth.prefix));
        canary(auth.suffix, sizeof(auth.suffix));
        canary(output.prefix, sizeof(output.prefix));
        canary(output.suffix, sizeof(output.suffix));
        canary(wire.prefix, sizeof(wire.prefix));
        canary(wire.suffix, sizeof(wire.suffix));
    }
}

static void put(const char *path, const char *text)
{
    CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, path, text));
}

static void fuzz_local_data(void)
{
    static const unsigned ports[] = {0, 1023, 1024, 65535, 65536};
    static const char *const names[] = {
        "remote_secret", "grant_secret", "pin_hash", "pin_salt",
        "\\u0072emote_secret", "grant\\u005fsecret", "pin_\\u0068ash", "pin_\\u0073alt",
    };
    static const char *const secrets[] = {SECRET, "private-grant-marker", "private-pin-hash", "private-pin-salt"};
    char text[1024], receipt[1024], public_text[385], full[2048];
    unsigned char guarded[16 + 512 + 16];
    PtcNetSnapshotScratch scratch;
    const PtcNetConfig config = {true, 8787, 1};
    PtcStorage *fs = &storage.storage;
    size_t i;

    suite = "config/identity/receipt/dashboard";
    seed = UINT64_C(0xc5548e25bb547ebd);
    ptc_mem_storage_init(&storage);
    memset(public_text, 'p', sizeof(public_text) - 1u);
    public_text[sizeof(public_text) - 1u] = '\0';
    put("app/config.json", "{\"device_id\":\"" DEVICE "\"}");
    put("app/rules.json", "{\"week\":[{\"mode\":\"limit\",\"minutes\":30}],\"remote_secret\":\"" SECRET "\"}");

    for (iteration = 0; iteration < 1200; ++iteration) {
        unsigned port = ports[iteration % COUNT(ports)];
        size_t capacity = 1u + iteration % 512u;
        size_t field = iteration % COUNT(names);
        unsigned kind = (iteration / COUNT(names)) % 5u;
        const char *private_value = secrets[field % COUNT(secrets)];
        char *small = (char *)guarded + 16;
        PtcNetConfig loaded = {false, 9000, 17};
        PtcNetIdentity identity;
        PtcRequestType type;
        bool valid_port = port >= 1024 && port <= 65535;
        bool accepted;
        int written;

        written = snprintf(text, sizeof(text),
            "{\"version\":1,\"lan_enabled\":true,\"lan_port\":%u,\"key_epoch\":1}", port);
        CHECK(written > 0 && (size_t)written < sizeof(text));
        if (kind == 0) text[pick((size_t)written)] = '\0';
        put("app/remote.json", text);
        CHECK(ptc_net_load_config(fs, "app", &loaded) == (kind != 0 && valid_port));
        if (kind != 0 && valid_port) CHECK(loaded.lan_enabled && loaded.lan_port == port && loaded.key_epoch == 1);
        else CHECK(!loaded.lan_enabled && loaded.lan_port == 9000 && loaded.key_epoch == 17);

        strcpy(text, "{\"remote_secret\":\"" SECRET "\"}");
        if (kind == 1) text[pick(strlen(text))] = '\0';
        if (kind == 2) strcpy(text, "{\"remote_secret\":\"bad\\uDFFF\"}");
        if (kind == 3) strcpy(text, "{\"remote_secret\":\"" SECRET "\",\"\\u0072emote_secret\":\"bad\"}");
        put("app/credentials.json", text);
        CHECK(ptc_net_load_identity(fs, "app", &identity) == (kind == 0 || kind == 4));
        if (kind == 0 || kind == 4) CHECK(!strcmp(identity.device_id, DEVICE) && strlen(identity.secret_sha256) == 64);
        else CHECK(!identity.device_id[0] && !identity.secret_sha256[0] && !identity.lan_key[0]);

        written = snprintf(receipt, sizeof(receipt), "%s,\"state\":{\"public\":\"%s\","
            "\"nested\":[{\"%s\":\"%s\"}]}}", RECEIPT_FIELDS, public_text, names[field], private_value);
        CHECK(written > 0 && (size_t)written < sizeof(receipt));
        CHECK(ptc_net_receipt_validate(receipt, "req-1", false, &type) && type == PTC_REQUEST_STATUS);
        CHECK(!ptc_net_receipt_validate(receipt, "req-1", true, &type));
        CHECK(ptc_net_build_dashboard_json(fs, "app", receipt, &config, DEVICE, NOW, &scratch, full, sizeof(full)));
        CHECK(strstr(full, public_text) && strlen(full) >= 512u);
        for (i = 0; i < COUNT(secrets); ++i) CHECK(!strstr(full, secrets[i]));
        for (i = 0; i < COUNT(names); ++i) CHECK(!strstr(full, names[i]));

        memset(guarded, CANARY, sizeof(guarded));
        CHECK(!ptc_net_build_dashboard_json(fs, "app", receipt, &config, DEVICE, NOW, &scratch, small, capacity));
        CHECK(small[0] == '\0');
        canary(guarded, 16);
        canary(small + capacity, sizeof(guarded) - 16u - capacity);

        if (kind == 0) strcpy(receipt, "{\"bad\":");
        if (kind == 1) receipt[pick(strlen(receipt))] = '\0';
        if (kind == 2) strcpy(receipt, "{\"state\":{\"x\":\"\xf4\x90\x80\x80\"}}");
        if (kind == 4) strcpy(receipt, RECEIPT_FIELDS "}");
        accepted = ptc_net_receipt_validate(receipt, "req-1", true, &type);
        CHECK(accepted == (kind == 4));
        if (accepted) {
            CHECK(type == PTC_REQUEST_STATUS);
            for (i = 0; i < COUNT(names); ++i) CHECK(!strstr(receipt, names[i]));
        }
        /* Malformed receipts must also be safe when directly parsed for projection. */
        memset(guarded, CANARY, sizeof(guarded));
        (void)ptc_net_build_dashboard_json(fs, "app", receipt, &config, DEVICE, NOW, &scratch, small, capacity);
        CHECK(memchr(small, '\0', capacity));
        for (i = 0; i < COUNT(secrets); ++i) CHECK(!strstr(small, secrets[i]));
        canary(guarded, 16);
        canary(small + capacity, sizeof(guarded) - 16u - capacity);

        memset(guarded, CANARY, sizeof(guarded));
        (void)ptc_net_build_usage_timeline_json(fs, "app", 2380u, &scratch, small, capacity);
        if (capacity >= 128u) CHECK(memchr(small, '\0', capacity));
        canary(guarded, 16);
        canary(small + capacity, sizeof(guarded) - 16u - capacity);
    }
}

static int64_t fuzz_now_unix(void *ctx) { (void)ctx; return NOW; }
static uint16_t fuzz_day_index(void *ctx) { (void)ctx; return 2380u; }
static bool fuzz_random(void *ctx, uint8_t *out, size_t size)
{
    size_t i;
    (void)ctx;
    for (i = 0; i < size; ++i) out[i] = (uint8_t)(0x42u + i);
    return true;
}

static void fuzz_pin_session(void)
{
    static const PtcNetBackendOps ops = {
        NULL, NULL, fuzz_now_unix, fuzz_day_index, fuzz_random
    };
    static const char *const bad_auth[] = {
        "{}",
        "{\"version\":1,\"pin_hash\":\"bad\",\"pin_salt\":\"00\"}",
        "{\"version\":1,\"pin_hash\":\"" RULES_HASH "\",\"pin_salt\":\"00112233445566778899aabbccddeeff\",\"cooldown_until\":\"x\"}",
        "{\"version\":1,\"pin_hash\":\"" RULES_HASH "\",\"pin_salt\":\"zz112233445566778899aabbccddeeff\",\"cooldown_until\":0}",
        "{\"version\":1,\"pin_hash\":\"" RULES_HASH "\",\"pin_salt\":\"00112233445566778899aabbccddeeff\",\"cooldown_until\":-1}",
    };
    static const char *const bodies[] = {
        "",
        "{}",
        "{\"pin\":\"\"}",
        "{\"pin\":\"110\"}",
        "{\"pin\":\"12ab\"}",
        "{\"pin\":\"1234\",\"extra\":1}",
        "{\"pin\":\"1234\",\"pin\":\"5678\"}",
        "{\"pin\":\"12345678901234567890123456789012345678901234567890123456789012345\"}",
        "{\"pin\":\"\\uDFFF\"}",
        "{\"pin\":\"9999\"}",
    };
    static const char valid_auth[] =
        "{\"version\":1,\"pin_hash\":\"" RULES_HASH "\","
        "\"pin_salt\":\"00112233445566778899aabbccddeeff\",\"hash\":\"hmac-sha256\",\"cooldown_until\":0}\n";
    PtcNetApi *api = calloc(1, sizeof(*api));
    PtcNetResponse *response = calloc(1, sizeof(*response));
    PtcNetHttpRequest req;
    PtcNetPinAuth parsed_auth;
    char body[256];
    char readback[512];

    CHECK(api && response);
    suite = "PIN session";
    seed = UINT64_C(0x5a7f3c1e9d0b4411);
    ptc_mem_storage_init(&storage);
    ptc_net_api_init(api, &storage.storage, "app", &ops, NULL);
    api->backend_ready = true;
    CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, "app/config.json",
        "{\"version\":1,\"device_id\":\"" DEVICE "\"}"));
    CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, "app/credentials.json",
        "{\"remote_secret\":\"" SECRET "\"}"));
    CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, "app/remote.json",
        "{\"version\":1,\"lan_enabled\":true,\"lan_port\":8787,\"key_epoch\":1}"));

    for (iteration = 0; iteration < 600; ++iteration) {
        if (iteration < COUNT(bad_auth)) {
            CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, "app/auth.json", bad_auth[iteration]));
            CHECK(!ptc_net_load_pin_auth(&storage.storage, "app", &parsed_auth));
            continue;
        }
        CHECK(storage.storage.vtable->write_text_atomic(&storage.storage, "app/auth.json", valid_auth));
        (void)ptc_net_api_sync_config(api);
        memset(&req, 0, sizeof(req));
        req.method = (iteration % 17u == 0) ? "GET" : "POST";
        req.path = "/api/v1/pin-session";
        if (iteration % 3u == 0) {
            size_t len = 1u + pick(sizeof(body) - 1u);
            random_bytes(body, len);
            body[len] = '\0';
            req.body = (const uint8_t *)body;
            req.body_len = len;
        } else {
            const char *sample = bodies[iteration % COUNT(bodies)];
            req.body = (const uint8_t *)sample;
            req.body_len = strlen(sample);
        }
        memset(response, 0, sizeof(*response));
        ptc_net_api_route(api, &req, response);
        CHECK(response->status == 400 || response->status == 401 ||
              response->status == 405 || response->status == 429);
        CHECK(memchr(response->body, '\0', sizeof(response->body)));
        CHECK(!strstr(response->body, SECRET) && !strstr(response->body, RULES_HASH) &&
              !strstr(response->body, "00112233445566778899aabbccddeeff") &&
              !strstr(response->body, "pin_hash") && !strstr(response->body, "remote_secret"));
        CHECK(storage.storage.vtable->read_text(&storage.storage, "app/auth.json", readback, sizeof(readback)) &&
              strcmp(readback, valid_auth) == 0);
    }
    free(response);
    free(api);
}

int main(void)
{
    fuzz_http();
    fuzz_json();
    fuzz_local_data();
    fuzz_stage2_rules();
    fuzz_pin_session();
    puts("PASS: net fuzz (2400 HTTP, 2400 JSON/action, 1200 local data, 1280 stage 2 rules, 600 PIN session)");
    return 0;
}
