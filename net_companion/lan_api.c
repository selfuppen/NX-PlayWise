#include "lan_api.h"

#include <inttypes.h>

#include "net_json.h"

void ptc_net_api_init(PtcNetApi *api, PtcStorage *storage, const char *app_root,
    const PtcNetBackendOps *ops, void *backend)
{
    memset(api, 0, sizeof(*api));
    api->storage = storage;
    api->app_root = app_root;
    api->ops = ops;
    api->backend = backend;
    ptc_net_config_default(&api->config);
    ptc_remote_auth_init(&api->auth);
}

static bool sync_pin_auth(PtcNetApi *api, bool enabled)
{
    PtcNetPinAuth pin_auth = {0};
    bool pin_ready = enabled && ptc_net_load_pin_auth(api->storage, api->app_root, &pin_auth);
    bool changed = pin_ready != api->pin_auth_ready ||
        (pin_ready && (strcmp(pin_auth.pin_hash, api->pin_auth.pin_hash) ||
            strcmp(pin_auth.pin_salt_hex, api->pin_auth.pin_salt_hex)));
    if (changed) ptc_remote_auth_revoke_pin_sessions(&api->auth);
    api->pin_auth = pin_auth;
    api->pin_auth_ready = pin_ready;
    return changed;
}

unsigned ptc_net_api_sync_config(PtcNetApi *api)
{
    PtcNetConfig config = api->config;
    PtcNetIdentity identity = {0};
    bool config_ok = ptc_net_load_config(api->storage, api->app_root, &config);
    bool ready = config_ok && config.lan_enabled &&
        ptc_net_load_identity(api->storage, api->app_root, &identity);
    unsigned changed = 0;
    if (config_ok && (config.lan_port != api->config.lan_port ||
        config.lan_enabled != api->config.lan_enabled)) changed |= PTC_NET_CONFIG_REBIND;
    if (ready != api->identity_ready || config.key_epoch != api->config.key_epoch ||
        (ready && (strcmp(identity.secret_sha256, api->identity.secret_sha256) ||
            strcmp(identity.device_id, api->identity.device_id)))) {
        ptc_remote_auth_revoke_all(&api->auth);
        changed |= PTC_NET_CONFIG_REVOKED;
    }
    if (sync_pin_auth(api, config_ok && config.lan_enabled)) changed |= PTC_NET_CONFIG_PIN_REVOKED;
    if (!config_ok || (config.lan_enabled && !ready)) changed |= PTC_NET_CONFIG_UNAVAILABLE;
    api->config = config;
    api->identity = identity;
    api->identity_ready = ready;
    return changed;
}

static const char *http_reason(unsigned status)
{
    switch (status) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Error";
    }
}

size_t ptc_net_response_headers(const PtcNetResponse *r, uint64_t length, char *out, size_t size)
{
    PtcNetJson json = net_json_output(out, size);
    net_json_format(&json, "HTTP/1.1 %u %s\r\nContent-Length: %" PRIu64 "\r\n",
        r->status, http_reason(r->status), length);
    net_json_put(&json, "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n");
    if (r->kind == PTC_NET_STATIC_PAGE) {
        net_json_put(&json, "Content-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\n"
            "Content-Security-Policy: " PTC_NET_CSP "\r\n");
    } else net_json_put(&json, "Content-Type: application/json; charset=utf-8\r\n");
    if (r->retry_after > 0) net_json_format(&json, "Retry-After: %" PRId64 "\r\n", r->retry_after);
    if (r->status == 405) net_json_put(&json, r->allow_post ? "Allow: POST\r\n" : "Allow: GET, HEAD\r\n");
    net_json_put(&json, "\r\n");
    return json.ok ? json.length : 0;
}

void ptc_net_response_error(PtcNetResponse *r, unsigned status, PtcErrorCode code)
{
    PtcNetJson json = net_json_output(r->body, sizeof(r->body));
    r->kind = PTC_NET_JSON;
    r->status = status;
    net_json_format(&json, "{\"ok\":false,\"error_code\":%u,\"reason\":\"%s\"",
        (unsigned)code, ptc_error_reason(code));
    if (r->retry_after > 0) net_json_format(&json, ",\"retry_after\":%" PRId64, r->retry_after);
    net_json_put(&json, "}");
}

static void server_error(PtcNetResponse *r, unsigned status, const char *reason)
{
    r->kind = PTC_NET_JSON;
    r->status = status;
    (void)snprintf(r->body, sizeof(r->body), "{\"ok\":false,\"reason\":\"%s\"}", reason);
}

