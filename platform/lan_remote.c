#include "lan_remote.h"
#include "../common/crypto/sha256.h"

#include "../common/protocol/remote_auth.h"
#include "../net_companion/net_config.h"
#include "../net_companion/net_json.h"

#define CREDENTIALS_SIZE 4096
#define BOOT_FLAG "flags/boot2.flag"

const uint16_t ptc_lan_remote_presets[PTC_LAN_REMOTE_PRESET_COUNT] = {
    PLAYWISE_NET_DEFAULT_PORT, 8788, 8080, 8888,
};

typedef struct {
    char path[320];
    char original[512];
    PtcStorageReadResult read;
    PtcNetConfig config;
} LanConfigFile;

void ptc_lan_remote_clear(void *buffer, size_t size)
{
    volatile unsigned char *p = buffer;
    while (size--) *p++ = 0;
}

static PtcStorageReadResult read_status(PtcStorage *storage, const char *path, char *out, size_t size)
{
    if (storage->vtable->read_text_status)
        return storage->vtable->read_text_status(storage, path, out, size);
    if (storage->vtable->read_text(storage, path, out, size)) return PTC_STORAGE_READ_OK;
    return storage->vtable->exists(storage, path) ? PTC_STORAGE_READ_FAILED : PTC_STORAGE_READ_MISSING;
}

static bool read_file(PtcStorage *storage, const char *root, const char *name, char *out, size_t size)
{
    char path[320];
    return net_path(path, root, name) && storage->vtable->read_text(storage, path, out, size);
}

static bool file_exists(PtcStorage *storage, const char *root, const char *name)
{
    char path[320];
    return net_path(path, root, name) && storage->vtable->exists(storage, path);
}

static bool read_device_id(PtcStorage *storage, const char *root, char *out, size_t size)
{
    char text[4096];
    const char *const name = "device_id";
    JsonSpan field;
    if (read_file(storage, root, "config.json", text, sizeof(text)) &&
        net_json_fields(text, &name, &field, 1, false) &&
        net_json_string(field, out, size) && ptc_device_id_valid(out)) return true;
    out[0] = '\0';
    return false;
}

static bool read_remote_secret(PtcStorage *storage, const char *root, char secret[65])
{
    char text[CREDENTIALS_SIZE];
    const char *const name = "remote_secret";
    JsonSpan field;
    bool ok = read_file(storage, root, "credentials.json", text, sizeof(text)) &&
        net_json_fields(text, &name, &field, 1, false) &&
        net_json_string(field, secret, 65) && ptc_remote_secret_valid(secret);
    ptc_lan_remote_clear(text, sizeof(text));
    return ok;
}

static bool ipv4_valid(const char *ip)
{
    unsigned octets = 0;
    if (!ip) return false;
    do {
        const char *start = ip;
        unsigned value = 0, digits = 0;
        while (decimal_digit(*ip)) {
            if (++digits > 3) return false;
            value = value * 10u + (unsigned)(*ip++ - '0');
        }
        if (!digits || (digits > 1 && *start == '0') || value > 255 || ++octets > 4) return false;
        if (!*ip) return octets == 4;
    } while (*ip++ == '.');
    return false;
}

static void probe_runtime(PtcStorage *storage, const char *root, PtcLanRemoteStatus *out)
{
    static const char *const names[] = {"version", "running", "ip", "port", "key_epoch", "state", "updated_at"};
    char text[512], ip[46], state[32];
    JsonSpan fields[7];
    bool running;
    uint64_t version, port, epoch;
    int64_t updated;
    if (!read_file(storage, root, "handover/net-runtime.json", text, sizeof(text)) ||
        !net_json_fields(text, names, fields, 7, false) ||
        !json_uint64(fields[0], &version) || version != 1 ||
        !net_json_bool(fields[1], &running) || !net_json_string(fields[2], ip, sizeof(ip)) ||
        (*ip && !ipv4_valid(ip)) || !json_uint64(fields[3], &port) ||
        port > UINT16_MAX || !ptc_remote_port_valid((uint32_t)port) ||
        !json_uint64(fields[4], &epoch) || !epoch || epoch > UINT32_MAX ||
        !net_json_string(fields[5], state, sizeof(state)) || !*state ||
        !fields[6].start || !json_int64(fields[6], &updated)) return;
    out->runtime_present = true;
    out->running = running;
    out->runtime_port = (uint16_t)port;
    out->runtime_key_epoch = (uint32_t)epoch;
    out->updated_at = updated;
    strcpy(out->ip, ip);
    strcpy(out->runtime_state, state);
    const char *release_field = "release_id";
    JsonSpan release_span;
    if (net_json_fields(text, &release_field, &release_span, 1, false))
        (void)net_json_string(release_span, out->runtime_release, sizeof(out->runtime_release));
    const char *pid_field = "pid";
    JsonSpan pid;
    if (net_json_fields(text, &pid_field, &pid, 1, false) && json_uint64(pid, &out->runtime_pid)) {
        PtcSha256Ctx hash;
        ptc_sha256_init(&hash);
        ptc_sha256_update(&hash, (const uint8_t *)text, strlen(text));
        ptc_sha256_final(&hash, out->runtime_digest);
    }
}

