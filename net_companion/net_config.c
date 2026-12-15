#include "net_config.h"

#include <inttypes.h>

#include "net_json.h"
#include "../common/protocol/remote_auth.h"

void ptc_net_config_default(PtcNetConfig *out)
{
    *out = (PtcNetConfig){false, PLAYWISE_NET_DEFAULT_PORT, 1};
}

static bool config_valid(const PtcNetConfig *config)
{
    return ptc_remote_port_valid(config->lan_port) && config->key_epoch != 0;
}

bool ptc_net_config_parse(const char *json, PtcNetConfig *out)
{
    static const char *const names[] = {"version", "lan_enabled", "lan_port", "key_epoch"};
    JsonSpan fields[4];
    uint64_t version, port, epoch;
    bool enabled;
    if (!net_json_fields(json, names, fields, 4, true) ||
        !json_uint64(fields[0], &version) || version != 1 ||
        !net_json_bool(fields[1], &enabled) || !json_uint64(fields[2], &port) ||
        port > UINT16_MAX || !ptc_remote_port_valid((uint32_t)port) ||
        !json_uint64(fields[3], &epoch) || !epoch || epoch > UINT32_MAX) return false;
    *out = (PtcNetConfig){enabled, (uint16_t)port, (uint32_t)epoch};
    return true;
}

bool ptc_net_config_format(const PtcNetConfig *config, char *out, size_t size)
{
    PtcNetJson json = net_json_output(out, size);
    if (!config_valid(config)) return false;
    net_json_format(&json, "{\"version\":1,\"lan_enabled\":%s,\"lan_port\":%u,\"key_epoch\":%" PRIu32 "}",
        net_bool(config->lan_enabled), (unsigned)config->lan_port, config->key_epoch);
    return json.ok;
}

bool ptc_net_load_config(PtcStorage *storage, const char *app_root, PtcNetConfig *out)
{
    char path[320], text[512];
    if (!net_path(path, app_root, "remote.json")) return false;
    if (storage->vtable->read_text_status) {
        PtcStorageReadResult result = storage->vtable->read_text_status(storage, path, text, sizeof(text));
        if (result == PTC_STORAGE_READ_MISSING) {
            ptc_net_config_default(out);
            return true;
        }
        return result == PTC_STORAGE_READ_OK && ptc_net_config_parse(text, out);
    }
    if (!storage->vtable->exists(storage, path)) {
        ptc_net_config_default(out);
        return true;
    }
    return storage->vtable->read_text(storage, path, text, sizeof(text)) && ptc_net_config_parse(text, out);
}

static bool read_identity_field(PtcStorage *storage, const char *root, const char *file,
    const char *field, char *out, size_t size)
{
    char text[4096], path[320];
    JsonSpan value;
    bool ok = net_path(path, root, file) &&
        storage->vtable->read_text(storage, path, text, sizeof(text)) &&
        net_json_fields(text, &field, &value, 1, false) && net_json_string(value, out, size);
    volatile char *clear = text;
    size_t i;
    for (i = 0; i < sizeof(text); ++i) clear[i] = 0;
    return ok;
}

bool ptc_net_load_identity(PtcStorage *storage, const char *app_root, PtcNetIdentity *out)
{
    char secret[65] = {0};
    PtcNetIdentity identity = {0};
    bool ok = read_identity_field(storage, app_root, "config.json", "device_id",
        identity.device_id, sizeof(identity.device_id)) &&
        read_identity_field(storage, app_root, "credentials.json", "remote_secret", secret, sizeof(secret)) &&
        ptc_remote_secret_valid(secret) && ptc_remote_derive_lan_key(secret, identity.device_id, identity.lan_key) &&
        ptc_remote_sha256_hex((const uint8_t *)secret, strlen(secret), identity.secret_sha256);
    volatile char *clear = secret;
    size_t i;
    for (i = 0; i < sizeof(secret); ++i) clear[i] = 0;
    *out = (PtcNetIdentity){0};
    if (ok) *out = identity;
    return ok;
}