static void auth_error(PtcNetResponse *r, PtcErrorCode error)
{
    unsigned status;
    switch (error) {
    case PTC_ERR_REMOTE_AUTH_REQUIRED:
    case PTC_ERR_REMOTE_AUTH_INVALID:
    case PTC_ERR_REMOTE_CHALLENGE_EXPIRED: status = 401; break;
    case PTC_ERR_REMOTE_AUTH_LOCKED: status = 429; break;
    case PTC_ERR_REMOTE_REQUEST_FORBIDDEN: status = 403; break;
    case PTC_ERR_REQUEST_EXPIRED:
    case PTC_ERR_REMOTE_RULES_CONFLICT:
    case PTC_ERR_REMOTE_REPLAY_DETECTED: status = 409; break;
    case PTC_ERR_STORAGE_READ_FAILED: status = 500; break;
    default: status = 400; break;
    }
    ptc_net_response_error(r, status, error);
}

static void challenge(PtcNetApi *api, PtcNetResponse *r, int64_t now)
{
    uint8_t random[32];
    char id[33], value[33];
    int64_t expires;
    PtcErrorCode error;
    if (ptc_remote_auth_is_locked(&api->auth, now, &r->retry_after)) {
        auth_error(r, PTC_ERR_REMOTE_AUTH_LOCKED);
        return;
    }
    if (!api->ops->fill_random(api->backend, random, sizeof(random))) {
        server_error(r, 503, "random_unavailable");
        return;
    }
    error = ptc_remote_auth_issue_challenge(&api->auth, now, random, id, value, &expires);
    if (error != PTC_ERR_OK) {
        auth_error(r, error);
        return;
    }
    (void)snprintf(r->body, sizeof(r->body),
        "{\"ok\":true,\"challenge_id\":\"%s\",\"challenge\":\"%s\",\"expires_at\":%" PRId64
        ",\"server_time\":%" PRId64 "}", id, value, expires, now);
}

static void session(PtcNetApi *api, const PtcNetHttpRequest *req, PtcNetResponse *r, int64_t now)
{
    static const char *const names[] = {"device_id", "challenge_id", "client_nonce", "proof"};
    JsonSpan fields[4];
    char device[PTC_DEVICE_ID_MAX_LEN + 1u], id[33], nonce[33], proof[65], result[33];
    uint8_t random[16];
    int64_t expires;
    PtcErrorCode error;
    if (ptc_remote_auth_is_locked(&api->auth, now, &r->retry_after)) {
        auth_error(r, PTC_ERR_REMOTE_AUTH_LOCKED);
        return;
    }
    if (!net_json_fields((const char *)req->body, names, fields, 4, true) ||
        !net_json_string(fields[0], device, sizeof(device)) || !net_json_string(fields[1], id, sizeof(id)) ||
        !net_json_string(fields[2], nonce, sizeof(nonce)) || !net_json_string(fields[3], proof, sizeof(proof))) {
        ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
        return;
    }
    if (!api->ops->fill_random(api->backend, random, sizeof(random))) {
        server_error(r, 503, "random_unavailable");
        return;
    }
    error = ptc_remote_auth_exchange_session(&api->auth, api->identity.lan_key,
        api->identity.device_id, device, id, nonce, proof, now, random, result, &expires, &r->retry_after);
    if (error != PTC_ERR_OK) {
        auth_error(r, error);
        return;
    }
    (void)snprintf(r->body, sizeof(r->body),
        "{\"ok\":true,\"session_id\":\"%s\",\"expires_at\":%" PRId64 ",\"server_time\":%" PRId64 "}",
        result, expires, now);
}

static void clear_buffer(void *buffer, size_t size)
{
    volatile unsigned char *p = buffer;
    while (size--) *p++ = 0;
}

