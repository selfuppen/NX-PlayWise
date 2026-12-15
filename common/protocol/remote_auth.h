#ifndef PTC_REMOTE_AUTH_H
#define PTC_REMOTE_AUTH_H

#include <stddef.h>

#include "../crypto/sha256.h"
#include "ipc_protocol.h"
#include "request_schema.h"

#define PTC_REMOTE_CHALLENGE_SLOTS 8u
#define PTC_REMOTE_SESSION_SLOTS 4u
#define PTC_REMOTE_NONCE_SLOTS 64u
#define PTC_REMOTE_CHALLENGE_TTL 60
#define PTC_REMOTE_SESSION_TTL 900
#define PTC_REMOTE_NONCE_TTL 600
#define PTC_REMOTE_CLOCK_SKEW 300
#define PTC_REMOTE_MAX_AUTH_FAILURES 5u
#define PTC_REMOTE_LOCK_TTL 60
#define PTC_REMOTE_PIN_MIN_LEN 4u
#define PTC_REMOTE_PIN_MAX_LEN 64u
#define PTC_REMOTE_PIN_SESSION_SLOTS 2u
#define PTC_REMOTE_PIN_LOCK_THRESHOLD 3u
#define PTC_REMOTE_HTTP_METHOD_MAX_LEN 32u
#define PTC_REMOTE_HTTP_PATH_MAX_LEN 2048u

typedef struct {
    char id[33];
    char value[33];
    int64_t expires_at;
} PtcRemoteChallenge;

typedef struct {
    char id[33];
    uint8_t key[PTC_SHA256_DIGEST_SIZE];
    int64_t expires_at;
    uint64_t last_seq;
    bool from_pin;
} PtcRemoteSession;

typedef struct {
    uint8_t value[8];
    int64_t valid_through;
    bool used;
} PtcRemoteNonce;

/* The caller owns and serializes access to this state and provides clock and random inputs. */
typedef struct {
    PtcRemoteChallenge challenges[PTC_REMOTE_CHALLENGE_SLOTS];
    PtcRemoteSession sessions[PTC_REMOTE_SESSION_SLOTS];
    PtcRemoteNonce nonces[PTC_REMOTE_NONCE_SLOTS];
    unsigned int failed_attempts;
    int64_t locked_until;
    unsigned int pin_failed_attempts;
    int64_t pin_locked_until;
} PtcRemoteAuthState;

typedef struct {
    const char *device_id;
    const char *request_id;
    int64_t timestamp;
    const char *nonce;
    uint64_t seq;
    uint16_t expected_day_index;
    const char *expected_rules_sha256;
} PtcRemoteEnvelopeMeta;

typedef struct {
    PtcRequest request;
    char payload_json[PTC_IPC_MAX_REQUEST_SIZE + 1u];
} PtcRemoteVerifiedAction;

bool ptc_remote_secret_valid(const char *secret);
bool ptc_remote_port_valid(uint32_t port);
bool ptc_remote_pin_valid(const char *pin);
bool ptc_remote_ct_equal(const uint8_t *a, const uint8_t *b, size_t len);
bool ptc_remote_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);
bool ptc_remote_compute_pin_hash(const char *pin, const uint8_t salt[16], char out_hex[65]);
bool ptc_remote_derive_lan_key(const char *remote_secret, const char *device_id, uint8_t out_key[32]);
bool ptc_remote_compute_session_proof(const uint8_t lan_key[32], const char *device_id,
    const char *challenge_id, const char *challenge, const char *client_nonce, char out_hex[65]);
bool ptc_remote_derive_session_key(const uint8_t lan_key[32], const char *session_id,
    const char *challenge, const char *client_nonce, uint8_t out_key[32]);
bool ptc_remote_compute_http_signature(const uint8_t session_key[32], const char *method,
    const char *path, int64_t timestamp, const char *nonce, const uint8_t *body,
    size_t body_len, char out_hex[65]);
bool ptc_remote_compute_envelope_signature(const uint8_t session_key[32],
    const PtcRemoteEnvelopeMeta *meta, const char *payload_raw, size_t payload_raw_len,
    char out_hex[65]);

void ptc_remote_auth_init(PtcRemoteAuthState *state);
void ptc_remote_auth_revoke_all(PtcRemoteAuthState *state);
void ptc_remote_auth_revoke_pin_sessions(PtcRemoteAuthState *state);
bool ptc_remote_auth_is_locked(const PtcRemoteAuthState *state, int64_t now, int64_t *retry_after_out);
bool ptc_remote_auth_pin_is_locked(const PtcRemoteAuthState *state, int64_t now, int64_t *retry_after_out);
PtcErrorCode ptc_remote_auth_issue_challenge(PtcRemoteAuthState *state, int64_t now,
    const uint8_t rand_bytes[32], char challenge_id_out[33], char challenge_out[33],
    int64_t *expires_at_out);
PtcErrorCode ptc_remote_auth_exchange_session(PtcRemoteAuthState *state,
    const uint8_t lan_key[32], const char *expected_device_id, const char *device_id,
    const char *challenge_id, const char *client_nonce, const char *proof_hex, int64_t now,
    const uint8_t rand_session_bytes[16], char session_id_out[33], int64_t *expires_at_out,
    int64_t *retry_after_out);
PtcErrorCode ptc_remote_auth_create_pin_session(PtcRemoteAuthState *state,
    const char *expected_pin_hash_hex, const uint8_t pin_salt[16], int64_t device_cooldown_until,
    const char *pin, int64_t now, const uint8_t rand_bytes[48], char session_id_out[33],
    char session_key_hex_out[65], int64_t *expires_at_out, int64_t *retry_after_out);
PtcErrorCode ptc_remote_auth_verify_http(PtcRemoteAuthState *state, const char *session_id,
    const char *method, const char *path, int64_t timestamp, const char *nonce,
    const uint8_t *body, size_t body_len, const char *sig_hex, int64_t now,
    uint8_t session_key_out[32]);

bool ptc_remote_request_allowed_lan_v1(PtcRequestType type);
bool ptc_remote_request_requires_rules_hash(PtcRequestType type);
bool ptc_remote_extract_raw_object_member(const char *json, const char *member_name,
    const char **start_out, size_t *len_out);
PtcErrorCode ptc_remote_verify_action_envelope(PtcRemoteAuthState *state, const char *session_id,
    const char *expected_device_id, uint16_t current_day_index, const char *current_rules_sha256,
    const char *raw_envelope_json, int64_t now, PtcRemoteVerifiedAction *out);

#endif