bool ptc_lan_remote_renew(PtcLanRemoteStatus *status, const PtcIpcNetHeartbeat *beat, const char *release)
{
    if (!status->runtime_present || !status->running || !status->runtime_pid || beat->pid != status->runtime_pid ||
        !memchr(beat->release, 0, sizeof(beat->release)) || strcmp(beat->release, release) ||
        memcmp(beat->digest, status->runtime_digest, sizeof(beat->digest)) ||
        beat->updated_at < status->updated_at) return false;
    status->updated_at = beat->updated_at;
    return true;
}

bool ptc_lan_remote_probe(PtcStorage *storage, const char *app_root, const char *content_root,
                          PtcLanRemoteStatus *out)
{
    PtcNetConfig config;
    char secret[65];
    if (!out) return false;
    *out = (PtcLanRemoteStatus){0};
    if (!storage || !app_root || !content_root) return false;
    ptc_net_config_default(&config);
    out->config_valid = ptc_net_load_config(storage, app_root, &config);
    out->lan_enabled = config.lan_enabled;
    out->lan_port = config.lan_port;
    out->key_epoch = config.key_epoch;
    (void)read_device_id(storage, app_root, out->device_id, sizeof(out->device_id));
    out->has_remote_secret = read_remote_secret(storage, app_root, secret);
    ptc_lan_remote_clear(secret, sizeof(secret));
    out->nsp_installed = file_exists(storage, content_root, "exefs.nsp");
    out->boot2_enabled = file_exists(storage, content_root, BOOT_FLAG);
    out->web_bundle_ready = file_exists(storage, app_root, "web/index.html.gz");
    probe_runtime(storage, app_root, out);
    return true;
}

static void restore_file(PtcStorage *storage, const char *path, const char *previous,
                         PtcStorageReadResult read)
{
    if (read == PTC_STORAGE_READ_OK) {
        (void)storage->vtable->write_text_atomic(storage, path, previous);
    } else if (storage->vtable->exists(storage, path)) {
        (void)storage->vtable->remove_path(storage, path);
    }
}

static bool load_config(PtcStorage *storage, const char *root, LanConfigFile *file)
{
    if (!storage || !root || !net_path(file->path, root, "remote.json")) return false;
    ptc_net_config_default(&file->config);
    file->read = read_status(storage, file->path, file->original, sizeof(file->original));
    return file->read == PTC_STORAGE_READ_MISSING || (file->read == PTC_STORAGE_READ_OK &&
        ptc_net_config_parse(file->original, &file->config));
}

static bool write_config(PtcStorage *storage, const LanConfigFile *file)
{
    char text[128];
    if (!ptc_net_config_format(&file->config, text, sizeof(text))) return false;
    if (storage->vtable->write_text_atomic(storage, file->path, text)) return true;
    restore_file(storage, file->path, file->original, file->read);
    return false;
}

