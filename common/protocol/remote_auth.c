#include "remote_auth.h"
#include "json_view.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "../security/credential_policy.h"

static int hex_digit(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static bool hex_valid(const char *text, size_t min, size_t max)
{
    size_t len = 0;
    if (!text) return false;
    while (text[len]) {
        if (len == max || hex_digit((unsigned char)text[len]) < 0) return false;
        ++len;
    }
    return len >= min;
}

static bool decode_hex(const char *text, uint8_t *bytes, size_t len)
{
    size_t i;
    if (!hex_valid(text, len * 2u, len * 2u)) return false;
    for (i = 0; i < len; ++i) {
        bytes[i] = (uint8_t)(hex_digit((unsigned char)text[i * 2u]) * 16 +
            hex_digit((unsigned char)text[i * 2u + 1u]));
    }
    return true;
}

static bool digest_equal(const char *a, const char *b)
{
    uint8_t a_bytes[32], b_bytes[32];
    return decode_hex(a, a_bytes, sizeof(a_bytes)) &&
        decode_hex(b, b_bytes, sizeof(b_bytes)) &&
        ptc_remote_ct_equal(a_bytes, b_bytes, sizeof(a_bytes));
}

bool ptc_remote_secret_valid(const char *secret)
{
    return hex_valid(secret, 32u, 64u) && !ptc_grant_secret_is_demo(secret);
}

bool ptc_remote_port_valid(uint32_t port)
{
    return port >= 1024u && port <= 65535u;
}

bool ptc_remote_pin_valid(const char *pin)
{
    size_t len = 0;
    if (!pin) return false;
    while (pin[len]) {
        if (len == PTC_REMOTE_PIN_MAX_LEN || pin[len] < '0' || pin[len] > '9') return false;
        ++len;
    }
    return len >= PTC_REMOTE_PIN_MIN_LEN;
}

static void clear_secret_bytes(void *buffer, size_t size)
{
    volatile unsigned char *p = buffer;
    while (size--) *p++ = 0;
}

bool ptc_remote_compute_pin_hash(const char *pin, const uint8_t salt[16], char out_hex[65])
{
    static const uint8_t domain[] = {'P', 'T', 'C', '-', 'P', 'I', 'N', '1'};
    uint8_t msg[sizeof(domain) + 16u];
    uint8_t digest[PTC_SHA256_DIGEST_SIZE];
    bool ok;
    if (!pin || !*pin || !salt || !out_hex) return false;
    memcpy(msg, domain, sizeof(domain));
    memcpy(msg + sizeof(domain), salt, 16u);
    ptc_hmac_sha256((const uint8_t *)pin, strlen(pin), msg, sizeof(msg), digest);
    ok = ptc_hex_from_random(digest, sizeof(digest), out_hex, 65u);
    clear_secret_bytes(msg, sizeof(msg));
    clear_secret_bytes(digest, sizeof(digest));
    return ok;
}

bool ptc_remote_ct_equal(const uint8_t *a, const uint8_t *b, size_t len)
{
    volatile uint8_t diff = 0;
    size_t i;
    if (len && (!a || !b)) return false;
    for (i = 0; i < len; ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}

bool ptc_remote_sha256_hex(const uint8_t *data, size_t len, char out_hex[65])
{
    PtcSha256Ctx ctx;
    uint8_t digest[32];
    if ((!data && len) || !out_hex) return false;
    ptc_sha256_init(&ctx);
    ptc_sha256_update(&ctx, data, len);
    ptc_sha256_final(&ctx, digest);
    return ptc_hex_from_random(digest, sizeof(digest), out_hex, 65u);
}

static bool hmac_hex(const uint8_t key[32], const char *message, size_t capacity,
    int written, char out_hex[65])
{
    uint8_t digest[32];
    if (!key || !out_hex || written < 0 || (size_t)written >= capacity) return false;
    ptc_hmac_sha256(key, 32u, (const uint8_t *)message, (size_t)written, digest);
    return ptc_hex_from_random(digest, sizeof(digest), out_hex, 65u);
}

bool ptc_remote_derive_lan_key(const char *remote_secret, const char *device_id, uint8_t out_key[32])
{
    static const char prefix[] = "playwise:remote:lan:v1:";
    char message[sizeof(prefix) + PTC_DEVICE_ID_MAX_LEN];
    int written;
    if (!out_key || !ptc_remote_secret_valid(remote_secret) || !ptc_device_id_valid(device_id))
        return false;
    written = snprintf(message, sizeof(message), "%s%s", prefix, device_id);
    if (written < 0 || (size_t)written >= sizeof(message)) return false;
    ptc_hmac_sha256((const uint8_t *)remote_secret, strlen(remote_secret),
        (const uint8_t *)message, (size_t)written, out_key);
    return true;
}

bool ptc_remote_compute_session_proof(const uint8_t lan_key[32], const char *device_id,
    const char *challenge_id, const char *challenge, const char *client_nonce, char out_hex[65])
{
    char message[sizeof("session::::") + PTC_DEVICE_ID_MAX_LEN + 3u * 32u];
    int written;
    if (!ptc_device_id_valid(device_id) || !hex_valid(challenge_id, 32u, 32u) ||
        !hex_valid(challenge, 32u, 32u) || !hex_valid(client_nonce, 16u, 32u)) return false;
    written = snprintf(message, sizeof(message), "session:%s:%s:%s:%s",
        device_id, challenge_id, challenge, client_nonce);
    return hmac_hex(lan_key, message, sizeof(message), written, out_hex);
}

bool ptc_remote_derive_session_key(const uint8_t lan_key[32], const char *session_id,
    const char *challenge, const char *client_nonce, uint8_t out_key[32])
{
    char message[sizeof("skey:::") + 3u * 32u];
    int written;
    if (!lan_key || !out_key || !hex_valid(session_id, 32u, 32u) ||
        !hex_valid(challenge, 32u, 32u) || !hex_valid(client_nonce, 16u, 32u)) return false;
    written = snprintf(message, sizeof(message), "skey:%s:%s:%s", session_id, challenge, client_nonce);
    if (written < 0 || (size_t)written >= sizeof(message)) return false;
    ptc_hmac_sha256(lan_key, 32u, (const uint8_t *)message, (size_t)written, out_key);
    return true;
}

static bool http_component_valid(const char *value, size_t limit)
{
    size_t len = 0;
    if (!value || !*value) return false;
    while (value[len]) {
        if (len == limit || value[len] == '\n' || value[len] == '\r') return false;
        ++len;
    }
    return true;
}

bool ptc_remote_compute_http_signature(const uint8_t session_key[32], const char *method,
    const char *path, int64_t timestamp, const char *nonce, const uint8_t *body,
    size_t body_len, char out_hex[65])
{
    char body_hash[65];
    char message[PTC_REMOTE_HTTP_METHOD_MAX_LEN + PTC_REMOTE_HTTP_PATH_MAX_LEN + 4u + 20u + 16u + 65u];
    int written;
    if (!http_component_valid(method, PTC_REMOTE_HTTP_METHOD_MAX_LEN) ||
        !http_component_valid(path, PTC_REMOTE_HTTP_PATH_MAX_LEN) ||
        !hex_valid(nonce, 16u, 16u) || !ptc_remote_sha256_hex(body, body_len, body_hash)) return false;
    written = snprintf(message, sizeof(message), "%s\n%s\n%" PRId64 "\n%s\n%s",
        method, path, timestamp, nonce, body_hash);
    return hmac_hex(session_key, message, sizeof(message), written, out_hex);
}

static bool rules_hash_valid(const char *value)
{
    return value && (!*value || hex_valid(value, 64u, 64u));
}

bool ptc_remote_compute_envelope_signature(const uint8_t session_key[32],
    const PtcRemoteEnvelopeMeta *meta, const char *payload_raw, size_t payload_raw_len,
    char out_hex[65])
{
    char payload_hash[65];
    char message[sizeof("env:v1\n\n\n\n\n\n\n\n") + PTC_DEVICE_ID_MAX_LEN + 79u +
        20u + 16u + 20u + 5u + 64u + 64u];
    int written;
    if (!meta || !ptc_device_id_valid(meta->device_id) || !ptc_request_id_is_valid(meta->request_id) ||
        !hex_valid(meta->nonce, 16u, 16u) || !rules_hash_valid(meta->expected_rules_sha256) ||
        !ptc_remote_sha256_hex((const uint8_t *)payload_raw, payload_raw_len, payload_hash)) return false;
    written = snprintf(message, sizeof(message),
        "env:v1\n%s\n%s\n%" PRId64 "\n%s\n%" PRIu64 "\n%u\n%s\n%s",
        meta->device_id, meta->request_id, meta->timestamp, meta->nonce, meta->seq,
        (unsigned int)meta->expected_day_index, meta->expected_rules_sha256, payload_hash);
    return hmac_hex(session_key, message, sizeof(message), written, out_hex);
}

void ptc_remote_auth_init(PtcRemoteAuthState *state)
{
    if (state) memset(state, 0, sizeof(*state));
}

void ptc_remote_auth_revoke_all(PtcRemoteAuthState *state)
{
    if (!state) return;
    memset(state->challenges, 0, sizeof(state->challenges));
    memset(state->sessions, 0, sizeof(state->sessions));
    memset(state->nonces, 0, sizeof(state->nonces));
}

void ptc_remote_auth_revoke_pin_sessions(PtcRemoteAuthState *state)
{
    size_t i;
    if (!state) return;
    for (i = 0; i < PTC_REMOTE_SESSION_SLOTS; ++i) {
        if (state->sessions[i].from_pin) memset(&state->sessions[i], 0, sizeof(state->sessions[i]));
    }
}

static int64_t deadline(int64_t now, int64_t ttl)
{
    return now > INT64_MAX - ttl ? INT64_MAX : now + ttl;
}

static int64_t remaining_seconds(int64_t until, int64_t now)
{
    uint64_t remaining;
    if (now >= until) return 0;
    remaining = (uint64_t)until - (uint64_t)now;
    return remaining > (uint64_t)INT64_MAX ? INT64_MAX : (int64_t)remaining;
}

bool ptc_remote_auth_is_locked(const PtcRemoteAuthState *state, int64_t now, int64_t *retry_after_out)
{
    bool locked = state && state->failed_attempts >= PTC_REMOTE_MAX_AUTH_FAILURES &&
        now < state->locked_until;
    if (retry_after_out) *retry_after_out = locked ? remaining_seconds(state->locked_until, now) : 0;
    return locked;
}

bool ptc_remote_auth_pin_is_locked(const PtcRemoteAuthState *state, int64_t now, int64_t *retry_after_out)
{
    bool locked = state && state->pin_failed_attempts >= PTC_REMOTE_PIN_LOCK_THRESHOLD &&
        now < state->pin_locked_until;
    if (retry_after_out) *retry_after_out = locked ? remaining_seconds(state->pin_locked_until, now) : 0;
    return locked;
}

PtcErrorCode ptc_remote_auth_issue_challenge(PtcRemoteAuthState *state, int64_t now,
    const uint8_t rand_bytes[32], char challenge_id_out[33], char challenge_out[33],
    int64_t *expires_at_out)
{
    PtcRemoteChallenge challenge = {0};
    size_t i, slot = PTC_REMOTE_CHALLENGE_SLOTS;
    if (!state || !rand_bytes || !challenge_id_out || !challenge_out ||
        now > INT64_MAX - PTC_REMOTE_CHALLENGE_TTL) return PTC_ERR_BAD_REQUEST;
    ptc_hex_from_random(rand_bytes, 16u, challenge.id, sizeof(challenge.id));
    ptc_hex_from_random(rand_bytes + 16u, 16u, challenge.value, sizeof(challenge.value));
    challenge.expires_at = now + PTC_REMOTE_CHALLENGE_TTL;
    for (i = 0; i < PTC_REMOTE_CHALLENGE_SLOTS; ++i) {
        const PtcRemoteChallenge *entry = &state->challenges[i];
        bool same_id = strcmp(entry->id, challenge.id) == 0;
        if (!entry->id[0] || now >= entry->expires_at) {
            if (same_id || slot == PTC_REMOTE_CHALLENGE_SLOTS) slot = i;
        } else if (same_id) {
            return PTC_ERR_REMOTE_AUTH_INVALID;
        }
    }
    if (slot == PTC_REMOTE_CHALLENGE_SLOTS) slot = 0;
    /* Keep issuance order even when several challenges share the same timestamp. */
    memmove(&state->challenges[slot], &state->challenges[slot + 1u],
        (PTC_REMOTE_CHALLENGE_SLOTS - slot - 1u) * sizeof(challenge));
    state->challenges[PTC_REMOTE_CHALLENGE_SLOTS - 1u] = challenge;
    memcpy(challenge_id_out, challenge.id, sizeof(challenge.id));
    memcpy(challenge_out, challenge.value, sizeof(challenge.value));
    if (expires_at_out) *expires_at_out = challenge.expires_at;
    return PTC_ERR_OK;
}

static PtcRemoteSession *find_session(PtcRemoteAuthState *state, const char *id, int64_t now)
{
    size_t i;
    if (!state || !hex_valid(id, 32u, 32u)) return NULL;
    for (i = 0; i < PTC_REMOTE_SESSION_SLOTS; ++i) {
        PtcRemoteSession *session = &state->sessions[i];
        if (session->id[0] && now < session->expires_at && strcmp(session->id, id) == 0)
            return session;
    }
    return NULL;
}

static PtcErrorCode record_auth_failure(PtcRemoteAuthState *state, int64_t now, int64_t *retry_after)
{
    if (++state->failed_attempts < PTC_REMOTE_MAX_AUTH_FAILURES) return PTC_ERR_REMOTE_AUTH_INVALID;
    state->locked_until = deadline(now, PTC_REMOTE_LOCK_TTL);
    ptc_remote_auth_is_locked(state, now, retry_after);
    return PTC_ERR_REMOTE_AUTH_LOCKED;
}

PtcErrorCode ptc_remote_auth_exchange_session(PtcRemoteAuthState *state,
    const uint8_t lan_key[32], const char *expected_device_id, const char *device_id,
    const char *challenge_id, const char *client_nonce, const char *proof_hex, int64_t now,
    const uint8_t rand_session_bytes[16], char session_id_out[33], int64_t *expires_at_out,
    int64_t *retry_after_out)
{
    PtcRemoteSession session = {0};
    PtcRemoteChallenge challenge = {0};
    char expected_proof[65];
    size_t i, slot;
    if (ptc_remote_auth_is_locked(state, now, retry_after_out)) return PTC_ERR_REMOTE_AUTH_LOCKED;
    if (!state || !lan_key || !ptc_device_id_valid(expected_device_id) || !rand_session_bytes ||
        !session_id_out || now > INT64_MAX - PTC_REMOTE_SESSION_TTL) return PTC_ERR_BAD_REQUEST;
    if (state->failed_attempts >= PTC_REMOTE_MAX_AUTH_FAILURES) {
        state->failed_attempts = 0;
        state->locked_until = 0;
    }
    if (!hex_valid(challenge_id, 32u, 32u)) return PTC_ERR_REMOTE_CHALLENGE_EXPIRED;
    for (i = 0; i < PTC_REMOTE_CHALLENGE_SLOTS; ++i) {
        PtcRemoteChallenge *entry = &state->challenges[i];
        if (strcmp(entry->id, challenge_id) == 0) {
            challenge = *entry;
            memset(entry, 0, sizeof(*entry));
            break;
        }
    }
    if (!challenge.id[0] || now >= challenge.expires_at) return PTC_ERR_REMOTE_CHALLENGE_EXPIRED;
    if (!device_id || strcmp(expected_device_id, device_id) != 0 ||
        !ptc_remote_compute_session_proof(lan_key, device_id, challenge.id, challenge.value,
            client_nonce, expected_proof) || !digest_equal(expected_proof, proof_hex))
        return record_auth_failure(state, now, retry_after_out);

    ptc_hex_from_random(rand_session_bytes, 16u, session.id, sizeof(session.id));
    if (find_session(state, session.id, now)) return PTC_ERR_REMOTE_AUTH_INVALID;
    if (!ptc_remote_derive_session_key(lan_key, session.id, challenge.value, client_nonce, session.key))
        return PTC_ERR_REMOTE_AUTH_INVALID;
    session.expires_at = now + PTC_REMOTE_SESSION_TTL;
    for (slot = 0; slot < PTC_REMOTE_SESSION_SLOTS; ++slot) {
        if (!state->sessions[slot].id[0] || now >= state->sessions[slot].expires_at) break;
    }
    if (slot == PTC_REMOTE_SESSION_SLOTS) slot = 0;
    memmove(&state->sessions[slot], &state->sessions[slot + 1u],
        (PTC_REMOTE_SESSION_SLOTS - slot - 1u) * sizeof(session));
    state->sessions[PTC_REMOTE_SESSION_SLOTS - 1u] = session;
    state->failed_attempts = 0;
    memcpy(session_id_out, session.id, sizeof(session.id));
    if (expires_at_out) *expires_at_out = session.expires_at;
    return PTC_ERR_OK;
}

static PtcErrorCode record_pin_failure(PtcRemoteAuthState *state, int64_t now, int64_t *retry_after)
{
    static const int64_t delays[] = {60, 300, 900, 1800};
    unsigned int step;
    int64_t delay;
    if (state->pin_failed_attempts < 1000u) ++state->pin_failed_attempts;
    if (state->pin_failed_attempts < PTC_REMOTE_PIN_LOCK_THRESHOLD) return PTC_ERR_REMOTE_AUTH_INVALID;
    step = state->pin_failed_attempts - PTC_REMOTE_PIN_LOCK_THRESHOLD;
    if (step >= sizeof(delays) / sizeof(delays[0])) step = (unsigned int)(sizeof(delays) / sizeof(delays[0]) - 1u);
    delay = delays[step];
    state->pin_locked_until = deadline(now, delay);
    if (retry_after) *retry_after = remaining_seconds(state->pin_locked_until, now);
    return PTC_ERR_REMOTE_AUTH_LOCKED;
}

PtcErrorCode ptc_remote_auth_create_pin_session(PtcRemoteAuthState *state,
    const char *expected_pin_hash_hex, const uint8_t pin_salt[16], int64_t device_cooldown_until,
    const char *pin, int64_t now, const uint8_t rand_bytes[48], char session_id_out[33],
    char session_key_hex_out[65], int64_t *expires_at_out, int64_t *retry_after_out)
{
    PtcRemoteSession session = {0};
    char actual_hash[65];
    int64_t mem_rem = 0, dev_rem = 0, rem;
    size_t i, slot = PTC_REMOTE_SESSION_SLOTS, first_pin = PTC_REMOTE_SESSION_SLOTS, pin_count = 0;
    if (retry_after_out) *retry_after_out = 0;
    if (!state || !hex_valid(expected_pin_hash_hex, 64u, 64u) || !pin_salt || !rand_bytes ||
        !session_id_out || !session_key_hex_out || now > INT64_MAX - PTC_REMOTE_SESSION_TTL)
        return PTC_ERR_BAD_REQUEST;
    (void)ptc_remote_auth_pin_is_locked(state, now, &mem_rem);
    dev_rem = remaining_seconds(device_cooldown_until, now);
    rem = mem_rem > dev_rem ? mem_rem : dev_rem;
    if (rem > 0) {
        if (retry_after_out) *retry_after_out = rem;
        return PTC_ERR_REMOTE_AUTH_LOCKED;
    }
    if (!ptc_remote_pin_valid(pin)) return PTC_ERR_BAD_REQUEST;
    if (!ptc_remote_compute_pin_hash(pin, pin_salt, actual_hash)) return PTC_ERR_BAD_REQUEST;
    bool matches = digest_equal(expected_pin_hash_hex, actual_hash);
    clear_secret_bytes(actual_hash, sizeof(actual_hash));
    if (!matches) return record_pin_failure(state, now, retry_after_out);

    ptc_hex_from_random(rand_bytes, 16u, session.id, sizeof(session.id));
    if (find_session(state, session.id, now)) return PTC_ERR_REMOTE_AUTH_INVALID;
    memcpy(session.key, rand_bytes + 16u, sizeof(session.key));
    if (!ptc_hex_from_random(session.key, sizeof(session.key), session_key_hex_out, 65u)) {
        clear_secret_bytes(&session, sizeof(session));
        return PTC_ERR_REMOTE_AUTH_INVALID;
    }
    session.expires_at = now + PTC_REMOTE_SESSION_TTL;
    session.from_pin = true;

    for (i = 0; i < PTC_REMOTE_SESSION_SLOTS; ++i) {
        const PtcRemoteSession *entry = &state->sessions[i];
        bool active = entry->id[0] && now < entry->expires_at;
        if (!active && slot == PTC_REMOTE_SESSION_SLOTS) slot = i;
        if (active && entry->from_pin) {
            if (first_pin == PTC_REMOTE_SESSION_SLOTS) first_pin = i;
            ++pin_count;
        }
    }
    /* Cap PIN sessions so temporary browser logins cannot evict paired devices. */
    if (pin_count >= PTC_REMOTE_PIN_SESSION_SLOTS) slot = first_pin;
    else if (slot == PTC_REMOTE_SESSION_SLOTS)
        slot = first_pin < PTC_REMOTE_SESSION_SLOTS ? first_pin : 0u;
    memmove(&state->sessions[slot], &state->sessions[slot + 1u],
        (PTC_REMOTE_SESSION_SLOTS - slot - 1u) * sizeof(session));
    state->sessions[PTC_REMOTE_SESSION_SLOTS - 1u] = session;
    state->pin_failed_attempts = 0;
    state->pin_locked_until = 0;
    memcpy(session_id_out, session.id, sizeof(session.id));
    if (expires_at_out) *expires_at_out = session.expires_at;
    clear_secret_bytes(&session, sizeof(session));
    return PTC_ERR_OK;
}

static bool timestamp_valid(int64_t timestamp, int64_t now)
{
    uint64_t distance = timestamp < now ?
        (uint64_t)now - (uint64_t)timestamp : (uint64_t)timestamp - (uint64_t)now;
    return distance <= PTC_REMOTE_CLOCK_SKEW;
}

static PtcRemoteNonce *find_nonce_slot(PtcRemoteAuthState *state, const uint8_t nonce[8], int64_t now)
{
    PtcRemoteNonce *free_slot = NULL;
    size_t i;
    for (i = 0; i < PTC_REMOTE_NONCE_SLOTS; ++i) {
        PtcRemoteNonce *entry = &state->nonces[i];
        if (!entry->used || now > entry->valid_through) {
            if (!free_slot) free_slot = entry;
        } else if (memcmp(entry->value, nonce, sizeof(entry->value)) == 0) {
            return NULL;
        }
    }
    /* A full table rejects new traffic rather than reopening an active replay window. */
    return free_slot;
}

static void record_nonce(PtcRemoteNonce *entry, const uint8_t nonce[8], int64_t now)
{
    memcpy(entry->value, nonce, sizeof(entry->value));
    /* Both ends of the timestamp window are inclusive. */
    entry->valid_through = deadline(now, PTC_REMOTE_NONCE_TTL);
    entry->used = true;
}

PtcErrorCode ptc_remote_auth_verify_http(PtcRemoteAuthState *state, const char *session_id,
    const char *method, const char *path, int64_t timestamp, const char *nonce,
    const uint8_t *body, size_t body_len, const char *sig_hex, int64_t now,
    uint8_t session_key_out[32])
{
    PtcRemoteSession *session = find_session(state, session_id, now);
    PtcRemoteNonce *slot;
    uint8_t nonce_bytes[8];
    char expected[65];
    if (!session) return PTC_ERR_REMOTE_AUTH_REQUIRED;
    if (!timestamp_valid(timestamp, now) || !decode_hex(nonce, nonce_bytes, sizeof(nonce_bytes)))
        return PTC_ERR_REMOTE_REPLAY_DETECTED;
    slot = find_nonce_slot(state, nonce_bytes, now);
    if (!slot) return PTC_ERR_REMOTE_REPLAY_DETECTED;
    if (!ptc_remote_compute_http_signature(session->key, method, path, timestamp, nonce, body,
            body_len, expected) || !digest_equal(expected, sig_hex)) return PTC_ERR_REMOTE_AUTH_INVALID;
    record_nonce(slot, nonce_bytes, now);
    if (session_key_out) memcpy(session_key_out, session->key, sizeof(session->key));
    return PTC_ERR_OK;
}

bool ptc_remote_request_requires_rules_hash(PtcRequestType type)
{
    switch (type) {
    case PTC_REQUEST_SET_WEEKLY_TEMPLATE:
    case PTC_REQUEST_SET_SCHEDULED_OVERRIDE:
    case PTC_REQUEST_SET_HOLIDAY_POLICY:
    case PTC_REQUEST_SET_AUTONOMY_POLICY:
    case PTC_REQUEST_SET_BEDTIME_POLICY:
    case PTC_REQUEST_SET_SCHOOL_POLICY:
    case PTC_REQUEST_SET_EYE_CARE_POLICY:
    case PTC_REQUEST_SET_DOCK_POLICY:
        return true;
    default:
        return false;
    }
}

bool ptc_remote_request_allowed_lan_v1(PtcRequestType type)
{
    switch (type) {
    case PTC_REQUEST_STATUS:
    case PTC_REQUEST_ADD_TODAY_MINUTES:
    case PTC_REQUEST_SET_TODAY_LIMIT:
    case PTC_REQUEST_DISABLE_TODAY_LIMIT:
    case PTC_REQUEST_RESTORE_TODAY_POLICY:
    case PTC_REQUEST_SKIP_BEDTIME:
    case PTC_REQUEST_CLEAR_BEDTIME_SKIP:
    case PTC_REQUEST_SKIP_SCHOOL:
    case PTC_REQUEST_CLEAR_SCHOOL_SKIP:
    case PTC_REQUEST_SKIP_EYE_CARE_BREAK:
    case PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY:
    case PTC_REQUEST_UPSERT_DAILY_PASSCODE:
    case PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED:
    case PTC_REQUEST_DELETE_DAILY_PASSCODE:
    case PTC_REQUEST_ISSUE_OFFLINE_CODE:
    case PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR:
        return true;
    default:
        return ptc_remote_request_requires_rules_hash(type);
    }
}

typedef struct {
    const char *first;
    const char *wanted;
    JsonSpan object;
} RawMemberSearch;

static bool search_raw_member(JsonSpan name, JsonSpan value, void *context)
{
    RawMemberSearch *search = context;
    const char *p = search->first;
    /* Compare decoded names so escape aliases count as duplicate top-level keys. */
    while (p < name.start) {
        JsonSpan prior, prior_value;
        if (!json_member(p, &prior, &prior_value) || json_names_equal(name, prior)) return false;
        p = json_space(json_space(prior_value.end) + 1);
    }
    if (json_name_is(name, search->wanted) && *value.start == '{') search->object = value;
    return true;
}

bool ptc_remote_extract_raw_object_member(const char *json, const char *member_name,
    const char **start_out, size_t *len_out)
{
    RawMemberSearch search;
    const char *root;
    if (!json || !member_name || !start_out || !len_out) return false;
    root = json_space(json);
    if (*root != '{') return false;
    search = (RawMemberSearch){json_space(root + 1), member_name, {NULL, NULL}};
    if (!json_visit_members(root, search_raw_member, &search) || !search.object.start) return false;
    *start_out = search.object.start;
    *len_out = (size_t)(search.object.end - search.object.start);
    return true;
}

enum {
    ENV_VERSION, ENV_DEVICE, ENV_REQUEST, ENV_TIMESTAMP, ENV_NONCE, ENV_SEQ,
    ENV_DAY, ENV_RULES, ENV_PAYLOAD, ENV_SIGNATURE, ENV_FIELD_COUNT
};

static bool collect_envelope_field(JsonSpan name, JsonSpan value, void *context)
{
    static const char *const names[ENV_FIELD_COUNT] = {
        "envelope_version", "device_id", "request_id", "timestamp", "nonce", "seq",
        "expected_day_index", "expected_rules_sha256", "payload", "signature"
    };
    JsonSpan *fields = context;
    size_t i;
    for (i = 0; i < ENV_FIELD_COUNT; ++i) {
        if (json_name_is(name, names[i])) {
            if (fields[i].start) return false;
            fields[i] = value;
            return true;
        }
    }
    return false;
}

typedef struct {
    JsonSpan id;
    JsonSpan type;
} ActionIdentity;

static bool collect_action_identity(JsonSpan name, JsonSpan value, void *context)
{
    ActionIdentity *identity = context;
    JsonSpan *field;
    if (json_name_is(name, "request_id")) field = &identity->id;
    else if (json_name_is(name, "type")) field = &identity->type;
    else return true;
    if (field->start) return false;
    *field = value;
    return true;
}

static bool action_identity_matches(const char *payload, const PtcRequest *request)
{
    ActionIdentity identity = {{0}, {0}};
    char id[sizeof(request->request_id)], type[sizeof(request->type_text)];
    /* The legacy request parser also searches nested fields. Bind its result
       to the declared top-level identity before applying the LAN allowlist. */
    return json_visit_members(payload, collect_action_identity, &identity) &&
        identity.id.start && json_ascii(identity.id, id, sizeof(id)) &&
        identity.type.start && json_ascii(identity.type, type, sizeof(type)) &&
        strcmp(id, request->request_id) == 0 && strcmp(type, request->type_text) == 0;
}

PtcErrorCode ptc_remote_verify_action_envelope(PtcRemoteAuthState *state, const char *session_id,
    const char *expected_device_id, uint16_t current_day_index, const char *current_rules_sha256,
    const char *raw_envelope_json, int64_t now, PtcRemoteVerifiedAction *out)
{
    PtcRemoteSession *session = find_session(state, session_id, now);
    JsonSpan fields[ENV_FIELD_COUNT] = {{0}};
    char device_id[PTC_DEVICE_ID_MAX_LEN + 1u], request_id[sizeof(out->request.request_id)];
    char nonce[17], rules_hash[65], signature[65], expected[65];
    char payload[PTC_IPC_MAX_REQUEST_SIZE + 1u];
    PtcRequest request;
    PtcRemoteEnvelopeMeta meta = {device_id, request_id, 0, nonce, 0, 0, rules_hash};
    PtcRemoteNonce *slot;
    uint8_t nonce_bytes[8];
    uint64_t version, day;
    size_t i, payload_len;

    if (!session) return PTC_ERR_REMOTE_AUTH_REQUIRED;
    if (!out || !json_visit_members(raw_envelope_json, collect_envelope_field, fields))
        return PTC_ERR_BAD_REQUEST;
    for (i = 0; i < ENV_FIELD_COUNT; ++i) {
        if (!fields[i].start) return PTC_ERR_BAD_REQUEST;
    }
    payload_len = (size_t)(fields[ENV_PAYLOAD].end - fields[ENV_PAYLOAD].start);
    if (*fields[ENV_PAYLOAD].start != '{' || payload_len > PTC_IPC_MAX_REQUEST_SIZE ||
        !json_uint64(fields[ENV_VERSION], &version) || version != PLAYWISE_REMOTE_PROTOCOL_VERSION ||
        !json_ascii(fields[ENV_DEVICE], device_id, sizeof(device_id)) || !ptc_device_id_valid(device_id) ||
        !json_ascii(fields[ENV_REQUEST], request_id, sizeof(request_id)) || !ptc_request_id_is_valid(request_id) ||
        !json_int64(fields[ENV_TIMESTAMP], &meta.timestamp) || !json_uint64(fields[ENV_SEQ], &meta.seq) ||
        !json_uint64(fields[ENV_DAY], &day) || day > UINT16_MAX ||
        !json_ascii(fields[ENV_RULES], rules_hash, sizeof(rules_hash)) || !rules_hash_valid(rules_hash))
        return PTC_ERR_BAD_REQUEST;
    if (!expected_device_id || strcmp(device_id, expected_device_id) != 0) return PTC_ERR_REMOTE_AUTH_INVALID;
    if (!timestamp_valid(meta.timestamp, now) || !json_ascii(fields[ENV_NONCE], nonce, sizeof(nonce)) ||
        !decode_hex(nonce, nonce_bytes, sizeof(nonce_bytes))) return PTC_ERR_REMOTE_REPLAY_DETECTED;
    meta.expected_day_index = (uint16_t)day;
    if (!json_ascii(fields[ENV_SIGNATURE], signature, sizeof(signature)) ||
        !ptc_remote_compute_envelope_signature(session->key, &meta, fields[ENV_PAYLOAD].start,
            payload_len, expected) || !digest_equal(expected, signature)) return PTC_ERR_REMOTE_AUTH_INVALID;
    slot = find_nonce_slot(state, nonce_bytes, now);
    if (!slot || meta.seq <= session->last_seq) return PTC_ERR_REMOTE_REPLAY_DETECTED;

    memcpy(payload, fields[ENV_PAYLOAD].start, payload_len);
    payload[payload_len] = '\0';
    if (ptc_request_parse(payload, &request) != PTC_ERR_OK || !action_identity_matches(payload, &request) ||
        strcmp(request.request_id, request_id) != 0) return PTC_ERR_BAD_REQUEST;
    if (!ptc_remote_request_allowed_lan_v1(request.type)) return PTC_ERR_REMOTE_REQUEST_FORBIDDEN;
    if ((ptc_remote_request_requires_rules_hash(request.type) || *request.expected_rules_sha256) &&
        (!*rules_hash || !digest_equal(rules_hash, request.expected_rules_sha256))) return PTC_ERR_BAD_REQUEST;
    if (meta.expected_day_index && meta.expected_day_index != current_day_index) return PTC_ERR_REQUEST_EXPIRED;
    if (*rules_hash) {
        if (!current_rules_sha256 || !*current_rules_sha256) return PTC_ERR_STORAGE_READ_FAILED;
        if (!digest_equal(rules_hash, current_rules_sha256)) return PTC_ERR_REMOTE_RULES_CONFLICT;
    }

    record_nonce(slot, nonce_bytes, now);
    session->last_seq = meta.seq;
    out->request = request;
    memcpy(out->payload_json, payload, payload_len + 1u);
    return PTC_ERR_OK;
}
