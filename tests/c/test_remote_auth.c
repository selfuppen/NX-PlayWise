#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "common/protocol/remote_auth.h"
#include "common/security/credential_policy.h"

#define DEVICE "kid-switch"
#define SECRET "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define CLIENT_NONCE "0102030405060708"
#define NONCE "a1b2c3d4e5f60708"
#define NONCE_UPPER "A1B2C3D4E5F60708"
#define PATH "/api/v1/action"
#define NOW INT64_C(1796780000)
#define DAY 2380u
#define HASH_A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define HASH_A_UPPER "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
#define HASH_B "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define STATUS_JSON "{ \"version\":1,\"request_id\":\"req-1\",\"type\":\"status\",\"created_at\":1,\"payload\":{} }"

typedef struct {
    char id[33];
    char value[33];
    char proof[65];
} Challenge;

typedef struct {
    char id[33];
    uint8_t key[32];
} Session;

static Challenge issue(PtcRemoteAuthState *state, const uint8_t lan_key[32], unsigned char seed, int64_t now)
{
    uint8_t random[32] = {0};
    Challenge c;
    int64_t expires;
    random[0] = seed;
    random[31] = seed;
    assert(ptc_remote_auth_issue_challenge(state, now, random, c.id, c.value, &expires) == PTC_ERR_OK);
    assert(expires == now + PTC_REMOTE_CHALLENGE_TTL);
    assert(ptc_remote_compute_session_proof(lan_key, DEVICE, c.id, c.value, CLIENT_NONCE, c.proof));
    return c;
}

static PtcErrorCode exchange(PtcRemoteAuthState *state, const uint8_t lan_key[32], const Challenge *c,
    const char *device, const char *nonce, const char *proof, unsigned char seed, int64_t now,
    Session *session, int64_t *retry)
{
    uint8_t random[16] = {0};
    int64_t expires;
    PtcErrorCode code;
    random[0] = seed;
    code = ptc_remote_auth_exchange_session(state, lan_key, DEVICE, device, c->id, nonce, proof,
        now, random, session->id, &expires, retry);
    if (code == PTC_ERR_OK) {
        assert(expires == now + PTC_REMOTE_SESSION_TTL);
        assert(ptc_remote_derive_session_key(lan_key, session->id, c->value, nonce, session->key));
    }
    return code;
}

static Session open_session(PtcRemoteAuthState *state, const uint8_t lan_key[32], unsigned char seed, int64_t now)
{
    Challenge c = issue(state, lan_key, seed, now);
    Session s;
    assert(exchange(state, lan_key, &c, DEVICE, CLIENT_NONCE, c.proof, seed, now, &s, NULL) == PTC_ERR_OK);
    return s;
}