static bool decode_fixed_hex(const char *text, size_t byte_len, uint8_t *out)
{
    size_t i;
    if (!text || strlen(text) != byte_len * 2u) return false;
    for (i = 0; i < byte_len; ++i) {
        int hi = json_hex_digit((unsigned char)text[i * 2u]);
        int lo = json_hex_digit((unsigned char)text[i * 2u + 1u]);
        if (hi < 0 || lo < 0) return false;
        if (out) out[i] = (uint8_t)(hi * 16 + lo);
    }
    return true;
}

bool ptc_net_load_pin_auth(PtcStorage *storage, const char *app_root, PtcNetPinAuth *out)
{
    static const char *const names[] = {"version", "pin_hash", "pin_salt", "hash", "cooldown_until"};
    char path[320], text[1024], hash_name[24];
    JsonSpan fields[5];
    PtcNetPinAuth auth = {0};
    uint64_t version;
    int64_t cooldown = 0;
    bool ok = false;
    if (!out) return false;
    *out = (PtcNetPinAuth){0};
    if (!storage || !app_root || !net_path(path, app_root, "auth.json")) return false;
    if (storage->vtable->read_text(storage, path, text, sizeof(text)) &&
        net_json_fields(text, names, fields, 5, false) &&
        json_uint64(fields[0], &version) && version == 1 &&
        net_json_string(fields[3], hash_name, sizeof(hash_name)) &&
        strcmp(hash_name, "hmac-sha256") == 0 &&
        net_json_string(fields[1], auth.pin_hash, sizeof(auth.pin_hash)) &&
        net_json_string(fields[2], auth.pin_salt_hex, sizeof(auth.pin_salt_hex)) &&
        decode_fixed_hex(auth.pin_hash, 32u, NULL) &&
        decode_fixed_hex(auth.pin_salt_hex, sizeof(auth.pin_salt), auth.pin_salt) &&
        (!fields[4].start || (json_int64(fields[4], &cooldown) && cooldown >= 0))) {
        auth.cooldown_until = cooldown;
        *out = auth;
        ok = true;
    }
    volatile char *clear_text = text;
    volatile uint8_t *clear_auth = (volatile uint8_t *)&auth;
    for (size_t i = 0; i < sizeof(text); ++i) clear_text[i] = 0;
    for (size_t i = 0; i < sizeof(auth); ++i) clear_auth[i] = 0;
    return ok;
}

static void json_quote(PtcNetJson *json, const char *value)
{
    net_json_put(json, "\"");
    for (; *value; ++value) {
        unsigned char ch = (unsigned char)*value;
        if (ch < 0x20u || ch >= 0x7fu) net_json_format(json, "\\u%04x", (unsigned)ch);
        else {
            if (ch == '"' || ch == '\\') net_json_put(json, "\\");
            net_json_text(json, value, 1);
        }
    }
    net_json_put(json, "\"");
}

bool ptc_net_format_runtime_status(const PtcNetConfig *config, const char *release_id,
    uint64_t pid, bool running, const char *ip, const char *state, int64_t updated_at,
    char *out, size_t size)
{
    PtcNetJson json = net_json_output(out, size);
    if (!config_valid(config)) return false;
    net_json_put(&json, "{\"version\":1,\"release_id\":");
    json_quote(&json, release_id);
    net_json_format(&json, ",\"pid\":%" PRIu64 ",\"running\":%s,\"lan_enabled\":%s,\"ip\":",
        pid, net_bool(running), net_bool(config->lan_enabled));
    json_quote(&json, ip);
    net_json_format(&json, ",\"port\":%u,\"key_epoch\":%" PRIu32 ",\"state\":",
        (unsigned)config->lan_port, config->key_epoch);
    json_quote(&json, state);
    net_json_format(&json, ",\"updated_at\":%" PRId64 "}\n", updated_at);
    return json.ok;
}