static void pin_session(PtcNetApi *api, const PtcNetHttpRequest *req, PtcNetResponse *r, int64_t now)
{
    static const char *const name = "pin";
    JsonSpan field;
    char pin[PTC_REMOTE_PIN_MAX_LEN + 1u] = "";
    char session_id[33] = "", session_key_hex[65] = "";
    uint8_t random[48] = {0};
    int64_t expires = 0, mem_rem = 0, dev_rem = 0;
    PtcErrorCode error;
    (void)sync_pin_auth(api, api->config.lan_enabled);
    if (!api->pin_auth_ready) {
        server_error(r, 503, "pin_login_unavailable");
        return;
    }
    (void)ptc_remote_auth_pin_is_locked(&api->auth, now, &mem_rem);
    if (api->pin_auth.cooldown_until > now) dev_rem = api->pin_auth.cooldown_until - now;
    if (mem_rem > 0 || dev_rem > 0) {
        r->retry_after = mem_rem > dev_rem ? mem_rem : dev_rem;
        auth_error(r, PTC_ERR_REMOTE_AUTH_LOCKED);
        return;
    }
    if (!net_json_fields((const char *)req->body, &name, &field, 1, true) ||
        !net_json_string(field, pin, sizeof(pin))) {
        clear_buffer(pin, sizeof(pin));
        ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
        return;
    }
    if (!api->ops->fill_random(api->backend, random, sizeof(random))) {
        clear_buffer(pin, sizeof(pin));
        clear_buffer(random, sizeof(random));
        server_error(r, 503, "random_unavailable");
        return;
    }
    error = ptc_remote_auth_create_pin_session(&api->auth, api->pin_auth.pin_hash,
        api->pin_auth.pin_salt, api->pin_auth.cooldown_until, pin, now, random,
        session_id, session_key_hex, &expires, &r->retry_after);
    clear_buffer(pin, sizeof(pin));
    clear_buffer(random, sizeof(random));
    if (error != PTC_ERR_OK) {
        clear_buffer(session_key_hex, sizeof(session_key_hex));
        auth_error(r, error);
        return;
    }
    (void)snprintf(r->body, sizeof(r->body),
        "{\"ok\":true,\"device_id\":\"%s\",\"session_id\":\"%s\",\"session_key\":\"%s\""
        ",\"expires_at\":%" PRId64 ",\"server_time\":%" PRId64 "}",
        api->identity.device_id, session_id, session_key_hex, expires, now);
    clear_buffer(session_key_hex, sizeof(session_key_hex));
}

static PtcErrorCode verify_http(PtcNetApi *api, const PtcNetHttpRequest *req, int64_t now)
{
    int64_t timestamp;
    char canonical[24];
    JsonSpan field;
    if (!req->session || !req->timestamp || !req->nonce || !req->signature)
        return PTC_ERR_REMOTE_AUTH_REQUIRED;
    field = (JsonSpan){req->timestamp, req->timestamp + strlen(req->timestamp)};
    if (!json_int64(field, &timestamp)) return PTC_ERR_REMOTE_AUTH_INVALID;
    (void)snprintf(canonical, sizeof(canonical), "%" PRId64, timestamp);
    if (strcmp(canonical, req->timestamp) != 0) return PTC_ERR_REMOTE_AUTH_INVALID;
    return ptc_remote_auth_verify_http(&api->auth, req->session, req->method, req->path, timestamp,
        req->nonce, req->body, req->body_len, req->signature, now, NULL);
}

static void pending(PtcNetResponse *r)
{
    r->kind = PTC_NET_JSON;
    r->status = 202;
    (void)snprintf(r->body, sizeof(r->body),
        "{\"ok\":true,\"status\":\"pending\",\"request_id\":\"%s\"}", r->request_id);
}