static void test_crypto_and_constants(void)
{
    static const uint8_t body[] = {'a', 0, 'b'};
    uint8_t lan[32], different[32], key[32];
    char hex[65];
    PtcRemoteEnvelopeMeta meta = {DEVICE, "req-1", NOW, NONCE, 42, DAY, ""};
    assert(strcmp(PLAYWISE_NET_TITLE_ID, "4200000000BD2301") == 0);
    assert(PLAYWISE_NET_DEFAULT_PORT == 8787u && PLAYWISE_REMOTE_PROTOCOL_VERSION == 1u);
    assert(strcmp(ptc_error_reason(PTC_ERR_REMOTE_QUIESCING), "remote_quiescing") == 0);
    assert(strcmp(ptc_error_message_zh(PTC_ERR_REMOTE_RULES_CONFLICT), "规则已被本机修改，请刷新后重试") == 0);
    assert(PTC_ERR_REMOTE_AUTH_REQUIRED == 600 && PTC_ERR_REMOTE_QUIESCING == 607);

    assert(ptc_remote_secret_valid(SECRET));
    assert(ptc_remote_secret_valid("00112233445566778899AABBCCDDEEFF"));
    assert(!ptc_remote_secret_valid("00112233445566778899AABBCCDDEEF"));
    assert(!ptc_remote_secret_valid(SECRET "0"));
    assert(!ptc_remote_secret_valid("x" SECRET));
    assert(!ptc_remote_secret_valid("00112233445566778899AABBCCDDEEFG"));
    assert(!ptc_remote_secret_valid(PTC_DEMO_GRANT_SECRET));
    assert(!ptc_remote_secret_valid("") && !ptc_remote_secret_valid(NULL));
    assert(!ptc_remote_port_valid(1023) && ptc_remote_port_valid(1024));
    assert(ptc_remote_port_valid(65535) && !ptc_remote_port_valid(65536));
    assert(ptc_remote_ct_equal(NULL, NULL, 0));
    assert(!ptc_remote_ct_equal(body, NULL, sizeof(body)));
    assert(ptc_remote_sha256_hex(NULL, 0, hex));
    assert(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    assert(!ptc_remote_sha256_hex(NULL, 1, hex));

    /* Reference vectors from Python hashlib and hmac over the protocol byte strings. */
    assert(ptc_remote_derive_lan_key(SECRET, DEVICE, lan));
    assert(ptc_hex_from_random(lan, sizeof(lan), hex, sizeof(hex)));
    assert(strcmp(hex, "7ab1111e5872f99f9590f34e743cc8406dbd61149594f21996a2705893f5ab66") == 0);
    assert(ptc_remote_derive_lan_key(SECRET, "other-device", different));
    assert(!ptc_remote_ct_equal(lan, different, sizeof(lan)));
    assert(!ptc_remote_derive_lan_key(PTC_DEMO_GRANT_SECRET, DEVICE, different));
    assert(!ptc_remote_derive_lan_key(SECRET, "kid:switch", different));
    assert(ptc_remote_compute_session_proof(lan, DEVICE, "000102030405060708090a0b0c0d0e0f",
        "101112131415161718191a1b1c1d1e1f", CLIENT_NONCE, hex));
    assert(strcmp(hex, "8a3e08d9aecf643c599e2286801107c689f1217dfdf8274aca9db11cb2d675fa") == 0);
    assert(ptc_remote_derive_session_key(lan, "202122232425262728292a2b2c2d2e2f",
        "101112131415161718191a1b1c1d1e1f", CLIENT_NONCE, key));
    assert(ptc_hex_from_random(key, sizeof(key), hex, sizeof(hex)));
    assert(strcmp(hex, "558bf9060d970e3aa61019d6f744e2bb5405ffb816b1d30c3cc781984f309976") == 0);
    assert(!ptc_remote_ct_equal(key, lan, sizeof(key)));
    assert(ptc_remote_compute_http_signature(key, "POST", PATH, NOW, NONCE, body, sizeof(body), hex));
    assert(strcmp(hex, "e6c16bdf437b4bb1742b3c63016185f24b0bbddda68a2f695e1fb91595773dba") == 0);
    assert(!ptc_remote_compute_http_signature(key, "POST\nGET", PATH, NOW, NONCE, body, sizeof(body), hex));
    assert(ptc_remote_compute_envelope_signature(key, &meta, STATUS_JSON, strlen(STATUS_JSON), hex));
    assert(strcmp(hex, "5ee31e54ff40941f6ddf4aaf2936a0a5c671331a633606f9274b9531aae17f43") == 0);
}

static void test_challenge_and_lock(const uint8_t lan[32])
{
    PtcRemoteAuthState state;
    Challenge c[PTC_REMOTE_CHALLENGE_SLOTS + 2u];
    Session s;
    int64_t retry;
    unsigned int i;
    ptc_remote_auth_init(&state);
    for (i = 0; i < sizeof(c) / sizeof(c[0]); ++i) c[i] = issue(&state, lan, (unsigned char)i, NOW);
    assert(strcmp(c[0].id, "00000000000000000000000000000000") == 0);
    assert(strcmp(c[1].value, "00000000000000000000000000000001") == 0);
    for (i = 0; i < 2u; ++i) {
        assert(exchange(&state, lan, &c[i], DEVICE, CLIENT_NONCE, c[i].proof, 1, NOW,
            &s, NULL) == PTC_ERR_REMOTE_CHALLENGE_EXPIRED);
    }
    assert(exchange(&state, lan, &c[2], DEVICE, CLIENT_NONCE, c[2].proof, 1, NOW + 59, &s, NULL) == PTC_ERR_OK);
    assert(exchange(&state, lan, &c[2], DEVICE, CLIENT_NONCE, c[2].proof, 2, NOW + 59,
        &s, NULL) == PTC_ERR_REMOTE_CHALLENGE_EXPIRED);
    assert(exchange(&state, lan, &c[3], DEVICE, CLIENT_NONCE, c[3].proof, 2, NOW + 60,
        &s, NULL) == PTC_ERR_REMOTE_CHALLENGE_EXPIRED);
    c[0] = issue(&state, lan, 0, NOW + 60);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, c[0].proof, 2, NOW + 60, &s, NULL) == PTC_ERR_OK);
    c[0] = issue(&state, lan, 4, NOW + 60);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, c[0].proof, 3, NOW + 60, &s, NULL) == PTC_ERR_OK);
    c[0] = issue(&state, lan, 1, NOW + 61);
    ptc_remote_auth_revoke_all(&state);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, c[0].proof, 3,
        NOW + 61, &s, NULL) == PTC_ERR_REMOTE_CHALLENGE_EXPIRED);

    ptc_remote_auth_init(&state);
    for (i = 0; i < PTC_REMOTE_MAX_AUTH_FAILURES; ++i) {
        const char *device = i == 1 ? "other-device" : DEVICE;
        const char *nonce = i == 2 ? "invalid" : CLIENT_NONCE;
        c[i] = issue(&state, lan, (unsigned char)i, NOW);
        assert(exchange(&state, lan, &c[i], device, nonce, i == 3 ? "x" : HASH_A, 1,
            NOW, &s, &retry) == (i == 4 ? PTC_ERR_REMOTE_AUTH_LOCKED : PTC_ERR_REMOTE_AUTH_INVALID));
        assert(retry == (i == 4 ? 60 : 0));
        if (i < 4) {
            assert(exchange(&state, lan, &c[i], DEVICE, CLIENT_NONCE, c[i].proof, 1,
                NOW, &s, NULL) == PTC_ERR_REMOTE_CHALLENGE_EXPIRED);
        }
    }
    assert(ptc_remote_auth_is_locked(&state, NOW + 59, &retry) && retry == 1);
    ptc_remote_auth_revoke_all(&state);
    c[0] = issue(&state, lan, 0, NOW + 59);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, c[0].proof, 0, NOW + 59,
        &s, &retry) == PTC_ERR_REMOTE_AUTH_LOCKED && retry == 1);
    assert(!ptc_remote_auth_is_locked(&state, NOW + 60, &retry) && retry == 0);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, c[0].proof, 0, NOW + 60, &s, &retry) == PTC_ERR_OK);
    assert(state.failed_attempts == 0);

    c[0] = issue(&state, lan, 0, NOW + 61);
    assert(exchange(&state, lan, &c[0], DEVICE, CLIENT_NONCE, HASH_A, 1, NOW + 61,
        &s, NULL) == PTC_ERR_REMOTE_AUTH_INVALID);
    assert(state.failed_attempts == 1);
    s = open_session(&state, lan, 1, NOW + 61);
    assert(state.failed_attempts == 0 && s.id[0] != '\0');
}