/* Splice the top-level value so other fields retain their exact JSON representation. */
static bool update_secret(PtcStorage *storage, const char *root, const uint8_t random_bytes[32],
                          const LanConfigFile *rotation)
{
    static const char initial[] = "{\"version\":1}";
    const char *const name = "remote_secret";
    char path[320], original[CREDENTIALS_SIZE], edited[CREDENTIALS_SIZE], secret[65];
    JsonSpan field;
    bool ok = false;
    if (!net_path(path, root, "credentials.json")) return false;
    PtcStorageReadResult read = read_status(storage, path, original, sizeof(original));
    if (read == PTC_STORAGE_READ_MISSING) strcpy(original, initial);
    if (read == PTC_STORAGE_READ_FAILED || !net_json_fields(original, &name, &field, 1, false))
        goto done;
    if (!rotation && net_json_string(field, secret, sizeof(secret)) && ptc_remote_secret_valid(secret)) {
        ok = true;
        goto done;
    }
    if (!random_bytes || !ptc_hex_from_random(random_bytes, 32, secret, sizeof(secret))) goto done;

    PtcNetJson output = net_json_output(edited, sizeof(edited));
    if (field.start) {
        net_json_text(&output, original, (size_t)(field.start - original));
    } else {
        field.end = strrchr(original, '}');
        net_json_text(&output, original, (size_t)(field.end - original));
        if (*json_space(json_space(original) + 1) != '}') net_json_put(&output, ",");
        net_json_put(&output, "\"remote_secret\":");
    }
    net_json_format(&output, "\"%s\"", secret);
    net_json_put(&output, field.end);
    if (!output.ok) goto done;
    if (!storage->vtable->write_text_atomic(storage, path, edited)) {
        restore_file(storage, path, original, read);
        goto done;
    }
    ok = !rotation || write_config(storage, rotation);
    if (!ok) restore_file(storage, path, original, read);
done:
    ptc_lan_remote_clear(secret, sizeof(secret));
    ptc_lan_remote_clear(edited, sizeof(edited));
    ptc_lan_remote_clear(original, sizeof(original));
    return ok;
}

bool ptc_lan_remote_set_enabled(PtcStorage *storage, const char *app_root, const char *content_root,
                               bool enabled, const uint8_t random_bytes[32], bool allow_uninstalled)
{
    char flag_path[320];
    LanConfigFile file;
    if (!content_root || !net_path(flag_path, content_root, BOOT_FLAG) ||
        !load_config(storage, app_root, &file)) return false;
    if (enabled &&
        ((!allow_uninstalled && (!file_exists(storage, content_root, "exefs.nsp") ||
                                 !file_exists(storage, app_root, "web/index.html.gz"))) ||
         !update_secret(storage, app_root, random_bytes, NULL))) return false;

    file.config.lan_enabled = enabled;
    if (!write_config(storage, &file)) return false;
    if (!enabled) {
        /* Keep the listener disabled even if removing the marker needs a retry. */
        return !storage->vtable->exists(storage, flag_path) || storage->vtable->remove_path(storage, flag_path);
    }
    if (storage->vtable->exists(storage, flag_path) ||
        storage->vtable->write_text_atomic(storage, flag_path, "1\n")) return true;
    restore_file(storage, file.path, file.original, file.read);
    return false;
}

bool ptc_lan_remote_set_port(PtcStorage *storage, const char *app_root, uint16_t port)
{
    LanConfigFile file;
    if (!ptc_remote_port_valid(port) || !load_config(storage, app_root, &file)) return false;
    file.config.lan_port = port;
    return write_config(storage, &file);
}

bool ptc_lan_remote_rotate_secret(PtcStorage *storage, const char *app_root,
                                  const uint8_t random_bytes[32], uint32_t *new_epoch_out)
{
    LanConfigFile file;
    if (!load_config(storage, app_root, &file)) return false;
    file.config.key_epoch = file.config.key_epoch == UINT32_MAX ? 1 : file.config.key_epoch + 1;
    if (!update_secret(storage, app_root, random_bytes, &file)) return false;
    if (new_epoch_out) *new_epoch_out = file.config.key_epoch;
    return true;
}

bool ptc_lan_remote_build_pairing_url(PtcStorage *storage, const char *app_root, const char *ip,
                                     uint16_t port, char *url_out, size_t url_size)
{
    char device[PTC_DEVICE_ID_MAX_LEN + 1], secret[65];
    int length = -1;
    if (!url_out || !url_size) return false;
    ptc_lan_remote_clear(url_out, url_size);
    if (storage && app_root && ipv4_valid(ip) && ptc_remote_port_valid(port) &&
        read_device_id(storage, app_root, device, sizeof(device)) &&
        read_remote_secret(storage, app_root, secret))
        length = snprintf(url_out, url_size, "http://%s:%u/#d=%s&k=%s", ip, (unsigned)port, device, secret);
    ptc_lan_remote_clear(secret, sizeof(secret));
    if (length >= 0 && (size_t)length < url_size) return true;
    ptc_lan_remote_clear(url_out, url_size);
    return false;
}