static void ready(PtcNetApi *api, PtcNetResponse *r)
{
    PtcNetResponseKind kind = r->kind;
    PtcRequestType type;
    PtcNetJson json = net_json_output(r->body, sizeof(r->body));
    r->kind = PTC_NET_JSON;
    r->status = 200;
    if (!ptc_net_receipt_validate(api->receipt, r->request_id, kind != PTC_NET_WAIT_DASHBOARD, &type) ||
        (r->type != PTC_REQUEST_UNKNOWN && r->type != type)) {
        server_error(r, 404, "not_found");
        return;
    }
    if (kind == PTC_NET_WAIT_DASHBOARD) {
        if (!ptc_net_build_dashboard_json(api->storage, api->app_root, api->receipt, &api->config,
            api->identity.device_id, api->ops->now_unix(api->backend), &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
        return;
    }
    if (kind == PTC_NET_WAIT_ACTION)
        net_json_format(&json, "{\"ok\":true,\"status\":\"ready\",\"request_id\":\"%s\",\"receipt\":",
            r->request_id);
    else net_json_put(&json, "{\"ok\":true,\"status\":\"ready\",\"receipt\":");
    net_json_put(&json, api->receipt);
    net_json_put(&json, "}");
    if (!json.ok) ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
}

static void finish_result(PtcNetApi *api, PtcNetResponse *r, PtcIpcResultStatus result, bool expired)
{
    switch (result) {
    case PTC_IPC_RESULT_READY: ready(api, r); break;
    case PTC_IPC_RESULT_PENDING:
        if (r->kind == PTC_NET_JSON || (expired && r->kind == PTC_NET_WAIT_ACTION)) pending(r);
        else if (expired) server_error(r, 503, "status_pending");
        break;
    case PTC_IPC_RESULT_NOT_FOUND:
        if (r->kind == PTC_NET_JSON) server_error(r, 404, "not_found");
        else if (expired) server_error(r, 503, "result_unavailable");
        break;
    case PTC_IPC_RESULT_NOT_PERSISTED:
    case PTC_IPC_RESULT_BUFFER_TOO_SMALL:
        ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
        break;
    }
}

void ptc_net_api_poll_result(PtcNetApi *api, PtcNetResponse *r, bool expired)
{
    PtcIpcResultStatus result;
    api->backend_ready = api->ops->get_result(api->backend, r->request_id, &result,
        api->receipt, sizeof(api->receipt));
    if (api->backend_ready) finish_result(api, r, result, expired);
    else if (r->kind == PTC_NET_JSON || expired) server_error(r, 503, "backend_unavailable");
}

static void submit(PtcNetApi *api, PtcNetResponse *r, const char *payload)
{
    PtcIpcSubmitStatus submitted;
    PtcIpcResultStatus result = PTC_IPC_RESULT_PENDING;
    api->backend_ready = api->ops->submit_and_wait(api->backend, r->request_id, payload,
        &submitted, &result, api->receipt, sizeof(api->receipt));
    if (!api->backend_ready) {
        /* A lost action submit response may follow a durable enqueue. Keep
           the original ID available for lookup and never resubmit it here. */
        if (r->kind == PTC_NET_WAIT_ACTION) finish_result(api, r, PTC_IPC_RESULT_PENDING, false);
        else server_error(r, 503, "backend_unavailable");
        return;
    }
    api->quiescing = submitted == PTC_IPC_SUBMIT_QUIESCING;
    switch (submitted) {
    case PTC_IPC_SUBMIT_QUIESCING:
        ptc_net_response_error(r, 503, PTC_ERR_REMOTE_QUIESCING);
        break;
    case PTC_IPC_SUBMIT_ACCEPTED:
        finish_result(api, r, result, false);
        break;
    case PTC_IPC_SUBMIT_DUPLICATE:
        ptc_net_api_poll_result(api, r, false);
        break;
    case PTC_IPC_SUBMIT_INVALID:
        ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
        break;
    case PTC_IPC_SUBMIT_CONFLICT:
        server_error(r, 409, "request_id_conflict");
        break;
    case PTC_IPC_SUBMIT_STORAGE_FAILED:
        ptc_net_response_error(r, 500, PTC_ERR_STORAGE_WRITE_FAILED);
        break;
    case PTC_IPC_SUBMIT_TOO_MANY_WAITERS:
        server_error(r, 503, "backend_busy");
        break;
    }
}

static void dashboard(PtcNetApi *api, PtcNetResponse *r, int64_t now)
{
    char payload[256];
    uint8_t random[16];
    if (!api->ops->fill_random(api->backend, random, sizeof(random)) ||
        !ptc_hex_from_random(random, sizeof(random), r->request_id, sizeof(r->request_id))) {
        server_error(r, 503, "random_unavailable");
        return;
    }
    (void)snprintf(payload, sizeof(payload),
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"status\",\"created_at\":%" PRId64 ",\"payload\":{}}",
        r->request_id, now);
    r->kind = PTC_NET_WAIT_DASHBOARD;
    r->type = PTC_REQUEST_STATUS;
    submit(api, r, payload);
}

static void action(PtcNetApi *api, const PtcNetHttpRequest *req, PtcNetResponse *r, int64_t now)
{
    static const char *const rules_field = "expected_rules_sha256";
    JsonSpan field;
    char rules_hash[65] = "", provided[65];
    const char *body = (const char *)req->body;
    PtcRemoteVerifiedAction verified;
    uint16_t day;
    PtcErrorCode error;
    if (!net_json_fields(body, &rules_field, &field, 1, false) ||
        !net_json_string(field, provided, sizeof(provided))) {
        ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
        return;
    }
    if (*provided) (void)ptc_net_hash_rules(api->storage, api->app_root,
        api->snapshot.workspace.rules, NULL, rules_hash);
    day = api->ops->current_day_index(api->backend);
    error = ptc_remote_verify_action_envelope(&api->auth, req->session, api->identity.device_id,
        day, rules_hash, body, now, &verified);
    if (error != PTC_ERR_OK) {
        auth_error(r, error);
        return;
    }
    r->kind = PTC_NET_WAIT_ACTION;
    r->type = verified.request.type;
    (void)snprintf(r->request_id, sizeof(r->request_id), "%s", verified.request.request_id);
    submit(api, r, verified.payload_json);
}

static bool parse_uint_query(bool has_query, const char *query, const char *const *keys,
    unsigned *values, const unsigned *mins, const unsigned *maxs, size_t count)
{
    bool seen[4] = {false};
    const char *p = query;
    if (has_query && (!query || !*query)) return false;
    if (!query || !*query) return true;
    if (count > 4u) return false;
    while (*p) {
        const char *amp = strchr(p, '&');
        const char *end = amp ? amp : p + strlen(p);
        const char *eq = memchr(p, '=', (size_t)(end - p));
        size_t klen, idx = count;
        const char *v;
        unsigned long parsed = 0ul;
        if (!eq || eq == p || eq + 1 == end) return false;
        klen = (size_t)(eq - p);
        for (size_t i = 0u; i < count; ++i) {
            if (strlen(keys[i]) == klen && memcmp(p, keys[i], klen) == 0) {
                idx = i;
                break;
            }
        }
        if (idx == count || seen[idx]) return false;
        seen[idx] = true;
        for (v = eq + 1; v < end; ++v) {
            if (*v < '0' || *v > '9') return false;
            parsed = parsed * 10ul + (unsigned long)(*v - '0');
            if (parsed > (unsigned long)maxs[idx]) return false;
        }
        if (parsed < (unsigned long)mins[idx]) return false;
        values[idx] = (unsigned)parsed;
        if (!amp) break;
        p = amp + 1;
        if (!*p) return false;
    }
    return true;
}

void ptc_net_api_route(PtcNetApi *api, const PtcNetHttpRequest *req, PtcNetResponse *r)
{
    static const char prefix[] = "/api/v1/results/";
    const char *qmark = strchr(req->path, '?');
    const char *query = qmark ? qmark + 1 : NULL;
    char base_path[128];
    bool has_query = qmark != NULL;
    bool page, health, challenge_path, session_path, pin_session_path;
    bool dashboard_path, timeline_path, passcodes_path;
    bool redemptions_path, activity_path, calendars_path, action_path, lookup, post;
    int64_t now;
    PtcErrorCode error;

    r->kind = PTC_NET_JSON;
    r->body[0] = '\0';
    r->request_id[0] = '\0';
    r->type = PTC_REQUEST_UNKNOWN;
    r->status = 200;
    r->retry_after = 0;
    r->head_only = strcmp(req->method, "HEAD") == 0;
    r->allow_post = false;

    if (qmark) {
        size_t blen = (size_t)(qmark - req->path);
        if (blen < sizeof(base_path)) {
            memcpy(base_path, req->path, blen);
            base_path[blen] = '\0';
        } else {
            base_path[0] = '\0';
        }
    } else {
        size_t plen = strlen(req->path);
        if (plen < sizeof(base_path)) {
            memcpy(base_path, req->path, plen + 1u);
        } else {
            base_path[0] = '\0';
        }
    }
    page = !has_query && (strcmp(req->path, "/") == 0 || strcmp(req->path, "/index.html") == 0);
    health = !has_query && strcmp(req->path, "/api/v1/health") == 0;
    challenge_path = !has_query && strcmp(req->path, "/api/v1/challenge") == 0;
    session_path = !has_query && strcmp(req->path, "/api/v1/session") == 0;
    pin_session_path = !has_query && strcmp(req->path, "/api/v1/pin-session") == 0;
    dashboard_path = !has_query && strcmp(req->path, "/api/v1/dashboard") == 0;
    timeline_path = !has_query && strcmp(req->path, "/api/v1/usage-timeline") == 0;
    passcodes_path = !has_query && strcmp(req->path, "/api/v1/passcodes") == 0;
    redemptions_path = strcmp(base_path, "/api/v1/redemptions") == 0;
    activity_path = strcmp(base_path, "/api/v1/activity") == 0;
    calendars_path = strcmp(base_path, "/api/v1/calendars") == 0;
    action_path = !has_query && strcmp(req->path, "/api/v1/actions") == 0;
    lookup = !has_query && strncmp(req->path, prefix, sizeof(prefix) - 1u) == 0;
    post = strcmp(req->method, "POST") == 0;
    r->allow_post = session_path || pin_session_path || action_path;

    if (!(page || health || challenge_path || session_path || pin_session_path ||
          dashboard_path || timeline_path || passcodes_path ||
          redemptions_path || activity_path || calendars_path || action_path || lookup)) {
        server_error(r, 404, "not_found");
        return;
    }
    if (post != r->allow_post) {
        ptc_net_response_error(r, 405, PTC_ERR_BAD_REQUEST);
        return;
    }
    if (!post && req->body_len) {
        ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
        return;
    }
    if (page) {
        char path[320];
        if (net_path(path, api->app_root, PTC_NET_PAGE_PATH) && api->storage->vtable->exists(api->storage, path))
            r->kind = PTC_NET_STATIC_PAGE;
        else server_error(r, 503, "web_unavailable");
        return;
    }
    if (health) {
        (void)snprintf(r->body, sizeof(r->body),
            "{\"ok\":true,\"protocol_version\":1,\"lan_port\":%u,\"backend_ready\":%s,\"quiescing\":%s}",
            (unsigned)api->config.lan_port, net_bool(api->backend_ready), net_bool(api->quiescing));
        return;
    }
    now = api->ops->now_unix(api->backend);
    if (now <= 0 || !api->identity_ready) {
        server_error(r, 503, "remote_unavailable");
        return;
    }
    if (challenge_path) {
        challenge(api, r, now);
        return;
    }
    if (session_path) {
        session(api, req, r, now);
        return;
    }
    if (pin_session_path) {
        pin_session(api, req, r, now);
        return;
    }
    error = verify_http(api, req, now);
    if (error != PTC_ERR_OK) {
        auth_error(r, error);
        return;
    }
    if (dashboard_path) dashboard(api, r, now);
    else if (timeline_path) {
        uint16_t today = api->ops->current_day_index(api->backend);
        if (!ptc_net_build_usage_timeline_json(api->storage, api->app_root, today,
                &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
    } else if (passcodes_path) {
        uint16_t today = api->ops->current_day_index(api->backend);
        if (!ptc_net_build_passcodes_json(api->storage, api->app_root, today,
                &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
    } else if (redemptions_path) {
        static const char *const keys[] = {"limit"};
        static const unsigned mins[] = {1u}, maxs[] = {100u};
        unsigned vals[] = {50u};
        uint16_t today = api->ops->current_day_index(api->backend);
        if (!parse_uint_query(has_query, query, keys, vals, mins, maxs, 1u)) {
            ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
            return;
        }
        if (!ptc_net_build_redemptions_json(api->storage, api->app_root, today, vals[0],
                &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
    } else if (activity_path) {
        static const char *const keys[] = {"limit", "offset"};
        static const unsigned mins[] = {1u, 0u}, maxs[] = {100u, 500u};
        unsigned vals[] = {80u, 0u};
        if (!parse_uint_query(has_query, query, keys, vals, mins, maxs, 2u)) {
            ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
            return;
        }
        if (!ptc_net_build_activity_json(api->storage, api->app_root, vals[0], vals[1],
                &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
    } else if (calendars_path) {
        static const char *const keys[] = {"year"};
        static const unsigned mins[] = {2020u}, maxs[] = {2198u};
        unsigned vals[] = {0u};
        uint16_t today = api->ops->current_day_index(api->backend);
        if (!parse_uint_query(has_query, query, keys, vals, mins, maxs, 1u)) {
            ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
            return;
        }
        if (!ptc_net_build_calendars_json(api->storage, api->app_root, today, (uint16_t)vals[0],
                &api->snapshot, r->body, sizeof(r->body)))
            ptc_net_response_error(r, 500, PTC_ERR_STORAGE_READ_FAILED);
    }
    else if (action_path) action(api, req, r, now);
    else {
        const char *id = req->path + sizeof(prefix) - 1u;
        if (!ptc_request_id_is_valid(id)) {
            ptc_net_response_error(r, 400, PTC_ERR_BAD_REQUEST);
            return;
        }
        (void)snprintf(r->request_id, sizeof(r->request_id), "%s", id);
        ptc_net_api_poll_result(api, r, false);
    }
}