static PtcErrorCode verify_empty_http(PtcRemoteAuthState *state, const Session *s,
    int64_t timestamp, const char *nonce, int64_t now)
{
    char sig[65];
    assert(ptc_remote_compute_http_signature(s->key, "GET", PATH, timestamp, nonce, NULL, 0, sig));
    return ptc_remote_auth_verify_http(state, s->id, "GET", PATH, timestamp, nonce, NULL, 0, sig, now, NULL);
}

static void test_http(const uint8_t lan[32])
{
    PtcRemoteAuthState state;
    Session s[PTC_REMOTE_SESSION_SLOTS + 2u];
    char sig[65], nonce[17];
    uint8_t out[32];
    unsigned int i;
    ptc_remote_auth_init(&state);
    for (i = 0; i < sizeof(s) / sizeof(s[0]); ++i) s[i] = open_session(&state, lan, (unsigned char)i, NOW);
    assert(verify_empty_http(&state, &s[0], NOW, NONCE, NOW) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(verify_empty_http(&state, &s[1], NOW, NONCE, NOW) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(verify_empty_http(&state, &s[2], NOW + 900, NONCE, NOW + 900) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(ptc_remote_compute_http_signature(s[2].key, "POST", PATH, NOW, NONCE, (const uint8_t *)"abc", 3, sig));
    assert(ptc_remote_auth_verify_http(&state, s[2].id, "POST", PATH, NOW, NONCE,
        (const uint8_t *)"abd", 3, sig, NOW, out) == PTC_ERR_REMOTE_AUTH_INVALID);
    assert(ptc_remote_auth_verify_http(&state, s[2].id, "POST", "/wrong", NOW, NONCE,
        (const uint8_t *)"abc", 3, sig, NOW, out) == PTC_ERR_REMOTE_AUTH_INVALID);
    assert(ptc_remote_auth_verify_http(&state, s[2].id, "GET", PATH, NOW, NONCE,
        (const uint8_t *)"abc", 3, sig, NOW, out) == PTC_ERR_REMOTE_AUTH_INVALID);
    assert(ptc_remote_auth_verify_http(&state, s[2].id, "POST", PATH, NOW, "oops",
        (const uint8_t *)"abc", 3, sig, NOW, NULL) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(ptc_remote_auth_verify_http(&state, s[2].id, "POST", PATH, NOW, NONCE,
        (const uint8_t *)"abc", 3, sig, NOW, out) == PTC_ERR_OK);
    assert(ptc_remote_ct_equal(s[2].key, out, sizeof(out)));
    assert(verify_empty_http(&state, &s[2], NOW, NONCE, NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[3], NOW, NONCE_UPPER, NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[3], NOW + 301, "0000000000000000", NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[3], NOW - 301, "0000000000000000", NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[3], INT64_MIN, "0000000000000000", NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[3], NOW - 300, "0000000000000000", NOW) == PTC_ERR_OK);

    ptc_remote_auth_init(&state);
    s[0] = open_session(&state, lan, 0, NOW);
    for (i = 0; i < PTC_REMOTE_NONCE_SLOTS; ++i) {
        assert(snprintf(nonce, sizeof(nonce), "%016x", i) == 16);
        assert(verify_empty_http(&state, &s[0], NOW + 300, nonce, NOW) == PTC_ERR_OK);
    }
    assert(verify_empty_http(&state, &s[0], NOW, NONCE, NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[0], NOW + 300, nonce, NOW + 600) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s[0], NOW + 601, NONCE, NOW + 601) == PTC_ERR_OK);
    ptc_remote_auth_revoke_all(&state);
    assert(verify_empty_http(&state, &s[0], NOW + 601, NONCE, NOW + 601) == PTC_ERR_REMOTE_AUTH_REQUIRED);
}

static void test_raw_member(void)
{
    static const char expected[] = "{ \"s\":\"\\\"}\\u007b\", \"a\":[true, null, -2.1E+3, {\"payload\":{}}] }";
    char json[512];
    const char *start;
    size_t len;
    assert(snprintf(json, sizeof(json), " \r\n{\"x\":[{\"payload\":{}}],\"p\\u0061yload\": %s ,\"y\":false}\n",
        expected) > 0);
    assert(ptc_remote_extract_raw_object_member(json, "payload", &start, &len));
    assert(start == strstr(json, expected) && len == strlen(expected) && memcmp(start, expected, len) == 0);
    assert(ptc_remote_extract_raw_object_member("{\"\\ud83d\\ude00\": {}}", "\xf0\x9f\x98\x80", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{},\"p\\u0061yload\":{}}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{},\"x\":[],\"\\u0078\":0}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{},\"\\u0000\":0,\"\\u0000\":1}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":[]}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"nested\":{\"payload\":{}}}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{}} extra", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{\"x\":[1,]}}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{\"x\":\"\\uD800\"}}", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{\"x\":\"\\u12", "payload", &start, &len));
    assert(!ptc_remote_extract_raw_object_member("{\"payload\":{\"x\":01}}", "payload", &start, &len));
}

static void envelope_json(char *out, size_t capacity, const PtcRemoteEnvelopeMeta *meta,
    const Session *s, const char *payload, const char *extra)
{
    char signature[65];
    int len;
    assert(ptc_remote_compute_envelope_signature(s->key, meta, payload, strlen(payload), signature));
    len = snprintf(out, capacity,
        "{\"envelope_version\":1,\"device_id\":\"%s\",\"request_id\":\"%s\","
        "\"timestamp\":%" PRId64 ",\"nonce\":\"%s\",\"seq\":%" PRIu64 ","
        "\"expected_day_index\":%u,\"expected_rules_sha256\":\"%s\",\"payload\": %s ,\"signature\":\"%s\"%s}",
        meta->device_id, meta->request_id, meta->timestamp, meta->nonce, meta->seq,
        (unsigned int)meta->expected_day_index, meta->expected_rules_sha256, payload, signature, extra);
    assert(len > 0 && (size_t)len < capacity);
}

static PtcErrorCode verify_action(PtcRemoteAuthState *state, const Session *s, const char *envelope,
    PtcRemoteVerifiedAction *out)
{
    return ptc_remote_verify_action_envelope(state, s->id, DEVICE, DAY, HASH_A, envelope, NOW, out);
}

static void test_action_allowlist(const uint8_t lan[32])
{
#define WEEK_DAY "{\"mode\":\"limit\",\"minutes\":60}"
#define BEDTIME_DAY "{\"enabled\":false,\"start_minute\":1320,\"end_minute\":420}"
    enum { DENIED, ALLOWED, RULE_EDIT };
    static const struct {
        PtcRequestType type;
        const char *payload_fields;
        int access;
    } cases[] = {
        {PTC_REQUEST_STATUS, "", ALLOWED},
        {PTC_REQUEST_ADD_TODAY_MINUTES, "\"minutes\":10", ALLOWED},
        {PTC_REQUEST_SET_TODAY_LIMIT, "\"minutes\":120", ALLOWED},
        {PTC_REQUEST_DISABLE_TODAY_LIMIT, "", ALLOWED},
        {PTC_REQUEST_RESTORE_TODAY_POLICY, "", ALLOWED},
        {PTC_REQUEST_SKIP_BEDTIME, "\"window_instance_id\":12345", ALLOWED},
        {PTC_REQUEST_CLEAR_BEDTIME_SKIP, "\"window_instance_id\":12345", ALLOWED},
        {PTC_REQUEST_SKIP_SCHOOL, "\"window_instance_id\":274877906944", ALLOWED},
        {PTC_REQUEST_CLEAR_SCHOOL_SKIP, "\"window_instance_id\":274877906944", ALLOWED},
        {PTC_REQUEST_SKIP_EYE_CARE_BREAK, "\"break_id\":1", ALLOWED},
        {PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY, "\"expected_day_index\":2380", ALLOWED},
        {PTC_REQUEST_UPSERT_DAILY_PASSCODE, "\"id\":0,\"label\":\"Alex\",\"code\":\"11223344\",\"minutes\":30,\"enabled\":true,\"start_day_index\":2380,\"end_day_index\":0", ALLOWED},
        {PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED, "\"id\":1,\"enabled\":false", ALLOWED},
        {PTC_REQUEST_DELETE_DAILY_PASSCODE, "\"id\":1", ALLOWED},
        {PTC_REQUEST_SET_WEEKLY_TEMPLATE, "\"days\":[" WEEK_DAY "," WEEK_DAY "," WEEK_DAY "," WEEK_DAY ","
            WEEK_DAY "," WEEK_DAY "," WEEK_DAY "]", RULE_EDIT},
        {PTC_REQUEST_SET_SCHEDULED_OVERRIDE, "\"enabled\":false", RULE_EDIT},
        {PTC_REQUEST_SET_HOLIDAY_POLICY, "\"enabled\":true,\"holiday_rule\":" WEEK_DAY
            ",\"makeup_workday_rule\":" WEEK_DAY, RULE_EDIT},
        {PTC_REQUEST_SET_AUTONOMY_POLICY, "\"daily_buffer_minutes\":10", RULE_EDIT},
        {PTC_REQUEST_SET_BEDTIME_POLICY,
            "\"bedtime_enabled\":false,\"bedtime_days\":[" BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY ","
            BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "," BEDTIME_DAY "],"
            "\"bedtime_calendar_enabled\":false,\"bedtime_holiday_mode\":\"inherit\","
            "\"bedtime_makeup_mode\":\"inherit\",\"bedtime_scheduled_present\":false,\"activation\":\"next_window\"", RULE_EDIT},
        {PTC_REQUEST_SET_SCHOOL_POLICY, "\"school\":{\"enabled\":false,\"pause_on_holidays\":false,"
            "\"days\":[[],[],[],[],[],[],[]],\"date\":{\"mode\":0,\"start\":0,\"end\":0,\"windows\":[]}}", RULE_EDIT},
        {PTC_REQUEST_SET_EYE_CARE_POLICY, "\"enabled\":true,\"play_minutes\":30,\"rest_minutes\":5", RULE_EDIT},
        {PTC_REQUEST_SET_DOCK_POLICY, "\"force_docked\":false,\"undocked_limit_enabled\":false,"
            "\"undocked_daily_minutes\":30", RULE_EDIT},
        {PTC_REQUEST_COMPLETE_SETUP, "", DENIED},
        {PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT, "", DENIED},
        {PTC_REQUEST_CREATE_CONFIG_BACKUP, "", DENIED},
        {PTC_REQUEST_RESTORE_CONFIG_BACKUP, "\"groups\":1,\"stage_id\":\"staged\",\"sha256\":\"" HASH_A "\"", DENIED},
        {PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR, "\"file_name\":\"calendar.json\",\"sha256\":\"" HASH_A "\"", DENIED},
        {PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR, "\"option_id\":\"JP\",\"catalog_sha256\":\"" HASH_A "\"", ALLOWED},
        {PTC_REQUEST_ISSUE_OFFLINE_CODE, "\"day_index\":2380,\"minutes\":30,\"count\":2", ALLOWED},
        {PTC_REQUEST_LOG_ACTIVITY, "\"action\":\"grant_local_issue\",\"minutes\":15", DENIED},
        {PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS, "\"official_setting_confirmed\":true,\"overlay_risk_accepted\":true,"
            "\"confirmation_version\":1,\"environment_fingerprint\":\"" HASH_A "\"", DENIED},
        {PTC_REQUEST_DISABLE_BEDTIME, "", DENIED},
        {PTC_REQUEST_OFFLINE_CODE, "\"code\":\"ABCD-EFGH\"", DENIED},
        {PTC_REQUEST_PREVIEW_OFFLINE_CODE, "\"code\":\"ABCD-EFGH\"", DENIED},
        {PTC_REQUEST_CLEAR_REDEMPTION_HISTORY, "", DENIED},
        {PTC_REQUEST_CLEAR_ACTIVITY_HISTORY, "", DENIED},
        {PTC_REQUEST_CLAIM_DAILY_BUFFER, "", DENIED},
        {PTC_REQUEST_OVERLAY_READY, "\"release_id\":\"test\",\"boot_id\":\"test\","
            "\"environment_fingerprint\":\"" HASH_A "\"", DENIED},
        {PTC_REQUEST_RETRY_SETUP_RELEASE, "", DENIED},
    };
#undef BEDTIME_DAY
#undef WEEK_DAY
    PtcRemoteAuthState state;
    PtcRemoteVerifiedAction out;
    Session s;
    PtcRemoteEnvelopeMeta meta = {DEVICE, "req-1", NOW, NULL, 0, 0, ""};
    char raw[2048], payload[1024], nonce[17];
    unsigned int i;
    int type;
    ptc_remote_auth_init(&state);
    s = open_session(&state, lan, 0, NOW);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const char *name = ptc_request_type_name(cases[i].type);
        int len = snprintf(payload, sizeof(payload),
            "{\"version\":1,\"request_id\":\"req-1\",\"type\":\"%s\",\"created_at\":1,\"payload\":{%s}",
            name, cases[i].payload_fields);
        PtcErrorCode expected = cases[i].access == DENIED ? PTC_ERR_REMOTE_REQUEST_FORBIDDEN : PTC_ERR_OK;
        PtcErrorCode actual;
        assert(len > 0 && (size_t)len + sizeof(",\"expected_rules_sha256\":\"" HASH_A "\"}") <= sizeof(payload));
        assert(snprintf(nonce, sizeof(nonce), "%016x", i) == 16);
        meta.seq = i + 1u;
        meta.nonce = nonce;
        meta.expected_rules_sha256 = "";
        strcpy(payload + len, "}");
        if (cases[i].access == RULE_EDIT) {
            meta.expected_rules_sha256 = HASH_A;
            envelope_json(raw, sizeof(raw), &meta, &s, payload, "");
            assert(verify_action(&state, &s, raw, &out) == PTC_ERR_BAD_REQUEST);
            strcpy(payload + len, ",\"expected_rules_sha256\":\"\"}");
            envelope_json(raw, sizeof(raw), &meta, &s, payload, "");
            assert(verify_action(&state, &s, raw, &out) == PTC_ERR_BAD_REQUEST);
            strcpy(payload + len, ",\"expected_rules_sha256\":\"" HASH_A_UPPER "\"}");
            meta.expected_rules_sha256 = "";
            envelope_json(raw, sizeof(raw), &meta, &s, payload, "");
            assert(verify_action(&state, &s, raw, &out) == PTC_ERR_BAD_REQUEST);
            meta.expected_rules_sha256 = HASH_B;
            envelope_json(raw, sizeof(raw), &meta, &s, payload, "");
            assert(verify_action(&state, &s, raw, &out) == PTC_ERR_BAD_REQUEST);
            meta.expected_rules_sha256 = HASH_A;
        }
        envelope_json(raw, sizeof(raw), &meta, &s, payload, "");
        actual = verify_action(&state, &s, raw, &out);
        if (actual != expected) fprintf(stderr, "%s: got %d, expected %d\n", name, actual, expected);
        assert(actual == expected);
        if (cases[i].access != DENIED) {
            assert(out.request.type == cases[i].type);
            assert(strcmp(out.payload_json, payload) == 0);
        }
    }
    for (type = -1; type <= 60; ++type) {
        int access = DENIED;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            if ((int)cases[i].type == type) access = cases[i].access;
        }
        assert(ptc_remote_request_allowed_lan_v1((PtcRequestType)type) == (access != DENIED));
        assert(ptc_remote_request_requires_rules_hash((PtcRequestType)type) == (access == RULE_EDIT));
    }
}

static void replace_fragment(char *text, const char *old, const char *new_text)
{
    size_t len = strlen(new_text);
    char *p = strstr(text, old);
    assert(p && len == strlen(old));
    memcpy(p, new_text, len);
}

static void test_action_validation(const uint8_t lan[32])
{
    PtcRemoteAuthState state;
    PtcRemoteVerifiedAction out;
    Session s;
    PtcRemoteEnvelopeMeta meta = {DEVICE, "req-1", NOW, NONCE, 42, DAY, HASH_A_UPPER};
    char envelope[PTC_IPC_MAX_REQUEST_SIZE + 1024u];
    char padded[PTC_IPC_MAX_REQUEST_SIZE + 2u];
    const size_t prefix_len = strlen(STATUS_JSON) - 1u;
    ptc_remote_auth_init(&state);
    s = open_session(&state, lan, 0, NOW);

    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, ",\"p\\u0061yload\":{}");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, ",\"unsigned_extra\":0");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    replace_fragment(envelope, "\"envelope_version\":1", "\"envelope_version\":2");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    replace_fragment(envelope, "\"seq\":42", "\"seq\":.4");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    replace_fragment(envelope, "\"expected_day_index\":2380", "\"expected_day_index\":2e03");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    replace_fragment(envelope, "\"status\"", "\"stAtus\"");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_AUTH_INVALID);
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    replace_fragment(envelope, "{ \"version\"", "{\t\"version\"");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_AUTH_INVALID);

    meta.device_id = "other-device";
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_AUTH_INVALID);
    meta.device_id = DEVICE;
    meta.request_id = "mismatched";
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    meta.request_id = "req-1";
    envelope_json(envelope, sizeof(envelope), &meta, &s,
        "{\"version\":1,\"request_id\":\"req-1\",\"fake\":{\"type\":\"status\"},"
        "\"type\":\"complete_setup\",\"created_at\":1,\"payload\":{}}", "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    envelope_json(envelope, sizeof(envelope), &meta, &s, "{}", "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);

    meta.timestamp = NOW - 301;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    meta.timestamp = NOW + 300;
    meta.seq = 0;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    meta.seq = 42;
    meta.expected_day_index = DAY + 1u;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REQUEST_EXPIRED);
    meta.expected_day_index = DAY;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(ptc_remote_verify_action_envelope(&state, s.id, DEVICE, DAY, NULL, envelope, NOW, &out) ==
        PTC_ERR_STORAGE_READ_FAILED);
    assert(ptc_remote_verify_action_envelope(&state, s.id, DEVICE, DAY, "", envelope, NOW, &out) ==
        PTC_ERR_STORAGE_READ_FAILED);
    meta.expected_rules_sha256 = HASH_B;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_RULES_CONFLICT);
    assert(snprintf(padded, sizeof(padded), "%.*s,\"expected_rules_sha256\":\"" HASH_A "\"}",
        (int)prefix_len, STATUS_JSON) > 0);
    envelope_json(envelope, sizeof(envelope), &meta, &s, padded, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    meta.expected_rules_sha256 = "";
    envelope_json(envelope, sizeof(envelope), &meta, &s, padded, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    meta.expected_rules_sha256 = HASH_A_UPPER;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_OK);
    assert(out.request.type == PTC_REQUEST_STATUS && strcmp(out.payload_json, STATUS_JSON) == 0);
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s, NOW, NONCE, NOW) == PTC_ERR_REMOTE_REPLAY_DETECTED);

    meta.seq = 43;
    meta.nonce = NONCE_UPPER;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    meta.seq = 41;
    meta.nonce = "0000000000000001";
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);
    assert(verify_empty_http(&state, &s, NOW, meta.nonce, NOW) == PTC_ERR_OK);
    meta.seq = UINT64_MAX;
    envelope_json(envelope, sizeof(envelope), &meta, &s, STATUS_JSON, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_REPLAY_DETECTED);

    meta.nonce = "0000000000000002";
    meta.seq = 43;
    envelope_json(envelope, sizeof(envelope), &meta, &s, padded, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_OK);
    assert(strcmp(out.request.expected_rules_sha256, HASH_A) == 0);
    meta.nonce = "0000000000000003";
    meta.seq = UINT64_MAX;
    memcpy(padded, STATUS_JSON, prefix_len);
    memset(padded + prefix_len, ' ', sizeof(padded) - prefix_len);
    padded[PTC_IPC_MAX_REQUEST_SIZE] = '}';
    padded[PTC_IPC_MAX_REQUEST_SIZE + 1u] = '\0';
    envelope_json(envelope, sizeof(envelope), &meta, &s, padded, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_BAD_REQUEST);
    padded[PTC_IPC_MAX_REQUEST_SIZE - 1u] = '}';
    padded[PTC_IPC_MAX_REQUEST_SIZE] = '\0';
    envelope_json(envelope, sizeof(envelope), &meta, &s, padded, "");
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_OK);
    assert(strcmp(out.payload_json, padded) == 0);
    ptc_remote_auth_revoke_all(&state);
    assert(verify_action(&state, &s, envelope, &out) == PTC_ERR_REMOTE_AUTH_REQUIRED);
}

