#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_companion/http_parser.h"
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
    }
}

int main(void)
{
    fuzz_http();
    fuzz_json();
    fuzz_local_data();
    puts("PASS: net fuzz (2400 HTTP, 2400 JSON/action, 1200 local data)");
    return 0;
}