static void decode_hex32(const char *hex, uint8_t out[32])
{
    unsigned int i;
    for (i = 0; i < 32u; ++i) {
        unsigned int byte = 0;
        assert(sscanf(hex + i * 2u, "%2x", &byte) == 1);
        out[i] = (uint8_t)byte;
    }
}

static void test_pin_session(const uint8_t lan[32])
{
    static const uint8_t salt[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    static const char max_pin[65] = "0123456789012345678901234567890123456789012345678901234567890123";
    static const char over_pin[66] = "01234567890123456789012345678901234567890123456789012345678901234";
    static const int64_t lock_steps[] = {60, 300, 900, 1800, 1800};
    PtcRemoteAuthState state;
    char pin_hash[65], key_hex[65], sig[65];
    uint8_t rand_bytes[48];
    Session paired[2], pin_s[3];
    int64_t now = NOW, expires = 0, retry = 0;
    unsigned int i;

    assert(!ptc_remote_pin_valid(NULL) && !ptc_remote_pin_valid("") && !ptc_remote_pin_valid("110") &&
        !ptc_remote_pin_valid("123") && !ptc_remote_pin_valid("12a4") && !ptc_remote_pin_valid(over_pin));
    assert(ptc_remote_pin_valid("1234") && ptc_remote_pin_valid(max_pin));
    assert(!ptc_remote_compute_pin_hash("", salt, pin_hash));
    assert(ptc_remote_compute_pin_hash("1234", salt, pin_hash));
    assert(strlen(pin_hash) == 64u);

    ptc_remote_auth_init(&state);
    for (i = 0; i < sizeof(rand_bytes); ++i) rand_bytes[i] = (uint8_t)(0x20u + i);
    assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "110", now, rand_bytes,
        pin_s[0].id, key_hex, &expires, &retry) == PTC_ERR_BAD_REQUEST);
    assert(state.pin_failed_attempts == 0 && retry == 0);

    for (i = 0; i < 2u; ++i) {
        assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "9999", now, rand_bytes,
            pin_s[0].id, key_hex, &expires, &retry) == PTC_ERR_REMOTE_AUTH_INVALID && retry == 0);
    }
    for (i = 0; i < sizeof(lock_steps) / sizeof(lock_steps[0]); ++i) {
        assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "9999", now, rand_bytes,
            pin_s[0].id, key_hex, &expires, &retry) == PTC_ERR_REMOTE_AUTH_LOCKED);
        assert(retry == lock_steps[i]);
        assert(ptc_remote_auth_pin_is_locked(&state, now + lock_steps[i] - 1, &retry) && retry == 1);
        assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "1234",
            now + lock_steps[i] - 1, rand_bytes, pin_s[0].id, key_hex, &expires, &retry) ==
            PTC_ERR_REMOTE_AUTH_LOCKED && retry == 1);
        /* Independent PIN lockout must not lock out paired remote_secret handshakes. */
        paired[0] = open_session(&state, lan, (unsigned char)(10u + i), now + lock_steps[i] - 1);
        assert(paired[0].id[0] != '\0');
        now += lock_steps[i];
    }

    assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, now + 120, "1234", now, rand_bytes,
        pin_s[0].id, key_hex, &expires, &retry) == PTC_ERR_REMOTE_AUTH_LOCKED && retry == 120);
    now += 120;
    assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "1234", now, rand_bytes,
        pin_s[0].id, key_hex, &expires, &retry) == PTC_ERR_OK);
    assert(state.pin_failed_attempts == 0 && state.pin_locked_until == 0 && expires == now + PTC_REMOTE_SESSION_TTL);
    decode_hex32(key_hex, pin_s[0].key);
    assert(ptc_remote_compute_http_signature(pin_s[0].key, "GET", PATH, now, NONCE, NULL, 0, sig));
    assert(ptc_remote_auth_verify_http(&state, pin_s[0].id, "GET", PATH, now, NONCE, NULL, 0, sig, now, NULL) ==
        PTC_ERR_OK);

    ptc_remote_auth_init(&state);
    paired[0] = open_session(&state, lan, 1, now);
    paired[1] = open_session(&state, lan, 2, now);
    for (i = 0; i < 3u; ++i) {
        rand_bytes[0] = (uint8_t)(0x40u + i);
        assert(ptc_remote_auth_create_pin_session(&state, pin_hash, salt, 0, "1234", now, rand_bytes,
            pin_s[i].id, key_hex, &expires, &retry) == PTC_ERR_OK);
        decode_hex32(key_hex, pin_s[i].key);
    }
    assert(verify_empty_http(&state, &pin_s[0], now, "0000000000000010", now) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(verify_empty_http(&state, &pin_s[1], now, "0000000000000011", now) == PTC_ERR_OK);
    assert(verify_empty_http(&state, &pin_s[2], now, "0000000000000012", now) == PTC_ERR_OK);
    assert(verify_empty_http(&state, &paired[0], now, "0000000000000013", now) == PTC_ERR_OK);
    assert(verify_empty_http(&state, &paired[1], now, "0000000000000014", now) == PTC_ERR_OK);

    ptc_remote_auth_revoke_pin_sessions(&state);
    assert(verify_empty_http(&state, &pin_s[1], now, "0000000000000015", now) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(verify_empty_http(&state, &pin_s[2], now, "0000000000000016", now) == PTC_ERR_REMOTE_AUTH_REQUIRED);
    assert(verify_empty_http(&state, &paired[0], now, "0000000000000017", now) == PTC_ERR_OK);
    assert(verify_empty_http(&state, &paired[1], now, "0000000000000018", now) == PTC_ERR_OK);
}

int main(void)
{
    uint8_t lan[32];
    test_crypto_and_constants();
    assert(ptc_remote_derive_lan_key(SECRET, DEVICE, lan));
    test_challenge_and_lock(lan);
    test_http(lan);
    test_raw_member();
    test_action_allowlist(lan);
    test_action_validation(lan);
    test_pin_session(lan);
    puts("PASS: remote auth");
    return 0;
}
