#include "sysmodule_internal.h"
#include "../platform/config_backup.h"
#include <errno.h>

enum { RULES_TEXT_SIZE = 6144 };

#ifdef PTC_RESOURCE_TEST
unsigned ptc_resource_rules_parses, ptc_resource_state_parses;
#endif

void join_path(char *out, size_t out_size, const char *a, const char *b)
{
    snprintf(out, out_size, "%s/%s", a, b);
}

bool daily_log_path(PtcSysmodule *sysmodule, PtcClockSnapshot now, const char *name,
    char *out, size_t out_size)
{
    char date[11];
    if (now.unix_seconds < PTC_DAY_INDEX_EPOCH_UNIX || !ptc_format_date(now.day_index, date)) {
        return snprintf(out, out_size, "%s/logs/undated/%s/%s", sysmodule->app_root, sysmodule->boot_id, name) > 0;
    }
    return snprintf(out, out_size, "%s/logs/%s/%s", sysmodule->app_root, date, name) > 0;
}

static bool metadata_equal(const PtcStorageMetadata *a, const PtcStorageMetadata *b)
{
    return a->type == b->type && a->modified_time_valid == b->modified_time_valid &&
        (!a->modified_time_valid || a->modified_unix_seconds == b->modified_unix_seconds) &&
        a->size_valid == b->size_valid && (!a->size_valid || a->size == b->size);
}

static bool read_cached_text(PtcSysmodule *sysmodule, const char *relative, char *cache, size_t cache_size,
    PtcStorageMetadata *cached_meta, bool *cache_valid, char *out, size_t out_size, bool missing_is_empty)
{
    char path[320];
    PtcStorageMetadata current;
    join_path(path, sizeof(path), sysmodule->app_root, relative);
    if (!sysmodule->storage->vtable->metadata || !sysmodule->storage->vtable->metadata(sysmodule->storage, path, &current)) {
        *cache_valid = false;
        return false;
    }
    if (current.type == PTC_STORAGE_ENTRY_MISSING && missing_is_empty) {
        cache[0] = '\0'; *cached_meta = current; *cache_valid = true; out[0] = '\0'; return true;
    }
    if (current.type != PTC_STORAGE_ENTRY_FILE) { *cache_valid = false; return false; }
    if (*cache_valid && metadata_equal(cached_meta, &current)) {
        if (strlen(cache) >= out_size) return false;
        snprintf(out, out_size, "%s", cache);
        return true;
    }
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, cache, cache_size)) { *cache_valid = false; return false; }
    sysmodule->config_read_in_tick = true;
    *cached_meta = current;
    *cache_valid = true;
    if (strlen(cache) >= out_size) return false;
    snprintf(out, out_size, "%s", cache);
    return true;
}

/* Keep the existing metadata checks on every load. Only successful parses
   are reusable; a failed read/parse must never expose an earlier snapshot. */
static bool read_parsed_source(PtcSysmodule *sysmodule, const char *relative,
    PtcStorageMetadata *cached_meta, bool *valid, char *text, size_t size, bool *hit)
{
    char path[320];
    PtcStorageMetadata current;
    *hit = false;
    join_path(path, sizeof(path), sysmodule->app_root, relative);
    if (!sysmodule->storage->vtable->metadata ||
        !sysmodule->storage->vtable->metadata(sysmodule->storage, path, &current) ||
        (current.type != PTC_STORAGE_ENTRY_FILE && current.type != PTC_STORAGE_ENTRY_MISSING)) {
        *valid = false;
        return false;
    }
    if (*valid && metadata_equal(cached_meta, &current)) {
        *hit = true;
        return true;
    }
    *valid = false;
    text[0] = '\0';
    if (current.type == PTC_STORAGE_ENTRY_FILE &&
        !sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, size)) return false;
    *cached_meta = current;
    return true;
}

void invalidate_all_caches(PtcSysmodule *sysmodule)
{
    sysmodule->verified_build[0] = '\0';
    sysmodule->calendar_validation.index_sha256[0] = '\0';
    sysmodule->dock_recheck_at = 0;
    sysmodule->config_cache_valid = false;
    sysmodule->config_read_in_tick = false;
    sysmodule->rules_cache_valid = false;
    sysmodule->state_cache_valid = false;
    /* 失效之后磁盘内容才是权威来源（回滚刚写回前像，或外部要求重载）。尚未落盘
       的采样随之丢弃：下一次读数会把这段差值重新按保守口径计入，不会凭空退还。 */
    sysmodule->state_dirty = false;
    sysmodule->state_persisted_valid = false;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        ++p;
    }
    return p;
}

static const char *find_key(const char *text, const char *key)
{
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    return strstr(text, pattern);
}

bool json_string(const char *text, const char *key, char *out, size_t out_size)
{
    const char *pos = find_key(text, key);
    const char *start;
    const char *end;
    if (!pos) {
        return false;
    }
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) {
        return false;
    }
    pos = skip_ws(pos + 1);
    if (*pos != '"') {
        return false;
    }
    start = pos + 1;
    end = strchr(start, '"');
    if (!end || (size_t)(end - start) >= out_size) {
        return false;
    }
    memcpy(out, start, (size_t)(end - start));
    out[end - start] = '\0';
    return true;
}

static bool json_i64(const char *text, const char *key, int64_t *out)
{
    const char *pos = find_key(text, key);
    char *endptr;
    long long value;
    if (!pos) {
        return false;
    }
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) {
        return false;
    }
    pos = skip_ws(pos + 1);
    value = strtoll(pos, &endptr, 10);
    if (endptr == pos) {
        return false;
    }
    *out = (int64_t)value;
    return true;
}

static bool json_u16(const char *text, const char *key, uint16_t *out)
{
    int64_t value;
    if (!json_i64(text, key, &value) || value < 0 || value > 65535) {
        return false;
    }
    *out = (uint16_t)value;
    return true;
}

static bool json_u64(const char *text, const char *key, uint64_t *out)
{
    const char *pos = find_key(text, key);
    char *endptr;
    unsigned long long value;
    if (!pos) return false;
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) return false;
    pos = skip_ws(pos + 1);
    if (*pos == '-') return false;
    value = strtoull(pos, &endptr, 10);
    if (endptr == pos) return false;
    *out = (uint64_t)value;
    return true;
}

bool json_bool_value(const char *text, const char *key, bool *out)
{
    const char *pos = find_key(text, key);
    if (!pos) {
        return false;
    }
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) {
        return false;
    }
    pos = skip_ws(pos + 1);
    if (strncmp(pos, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(pos, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

static void setup_state_default(PtcSetupState *setup)
{
    memset(setup, 0, sizeof(*setup));
    snprintf(setup->phase, sizeof(setup->phase), "unconfigured");
    snprintf(setup->compatibility_status, sizeof(setup->compatibility_status), "pending");
}

/* 轮次到期探测只需知道 released 宽限何时到期；每次成功读写 setup 时同步。 */
static void note_setup_activation(PtcSysmodule *sysmodule, const PtcSetupState *setup)
{
    sysmodule->setup_activate_after_hint =
        strcmp(setup->phase, "released") == 0 && setup->activate_after > 0 ? setup->activate_after : 0;
}

bool load_setup_state(PtcSysmodule *sysmodule, PtcSetupState *setup)
{
    char path[320];
    char text[4096];
    int64_t version;
    bool valid;
    setup_state_default(setup);
    sysmodule->setup_activate_after_hint = 0;
    join_path(path, sizeof(path), sysmodule->app_root, "setup.json");
    const PtcStorageVTable *io = sysmodule->storage->vtable;
    if (io->read_text_status) {
        PtcStorageReadResult result = io->read_text_status(sysmodule->storage, path, text, sizeof(text));
        if (result == PTC_STORAGE_READ_MISSING) return true;
        if (result != PTC_STORAGE_READ_OK) return false;
    } else {
        if (!io->exists(sysmodule->storage, path)) return true;
        if (!io->read_text(sysmodule->storage, path, text, sizeof(text))) return false;
    }
    if (!json_i64(text, "version", &version) || version != 1 ||
        !json_string(text, "phase", setup->phase, sizeof(setup->phase))) {
        return false;
    }
    (void)json_bool_value(text, "restriction_cleared", &setup->restriction_cleared);
    if (!json_string(text, "compatibility_status", setup->compatibility_status, sizeof(setup->compatibility_status))) {
        snprintf(setup->compatibility_status, sizeof(setup->compatibility_status),
            strcmp(setup->phase, "active") == 0 ? "accepted" : "pending");
    }
    (void)json_bool_value(text, "snapshot_available", &setup->snapshot_available);
    (void)json_i64(text, "activate_after", &setup->activate_after);
    (void)json_bool_value(text, "handover_today_pending", &setup->handover_today_pending);
    (void)json_u16(text, "handover_day_index", &setup->handover_day_index);
    (void)json_bool_value(text, "handover_unlimited", &setup->handover_unlimited);
    (void)json_u16(text, "handover_minutes", &setup->handover_minutes);
    (void)json_bool_value(text, "handover_remaining_available", &setup->handover_remaining_available);
    (void)json_u16(text, "handover_remaining_minutes", &setup->handover_remaining_minutes);
    (void)json_string(text, "last_error", setup->last_error, sizeof(setup->last_error));
    valid = strcmp(setup->phase, "unconfigured") == 0 || strcmp(setup->phase, "compatibility_pending") == 0 ||
        strcmp(setup->phase, "protection") == 0 || strcmp(setup->phase, "pending") == 0 || strcmp(setup->phase, "released") == 0 ||
        strcmp(setup->phase, "active") == 0 || strcmp(setup->phase, "failed") == 0 ||
        strcmp(setup->phase, "restored") == 0;
    if (valid) note_setup_activation(sysmodule, setup);
    return valid;
}

bool save_setup_state(PtcSysmodule *sysmodule, const PtcSetupState *setup)
{
    char path[320];
    char text[512];
    join_path(path, sizeof(path), sysmodule->app_root, "setup.json");
    snprintf(text, sizeof(text),
        "{\"version\":1,\"phase\":\"%s\",\"compatibility_status\":\"%s\",\"restriction_cleared\":%s,"
        "\"snapshot_available\":%s,\"activate_after\":%lld,\"handover_today_pending\":%s,"
        "\"handover_day_index\":%u,\"handover_unlimited\":%s,\"handover_minutes\":%u,"
        "\"handover_remaining_available\":%s,\"handover_remaining_minutes\":%u,\"last_error\":\"%s\"}\n",
        setup->phase,
        setup->compatibility_status,
        setup->restriction_cleared ? "true" : "false",
        setup->snapshot_available ? "true" : "false",
        (long long)setup->activate_after,
        setup->handover_today_pending ? "true" : "false",
        (unsigned int)setup->handover_day_index,
        setup->handover_unlimited ? "true" : "false",
        (unsigned int)setup->handover_minutes,
        setup->handover_remaining_available ? "true" : "false",
        (unsigned int)setup->handover_remaining_minutes,
        setup->last_error);
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text)) return false;
    note_setup_activation(sysmodule, setup);
    return true;
}

static void bytes_hex(char *out, size_t out_size, const uint8_t *data, size_t size)
{
    static const char HEX[] = "0123456789abcdef";
    size_t i;
    if (!out || out_size < size * 2U + 1U) return;
    for (i = 0; i < size; ++i) {
        out[i * 2U] = HEX[(data[i] >> 4) & 0x0fU];
        out[i * 2U + 1U] = HEX[data[i] & 0x0fU];
    }
    out[size * 2U] = '\0';
}

static int hex_digit(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static bool hex_bytes(const char *text, uint8_t *out, size_t size)
{
    size_t i;
    if (!text || strlen(text) != size * 2U) return false;
    for (i = 0; i < size; ++i) {
        int hi = hex_digit(text[i * 2U]);
        int lo = hex_digit(text[i * 2U + 1U]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static void snapshot_sha256(char out[65], const PtcPctlSettingsSnapshot *snapshot)
{
    PtcSha256Ctx ctx;
    uint8_t digest[PTC_SHA256_DIGEST_SIZE];
    uint8_t timer = snapshot->timer_enabled ? 1U : 0U;
    ptc_sha256_init(&ctx);
    ptc_sha256_update(&ctx, snapshot->data, snapshot->size);
    ptc_sha256_update(&ctx, &timer, 1U);
    ptc_sha256_final(&ctx, digest);
    bytes_hex(out, 65U, digest, sizeof(digest));
}

bool save_install_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot, int64_t captured_at)
{
    char path[320];
    char settings_hex[(PTC_PCTL_OPAQUE_SETTINGS_SIZE * 2U) + 1U];
    char digest[65];
    char text[512];
    join_path(path, sizeof(path), sysmodule->app_root, "backups/install_pctl_snapshot.json");
    if (sysmodule->storage->vtable->exists(sysmodule->storage, path)) return true;
    if (!snapshot || snapshot->size != PTC_PCTL_OPAQUE_SETTINGS_SIZE) return false;
    bytes_hex(settings_hex, sizeof(settings_hex), snapshot->data, snapshot->size);
    snapshot_sha256(digest, snapshot);
    snprintf(text, sizeof(text),
        "{\"version\":1,\"captured_at\":%lld,\"size\":%u,\"timer_enabled\":%s,"
        "\"settings_hex\":\"%s\",\"sha256\":\"%s\"}\n",
        (long long)captured_at, (unsigned int)snapshot->size,
        snapshot->timer_enabled ? "true" : "false", settings_hex, digest);
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text);
}

bool load_install_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot)
{
    char path[320];
    char text[1024];
    char settings_hex[(PTC_PCTL_OPAQUE_SETTINGS_SIZE * 2U) + 1U];
    char expected_digest[65];
    char actual_digest[65];
    int64_t version;
    int64_t size;
    bool timer_enabled;
    join_path(path, sizeof(path), sysmodule->app_root, "backups/install_pctl_snapshot.json");
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, sizeof(text)) ||
        !json_i64(text, "version", &version) || version != 1 ||
        !json_i64(text, "size", &size) || size != PTC_PCTL_OPAQUE_SETTINGS_SIZE ||
        !json_bool_value(text, "timer_enabled", &timer_enabled) ||
        !json_string(text, "settings_hex", settings_hex, sizeof(settings_hex)) ||
        !json_string(text, "sha256", expected_digest, sizeof(expected_digest))) {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->size = (uint32_t)size;
    snapshot->timer_enabled = timer_enabled;
    if (!hex_bytes(settings_hex, snapshot->data, snapshot->size)) return false;
    snapshot_sha256(actual_digest, snapshot);
    return strcmp(actual_digest, expected_digest) == 0;
}

static bool save_snapshot_file(PtcSysmodule *sysmodule, const char *relative,
    const PtcPctlSettingsSnapshot *snapshot, int64_t captured_at)
{
    char path[320];
    char settings_hex[(PTC_PCTL_OPAQUE_SETTINGS_SIZE * 2U) + 1U];
    char digest[65];
    char text[512];
    if (!snapshot || snapshot->size != PTC_PCTL_OPAQUE_SETTINGS_SIZE) return false;
    join_path(path, sizeof(path), sysmodule->app_root, relative);
    bytes_hex(settings_hex, sizeof(settings_hex), snapshot->data, snapshot->size);
    snapshot_sha256(digest, snapshot);
    snprintf(text, sizeof(text),
        "{\"version\":1,\"captured_at\":%lld,\"size\":%u,\"timer_enabled\":%s,"
        "\"settings_hex\":\"%s\",\"sha256\":\"%s\"}\n",
        (long long)captured_at, (unsigned int)snapshot->size,
        snapshot->timer_enabled ? "true" : "false", settings_hex, digest);
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text);
}

static bool load_snapshot_file(PtcSysmodule *sysmodule, const char *relative, PtcPctlSettingsSnapshot *snapshot)
{
    char path[320];
    char text[1024];
    char settings_hex[(PTC_PCTL_OPAQUE_SETTINGS_SIZE * 2U) + 1U];
    char expected_digest[65];
    char actual_digest[65];
    int64_t version;
    int64_t size;
    bool timer_enabled;
    join_path(path, sizeof(path), sysmodule->app_root, relative);
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, sizeof(text)) ||
        !json_i64(text, "version", &version) || version != 1 ||
        !json_i64(text, "size", &size) || size != PTC_PCTL_OPAQUE_SETTINGS_SIZE ||
        !json_bool_value(text, "timer_enabled", &timer_enabled) ||
        !json_string(text, "settings_hex", settings_hex, sizeof(settings_hex)) ||
        !json_string(text, "sha256", expected_digest, sizeof(expected_digest))) return false;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->size = (uint32_t)size;
    snapshot->timer_enabled = timer_enabled;
    if (!hex_bytes(settings_hex, snapshot->data, snapshot->size)) return false;
    snapshot_sha256(actual_digest, snapshot);
    return strcmp(actual_digest, expected_digest) == 0;
}

bool save_bedtime_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot,
    const PtcBedtimeEvaluation *evaluation, int64_t captured_at)
{
    char path[320];
    char meta[320];
    if (!snapshot || !evaluation || !evaluation->active ||
        !save_snapshot_file(sysmodule, "backups/bedtime_pctl_snapshot.json", snapshot, captured_at)) return false;
    join_path(path, sizeof(path), sysmodule->app_root, "backups/bedtime_active.json");
    snprintf(meta, sizeof(meta),
        "{\"version\":1,\"window_instance_id\":%llu,\"start_day_index\":%u,"
        "\"captured_at\":%lld}\n",
        (unsigned long long)evaluation->window_instance_id, evaluation->start_day_index,
        (long long)captured_at);
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, meta);
}

bool load_bedtime_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot,
    uint64_t *window_instance_id, uint16_t *start_day_index)
{
    char path[320];
    char meta[512];
    int64_t version;
    join_path(path, sizeof(path), sysmodule->app_root, "backups/bedtime_active.json");
    return sysmodule->storage->vtable->read_text(sysmodule->storage, path, meta, sizeof(meta)) &&
        json_i64(meta, "version", &version) && version == 1 &&
        json_u64(meta, "window_instance_id", window_instance_id) &&
        json_u16(meta, "start_day_index", start_day_index) &&
        load_snapshot_file(sysmodule, "backups/bedtime_pctl_snapshot.json", snapshot);
}

void clear_bedtime_snapshot(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "backups/bedtime_active.json");
    (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
    join_path(path, sizeof(path), sysmodule->app_root, "backups/bedtime_pctl_snapshot.json");
    (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
}

bool save_eye_care_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot,
    int64_t captured_at)
{
    return save_snapshot_file(sysmodule, "backups/eye_care_pctl_snapshot.json", snapshot, captured_at);
}

bool save_dock_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot, int64_t captured_at)
{
    return save_snapshot_file(sysmodule, "backups/dock_pctl_snapshot.json", snapshot, captured_at);
}

bool load_dock_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot)
{
    return load_snapshot_file(sysmodule, "backups/dock_pctl_snapshot.json", snapshot);
}

void clear_dock_snapshot(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "backups/dock_pctl_snapshot.json");
    if (sysmodule->storage->vtable->exists(sysmodule->storage, path))
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
}

bool load_eye_care_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot)
{
    return load_snapshot_file(sysmodule, "backups/eye_care_pctl_snapshot.json", snapshot);
}

void clear_eye_care_snapshot(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "backups/eye_care_pctl_snapshot.json");
    (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
}

bool recovery_path_exists(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "recovery/active/meta.json");
    return sysmodule->storage->vtable->exists(sysmodule->storage, path);
}

bool recovery_owned_by(PtcSysmodule *sysmodule, const PtcRequest *request)
{
    char path[320], meta[1024], owner[80];
    join_path(path, sizeof(path), sysmodule->app_root, "recovery/active/meta.json");
    return sysmodule->storage->vtable->read_text(sysmodule->storage, path, meta, sizeof(meta)) &&
        json_string(meta, "request_id", owner, sizeof(owner)) &&
        strcmp(owner, request ? request->request_id : "enforce") == 0;
}

static bool backup_text_file(PtcSysmodule *sysmodule, const char *relative, const char *backup_relative, bool *existed)
{
    char source[320];
    char backup[320];
    PtcStorageMetadata metadata;
    char *text;
    bool ok;
    join_path(source, sizeof(source), sysmodule->app_root, relative);
    join_path(backup, sizeof(backup), sysmodule->app_root, backup_relative);
    if (!sysmodule->storage->vtable->metadata ||
        !sysmodule->storage->vtable->metadata(sysmodule->storage, source, &metadata) ||
        (metadata.type != PTC_STORAGE_ENTRY_FILE && metadata.type != PTC_STORAGE_ENTRY_MISSING)) return false;
    *existed = metadata.type == PTC_STORAGE_ENTRY_FILE;
    /* meta.json records confirmed absence. Rollback removes a newly created
       target in that case, even for old journals with empty placeholders. */
    if (!*existed) return true;
    if (sysmodule->storage->vtable->copy_file_atomic) {
        return sysmodule->storage->vtable->copy_file_atomic(sysmodule->storage, source, backup);
    }
    text = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    if (!text) return false;
    ok = sysmodule->storage->vtable->read_text(sysmodule->storage, source, text, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, backup, text);
    free(text);
    return ok;
}

static bool restore_text_file(PtcSysmodule *sysmodule, const char *relative, const char *backup_relative, bool existed)
{
    char target[320];
    char backup[320];
    char *text;
    bool ok;
    join_path(target, sizeof(target), sysmodule->app_root, relative);
    if (!existed) {
        return !sysmodule->storage->vtable->exists(sysmodule->storage, target) ||
            sysmodule->storage->vtable->remove_path(sysmodule->storage, target);
    }
    join_path(backup, sizeof(backup), sysmodule->app_root, backup_relative);
    if (sysmodule->storage->vtable->copy_file_atomic) {
        return sysmodule->storage->vtable->copy_file_atomic(sysmodule->storage, backup, target);
    }
    text = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    if (!text) return false;
    ok = sysmodule->storage->vtable->read_text(sysmodule->storage, backup, text, PTC_ACTIVITY_HISTORY_FILE_SIZE) &&
        sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, target, text);
    free(text);
    return ok;
}

bool recovery_begin(PtcSysmodule *sysmodule, const PtcRequest *request, PtcClockSnapshot now)
{
    PtcPctlSettingsSnapshot snapshot;
    char meta_path[320];
    char meta[1024];
    bool rules_existed;
    bool state_existed;
    bool ledger_existed;
    bool redemption_history_existed;
    bool activity_history_existed;
    bool calendar_active_existed;
    bool bedtime_snapshot_existed;
    bool bedtime_active_existed;
    bool eye_snapshot_existed;
    bool dock_snapshot_existed;
    bool config_existed, auth_existed, credentials_existed, catalog_existed, passcodes_existed;
    if (recovery_path_exists(sysmodule)) return recovery_owned_by(sysmodule, request);
    /* 事务前像与回滚都以磁盘上的 state.json 为准：合并落盘尚未写入的用量必须先
       提交，失败的控制写入才不会连同已观察到的消耗一起回滚。 */
    if (!ptc_sysmodule_flush_state(sysmodule)) return false;
    if (compact_nonce_ledger(sysmodule, now.day_index) != PTC_ERR_OK) return false;
    if (!sysmodule->pctl->vtable->snapshot_settings ||
        sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &snapshot) != PTC_ERR_OK ||
        !save_snapshot_file(sysmodule, "recovery/active/pctl_snapshot.json", &snapshot, now.unix_seconds) ||
        !backup_text_file(sysmodule, "config.json", "recovery/active/config.before", &config_existed) ||
        !backup_text_file(sysmodule, "auth.json", "recovery/active/auth.before", &auth_existed) ||
        !backup_text_file(sysmodule, "credentials.json", "recovery/active/credentials.before", &credentials_existed) ||
        !backup_text_file(sysmodule, "calendars/catalog.json", "recovery/active/catalog.before", &catalog_existed) ||
        !backup_text_file(sysmodule, "passcodes.json", "recovery/active/passcodes.before", &passcodes_existed) ||
        !backup_text_file(sysmodule, "rules.json", "recovery/active/rules.before", &rules_existed) ||
        !backup_text_file(sysmodule, "state.json", "recovery/active/state.before", &state_existed) ||
        !backup_text_file(sysmodule, "ledger/used_nonces.jsonl", "recovery/active/ledger.before", &ledger_existed) ||
        !backup_text_file(sysmodule, "ledger/redemption-history.jsonl",
            "recovery/active/redemption-history.before", &redemption_history_existed) ||
        !backup_text_file(sysmodule, "activity/history.jsonl",
            "recovery/active/activity-history.before", &activity_history_existed) ||
        !backup_text_file(sysmodule, "calendars/active.json",
            "recovery/active/calendar-active.before", &calendar_active_existed) ||
        !backup_text_file(sysmodule, "backups/bedtime_pctl_snapshot.json",
            "recovery/active/bedtime-snapshot.before", &bedtime_snapshot_existed) ||
        !backup_text_file(sysmodule, "backups/bedtime_active.json",
            "recovery/active/bedtime-active.before", &bedtime_active_existed) ||
        !backup_text_file(sysmodule, "backups/eye_care_pctl_snapshot.json",
            "recovery/active/eye-snapshot.before", &eye_snapshot_existed) ||
        !backup_text_file(sysmodule, "backups/dock_pctl_snapshot.json",
            "recovery/active/dock-snapshot.before", &dock_snapshot_existed)) {
        recovery_clear(sysmodule);
        return false;
    }
    join_path(meta_path, sizeof(meta_path), sysmodule->app_root, "recovery/active/meta.json");
    snprintf(meta, sizeof(meta),
        "{\"version\":1,\"request_id\":\"%s\",\"created_at\":%lld,"
        "\"rules_existed\":%s,\"state_existed\":%s,\"ledger_existed\":%s,"
        "\"redemption_history_existed\":%s,\"activity_history_existed\":%s,"
        "\"calendar_active_existed\":%s,\"bedtime_snapshot_existed\":%s,"
        "\"bedtime_active_existed\":%s,\"eye_snapshot_existed\":%s,\"dock_snapshot_existed\":%s,"
        "\"config_existed\":%s,\"auth_existed\":%s,\"credentials_existed\":%s,\"catalog_existed\":%s,"
        "\"passcodes_existed\":%s}\n",
        request && ptc_request_id_is_valid(request->request_id) ? request->request_id : "enforce",
        (long long)now.unix_seconds,
        rules_existed ? "true" : "false",
        state_existed ? "true" : "false",
        ledger_existed ? "true" : "false",
        redemption_history_existed ? "true" : "false",
        activity_history_existed ? "true" : "false",
        calendar_active_existed ? "true" : "false",
        bedtime_snapshot_existed ? "true" : "false",
        bedtime_active_existed ? "true" : "false",
        eye_snapshot_existed ? "true" : "false",
        dock_snapshot_existed ? "true" : "false",
        config_existed ? "true" : "false", auth_existed ? "true" : "false",
        credentials_existed ? "true" : "false", catalog_existed ? "true" : "false",
        passcodes_existed ? "true" : "false");
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, meta_path, meta)) {
        recovery_clear(sysmodule);
        return false;
    }
    return true;
}

void recovery_clear(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "recovery/active");
    if (sysmodule->storage->vtable->remove_tree) {
        (void)sysmodule->storage->vtable->remove_tree(sysmodule->storage, path);
    }
}

bool recovery_rollback(PtcSysmodule *sysmodule)
{
    char meta_path[320];
    char meta[1024];
    PtcPctlSettingsSnapshot original;
    PtcPctlSettingsSnapshot restored;
    PtcPctlStatus status;
    bool rules_existed;
    bool state_existed;
    bool ledger_existed;
    bool redemption_history_existed = false;
    bool redemption_history_tracked;
    bool activity_history_existed = false;
    bool activity_history_tracked;
    bool calendar_active_existed = false;
    bool calendar_active_tracked;
    bool bedtime_snapshot_existed = false;
    bool bedtime_snapshot_tracked;
    bool bedtime_active_existed = false;
    bool eye_snapshot_existed = false;
    bool bedtime_active_tracked;
    bool eye_snapshot_tracked;
    bool dock_snapshot_existed = false;
    bool dock_snapshot_tracked;
    bool raw_restored = false;
    bool timer_restored = false;
    PtcClockSnapshot now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    bool ok;
    if (!recovery_path_exists(sysmodule)) return true;
    join_path(meta_path, sizeof(meta_path), sysmodule->app_root, "recovery/active/meta.json");
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, meta_path, meta, sizeof(meta)) ||
        !json_bool_value(meta, "rules_existed", &rules_existed) ||
        !json_bool_value(meta, "state_existed", &state_existed) ||
        !json_bool_value(meta, "ledger_existed", &ledger_existed) ||
        !load_snapshot_file(sysmodule, "recovery/active/pctl_snapshot.json", &original)) return false;
    redemption_history_tracked = json_bool_value(
        meta, "redemption_history_existed", &redemption_history_existed);
    activity_history_tracked = json_bool_value(
        meta, "activity_history_existed", &activity_history_existed);
    calendar_active_tracked = json_bool_value(meta, "calendar_active_existed", &calendar_active_existed);
    bedtime_snapshot_tracked = json_bool_value(meta, "bedtime_snapshot_existed", &bedtime_snapshot_existed);
    bedtime_active_tracked = json_bool_value(meta, "bedtime_active_existed", &bedtime_active_existed);
    eye_snapshot_tracked = json_bool_value(meta, "eye_snapshot_existed", &eye_snapshot_existed);
    dock_snapshot_tracked = json_bool_value(meta, "dock_snapshot_existed", &dock_snapshot_existed);
    ok = restore_snapshot_exact(sysmodule, &original, &restored, &status,
        ptc_weekday_from_day_index(now.day_index), &raw_restored, &timer_restored) == PTC_ERR_OK;
    ok = restore_text_file(sysmodule, "rules.json", "recovery/active/rules.before", rules_existed) && ok;
    ok = restore_text_file(sysmodule, "state.json", "recovery/active/state.before", state_existed) && ok;
    ok = restore_text_file(sysmodule, "ledger/used_nonces.jsonl", "recovery/active/ledger.before", ledger_existed) && ok;
    if (redemption_history_tracked) {
        ok = restore_text_file(sysmodule, "ledger/redemption-history.jsonl",
            "recovery/active/redemption-history.before", redemption_history_existed) && ok;
    }
    if (activity_history_tracked) {
        ok = restore_text_file(sysmodule, "activity/history.jsonl",
            "recovery/active/activity-history.before", activity_history_existed) && ok;
    }
    if (calendar_active_tracked) {
        ok = restore_text_file(sysmodule, "calendars/active.json",
            "recovery/active/calendar-active.before", calendar_active_existed) && ok;
    }
    if (bedtime_snapshot_tracked) {
        ok = restore_text_file(sysmodule, "backups/bedtime_pctl_snapshot.json",
            "recovery/active/bedtime-snapshot.before", bedtime_snapshot_existed) && ok;
    }
    if (bedtime_active_tracked) {
        ok = restore_text_file(sysmodule, "backups/bedtime_active.json",
            "recovery/active/bedtime-active.before", bedtime_active_existed) && ok;
    }
    if (eye_snapshot_tracked) {
        ok = restore_text_file(sysmodule, "backups/eye_care_pctl_snapshot.json",
            "recovery/active/eye-snapshot.before", eye_snapshot_existed) && ok;
    }
    if (dock_snapshot_tracked)
        ok = restore_text_file(sysmodule, "backups/dock_pctl_snapshot.json",
            "recovery/active/dock-snapshot.before", dock_snapshot_existed) && ok;
    const char *names[] = {"config", "auth", "credentials", "catalog", "passcodes"};
    const char *files[] = {"config.json", "auth.json", "credentials.json", "calendars/catalog.json", "passcodes.json"};
    for (unsigned i = 0; i < 5; ++i) {
        char key[40], before[80]; bool existed;
        snprintf(key, sizeof(key), "%s_existed", names[i]);
        snprintf(before, sizeof(before), "recovery/active/%s.before", names[i]);
        if (json_bool_value(meta, key, &existed)) ok = restore_text_file(sysmodule, files[i], before, existed) && ok;
    }
    ok = config_backup_rollback_files(sysmodule) && ok;
    invalidate_all_caches(sysmodule);
    if (ok) recovery_clear(sysmodule);
    return ok;
}

static const char *rule_mode_name(PtcRuleMode mode)
{
    switch (mode) {
    case PTC_RULE_MODE_UNLIMITED:
        return "unlimited";
    case PTC_RULE_MODE_LIMIT:
    default:
        return "limit";
    }
}

static bool parse_rule_mode(const char *value, PtcRuleMode *out)
{
    if (strcmp(value, "limit") == 0) {
        *out = PTC_RULE_MODE_LIMIT;
        return true;
    }
    if (strcmp(value, "unlimited") == 0) {
        *out = PTC_RULE_MODE_UNLIMITED;
        return true;
    }
    return false;
}

const char *pctl_target_mode_name(PtcPctlTargetMode mode)
{
    switch (mode) {
    case PTC_PCTL_TARGET_UNLIMITED:
        return "unlimited";
    case PTC_PCTL_TARGET_BLOCKED:
        return "blocked";
    case PTC_PCTL_TARGET_LIMIT:
    default:
        return "limit";
    }
}

static bool parse_rule_array(const char *text, const char *key, PtcDayRule week[7])
{
    const char *pos = find_key(text, key);
    unsigned int i;
    if (!pos) {
        return false;
    }
    pos = strchr(pos, '[');
    if (!pos) {
        return false;
    }
    for (i = 0; i < 7; ++i) {
        const char *obj_start = strchr(pos, '{');
        const char *obj_end;
        char item[192];
        char mode[24];
        size_t len;
        if (!obj_start) {
            return false;
        }
        obj_end = strchr(obj_start, '}');
        if (!obj_end) {
            return false;
        }
        len = (size_t)(obj_end - obj_start + 1);
        if (len >= sizeof(item)) {
            return false;
        }
        memcpy(item, obj_start, len);
        item[len] = '\0';
        if (!json_string(item, "mode", mode, sizeof(mode)) ||
            !parse_rule_mode(mode, &week[i].mode)) {
            return false;
        }
        if (!json_u16(item, "minutes", &week[i].minutes)) {
            week[i].minutes = 0;
        }
        pos = obj_end + 1;
    }
    return true;
}

static bool parse_bedtime_mode(const char *value, PtcBedtimeOverrideMode *out)
{
    if (strcmp(value, "inherit") == 0) *out = PTC_BEDTIME_OVERRIDE_INHERIT;
    else if (strcmp(value, "disabled") == 0) *out = PTC_BEDTIME_OVERRIDE_DISABLED;
    else if (strcmp(value, "custom") == 0) *out = PTC_BEDTIME_OVERRIDE_CUSTOM;
    else return false;
    return true;
}

static const char *bedtime_mode_name(PtcBedtimeOverrideMode mode)
{
    switch (mode) {
    case PTC_BEDTIME_OVERRIDE_DISABLED: return "disabled";
    case PTC_BEDTIME_OVERRIDE_CUSTOM: return "custom";
    case PTC_BEDTIME_OVERRIDE_INHERIT:
    default: return "inherit";
    }
}

static bool parse_bedtime_array(const char *text, PtcBedtimeWindow week[7])
{
    const char *pos = find_key(text, "bedtime_week");
    unsigned int i;
    if (!pos || !(pos = strchr(pos, '['))) return false;
    for (i = 0; i < 7; ++i) {
        const char *start = strchr(pos, '{');
        const char *end;
        char item[192];
        size_t length;
        if (!start || !(end = strchr(start, '}'))) return false;
        length = (size_t)(end - start + 1);
        if (length >= sizeof(item)) return false;
        memcpy(item, start, length);
        item[length] = '\0';
        if (!json_bool_value(item, "enabled", &week[i].enabled) ||
            !json_u16(item, "start_minute", &week[i].start_minute) ||
            !json_u16(item, "end_minute", &week[i].end_minute)) return false;
        pos = end + 1;
    }
    return true;
}

bool sysmodule_environment_fingerprint(PtcSysmodule *sysmodule, char out[65])
{
    char path[320];
    char environment[1024];
    uint8_t digest[PTC_SHA256_DIGEST_SIZE];
    static const char HEX[] = "0123456789abcdef";
    size_t i;
    if (!sysmodule || !out) return false;
    join_path(path, sizeof(path), sysmodule->app_root, "environment.json");
    if (!sysmodule->storage->vtable->read_text(
            sysmodule->storage, path, environment, sizeof(environment))) return false;
    {
        PtcSha256Ctx hash;
        ptc_sha256_init(&hash);
        ptc_sha256_update(&hash, (const uint8_t *)environment, strlen(environment));
        ptc_sha256_final(&hash, digest);
    }
    for (i = 0; i < sizeof(digest); ++i) {
        out[i * 2] = HEX[digest[i] >> 4];
        out[i * 2 + 1] = HEX[digest[i] & 0x0fu];
    }
    out[64] = '\0';
    return true;
}


bool load_config(PtcSysmodule *sysmodule, PtcRuntimeConfig *config)
{
    char path[320];
    char text[6144];
    char credentials[512];
    int64_t version;
    join_path(path, sizeof(path), sysmodule->app_root, "config.json");
    if (!read_cached_text(sysmodule, "config.json", sysmodule->config_cache_text, sizeof(sysmodule->config_cache_text),
            &sysmodule->config_meta, &sysmodule->config_cache_valid, text, sizeof(text), false)) {
        return false;
    }
    if (!json_i64(text, "version", &version) || version != 1 ||
        !json_string(text, "device_id", config->device_id, sizeof(config->device_id))) {
        return false;
    }
    config->grant_secret[0] = '\0';
    join_path(path, sizeof(path), sysmodule->app_root, "credentials.json");
    if (sysmodule->storage->vtable->read_text(sysmodule->storage, path, credentials, sizeof(credentials))) {
        int64_t credentials_version;
        if (!json_i64(credentials, "version", &credentials_version) || credentials_version != 1 ||
            !json_string(credentials, "grant_secret", config->grant_secret, sizeof(config->grant_secret))) {
            return false;
        }
    }
    if (!json_u16(text, "max_add_minutes", &config->max_add_minutes)) {
        config->max_add_minutes = 240;
    }
    return true;
}

static bool parse_rules_text(const char *text, PtcRules *rules)
{
#ifdef PTC_RESOURCE_TEST
    ++ptc_resource_rules_parses;
#endif
    char mode[24];
    int64_t version;
    ptc_rules_default(rules);
    if (!json_i64(text, "version", &version) || (version != 1 && version != 2)) {
        return false;
    }
    {
        /* Parse the week into a scratch buffer and commit only on full success.
           ptc_rules_default() already seeded rules->week, so an empty, missing,
           or partially-corrupt array keeps the defaults atomically instead of
           leaving parse_rule_array's half-written days silently mixed with them
           (which would quietly replace a configured quota). */
        PtcDayRule parsed_week[7];
        if (parse_rule_array(text, "week", parsed_week)) {
            memcpy(rules->week, parsed_week, sizeof(rules->week));
        }
    }
    if (json_bool_value(text, "today_override_present", &rules->today_override.present)) {
        (void)json_u16(text, "today_override_day_index", &rules->today_override.day_index);
        if (json_string(text, "today_override_mode", mode, sizeof(mode))) {
            (void)parse_rule_mode(mode, &rules->today_override.rule.mode);
        }
        (void)json_u16(text, "today_override_minutes", &rules->today_override.rule.minutes);
    }
    if (json_bool_value(text, "scheduled_override_enabled", &rules->scheduled_override.enabled)) {
        (void)json_u16(text, "scheduled_override_start_day_index", &rules->scheduled_override.start_day_index);
        (void)json_u16(text, "scheduled_override_end_day_index", &rules->scheduled_override.end_day_index);
        if (json_string(text, "scheduled_override_mode", mode, sizeof(mode))) {
            (void)parse_rule_mode(mode, &rules->scheduled_override.rule.mode);
        }
        (void)json_u16(text, "scheduled_override_minutes", &rules->scheduled_override.rule.minutes);
        if (!ptc_scheduled_override_is_valid(&rules->scheduled_override)) return false;
    }
    if (json_u16(text, "daily_buffer_minutes", &rules->autonomy_policy.daily_buffer_minutes) &&
        !ptc_autonomy_policy_is_valid(&rules->autonomy_policy)) return false;
    if (find_key(text, "eye_care_enabled")) {
        if (!json_bool_value(text, "eye_care_enabled", &rules->eye_care.enabled) ||
            !json_u16(text, "eye_care_play_minutes", &rules->eye_care.play_minutes) ||
            !json_u16(text, "eye_care_rest_minutes", &rules->eye_care.rest_minutes) ||
            !ptc_eye_care_policy_is_valid(&rules->eye_care)) return false;
    }
    if ((find_key(text, "force_docked") &&
         !json_bool_value(text, "force_docked", &rules->dock_policy.force_docked)) ||
        (find_key(text, "undocked_limit_enabled") &&
         !json_bool_value(text, "undocked_limit_enabled", &rules->dock_policy.undocked_limit_enabled)) ||
        (find_key(text, "undocked_daily_minutes") &&
         (!json_u16(text, "undocked_daily_minutes", &rules->dock_policy.undocked_daily_minutes) ||
          rules->dock_policy.undocked_daily_minutes > 1440u))) return false;
    (void)json_bool_value(text, "holiday_enabled", &rules->holiday_enabled);
    if (json_string(text, "holiday_mode", mode, sizeof(mode))) {
        (void)parse_rule_mode(mode, &rules->holiday_rule.mode);
    }
    (void)json_u16(text, "holiday_minutes", &rules->holiday_rule.minutes);
    if (json_string(text, "makeup_workday_mode", mode, sizeof(mode))) {
        (void)parse_rule_mode(mode, &rules->makeup_workday_rule.mode);
    }
    (void)json_u16(text, "makeup_workday_minutes", &rules->makeup_workday_rule.minutes);
    if (version >= 2 && find_key(text, "bedtime_enabled")) {
        char bedtime_mode[24];
        if (!json_bool_value(text, "bedtime_enabled", &rules->bedtime.enabled) ||
            !parse_bedtime_array(text, rules->bedtime.week) ||
            !json_bool_value(text, "bedtime_calendar_enabled", &rules->bedtime.calendar_enabled) ||
            !json_string(text, "bedtime_holiday_mode", bedtime_mode, sizeof(bedtime_mode)) ||
            !parse_bedtime_mode(bedtime_mode, &rules->bedtime.holiday_rule.mode) ||
            !json_string(text, "bedtime_makeup_mode", bedtime_mode, sizeof(bedtime_mode)) ||
            !parse_bedtime_mode(bedtime_mode, &rules->bedtime.makeup_workday_rule.mode) ||
            !json_bool_value(text, "bedtime_scheduled_present", &rules->bedtime.scheduled_override.present)) return false;
        (void)json_bool_value(text, "bedtime_holiday_enabled", &rules->bedtime.holiday_rule.window.enabled);
        (void)json_u16(text, "bedtime_holiday_start_minute", &rules->bedtime.holiday_rule.window.start_minute);
        (void)json_u16(text, "bedtime_holiday_end_minute", &rules->bedtime.holiday_rule.window.end_minute);
        (void)json_bool_value(text, "bedtime_makeup_enabled", &rules->bedtime.makeup_workday_rule.window.enabled);
        (void)json_u16(text, "bedtime_makeup_start_minute", &rules->bedtime.makeup_workday_rule.window.start_minute);
        (void)json_u16(text, "bedtime_makeup_end_minute", &rules->bedtime.makeup_workday_rule.window.end_minute);
        (void)json_u16(text, "bedtime_scheduled_start_day_index", &rules->bedtime.scheduled_override.start_day_index);
        (void)json_u16(text, "bedtime_scheduled_end_day_index", &rules->bedtime.scheduled_override.end_day_index);
        if (json_string(text, "bedtime_scheduled_mode", bedtime_mode, sizeof(bedtime_mode)))
            (void)parse_bedtime_mode(bedtime_mode, &rules->bedtime.scheduled_override.rule.mode);
        (void)json_bool_value(text, "bedtime_scheduled_enabled", &rules->bedtime.scheduled_override.rule.window.enabled);
        (void)json_u16(text, "bedtime_scheduled_start_minute", &rules->bedtime.scheduled_override.rule.window.start_minute);
        (void)json_u16(text, "bedtime_scheduled_end_minute", &rules->bedtime.scheduled_override.rule.window.end_minute);
        (void)json_u16(text, "bedtime_confirmation_version", &rules->bedtime.confirmation_version);
        (void)json_i64(text, "bedtime_official_setting_confirmed_at", &rules->bedtime.official_setting_confirmed_at);
        (void)json_string(text, "bedtime_confirmed_environment", rules->bedtime.confirmed_environment,
            sizeof(rules->bedtime.confirmed_environment));
        (void)json_bool_value(text, "bedtime_overlay_risk_accepted", &rules->bedtime.unverified_overlay_risk_accepted);
        if (!ptc_bedtime_policy_is_valid(&rules->bedtime)) return false;
    }
    if (find_key(text, "school")) {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        bool ok = json && ptc_config_json_valid(json, 0) &&
            ptc_school_policy_decode(cJSON_GetObjectItemCaseSensitive(json, "school"), &rules->school);
        cJSON_Delete(json);
        if (!ok) return false;
    }
    return true;
}

bool load_rules(PtcSysmodule *sysmodule, PtcRules *rules)
{
    PtcClockSnapshot now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    return load_rules_for_day(sysmodule, now.day_index, rules);
}

bool load_rules_for_day(PtcSysmodule *sysmodule, uint16_t day_index, PtcRules *rules)
{
    char text[6144];
    bool hit;
    ptc_rules_default(rules);
    if (!ptc_calendar_runtime_refresh(sysmodule->storage, sysmodule->app_root,
            day_index, &sysmodule->calendar_runtime, &sysmodule->calendar_validation)) return false;
    rules->calendar = &sysmodule->calendar_runtime.set;
    if (!read_parsed_source(sysmodule, "rules.json", &sysmodule->rules_meta,
            &sysmodule->rules_cache_valid, text, sizeof(text), &hit)) return false;
    if (!hit) {
        if (sysmodule->rules_meta.type == PTC_STORAGE_ENTRY_MISSING)
            ptc_rules_default(&sysmodule->rules_cache);
        else if (!parse_rules_text(text, &sysmodule->rules_cache)) return false;
        sysmodule->rules_cache.calendar = NULL;
        sysmodule->rules_cache_valid = true;
    }
    *rules = sysmodule->rules_cache;
    /* The runtime contains self-referencing year pointers. Never cache a copy
       of it or reuse a calendar from a previous date/load. */
    rules->calendar = &sysmodule->calendar_runtime.set;
    return true;
}

PtcErrorCode check_expected_rules_sha256(PtcSysmodule *sysmodule, const PtcRequest *request)
{
    char path[320], text[RULES_TEXT_SIZE + 1u];
    uint8_t expected[PTC_SHA256_DIGEST_SIZE], digest[PTC_SHA256_DIGEST_SIZE];
    PtcSha256Ctx hash;
    size_t length;
    volatile uint8_t diff = 0;

    if (!request || !request->expected_rules_sha256[0]) return PTC_ERR_OK;
    if (!hex_bytes(request->expected_rules_sha256, expected, sizeof(expected))) return PTC_ERR_BAD_REQUEST;
    PtcStorage *storage = sysmodule->storage;
    join_path(path, sizeof(path), sysmodule->app_root, "rules.json");
    /* Hash the on-disk version directly. An extra byte detects truncation. */
    if (storage->vtable->read_range) {
        if (!storage->vtable->read_range(storage, path, 0, text, sizeof(text), &length) ||
            length > RULES_TEXT_SIZE) return PTC_ERR_STORAGE_READ_FAILED;
    } else {
        if (!storage->vtable->read_text(storage, path, text, sizeof(text))) return PTC_ERR_STORAGE_READ_FAILED;
        length = strlen(text);
    }
    ptc_sha256_init(&hash);
    ptc_sha256_update(&hash, (const uint8_t *)text, length);
    ptc_sha256_final(&hash, digest);
    for (size_t i = 0; i < sizeof(digest); ++i) diff |= digest[i] ^ expected[i];
    if (diff != 0) return PTC_ERR_REMOTE_RULES_CONFLICT;
    /* A same-second external replacement can share the cached file's mtime.
       A successful CAS must load the current rules before applying the edit. */
    sysmodule->rules_cache_valid = false;
    return PTC_ERR_OK;
}

bool save_rules(PtcSysmodule *sysmodule, const PtcRules *rules)
{
    char path[320];
    char text[RULES_TEXT_SIZE];
    size_t used;
    unsigned int i;
    snprintf(path, sizeof(path), "%s/rules.json", sysmodule->app_root);
    snprintf(text, sizeof(text), "{\"version\":2,\"week\":[");
    for (i = 0; i < 7; ++i) {
        used = strlen(text);
        snprintf(
            text + used,
            sizeof(text) - used,
            "%s{\"mode\":\"%s\",\"minutes\":%u}",
            i == 0 ? "" : ",",
            rule_mode_name(rules->week[i].mode),
            rules->week[i].minutes);
    }
    used = strlen(text);
    snprintf(
        text + used,
        sizeof(text) - used,
        "],\"today_override_present\":%s,\"today_override_day_index\":%u,"
        "\"today_override_mode\":\"%s\",\"today_override_minutes\":%u,"
        "\"scheduled_override_enabled\":%s,\"scheduled_override_start_day_index\":%u,"
        "\"scheduled_override_end_day_index\":%u,\"scheduled_override_mode\":\"%s\","
        "\"scheduled_override_minutes\":%u,\"daily_buffer_minutes\":%u,"
        "\"eye_care_enabled\":%s,\"eye_care_play_minutes\":%u,\"eye_care_rest_minutes\":%u,"
        "\"holiday_enabled\":%s,\"holiday_mode\":\"%s\",\"holiday_minutes\":%u,"
        "\"makeup_workday_mode\":\"%s\",\"makeup_workday_minutes\":%u,"
        "\"force_docked\":%s,\"undocked_limit_enabled\":%s,\"undocked_daily_minutes\":%u,"
        "\"bedtime_enabled\":%s,\"bedtime_week\":[",
        rules->today_override.present ? "true" : "false",
        rules->today_override.day_index,
        rule_mode_name(rules->today_override.rule.mode),
        rules->today_override.rule.minutes,
        rules->scheduled_override.enabled ? "true" : "false",
        rules->scheduled_override.start_day_index,
        rules->scheduled_override.end_day_index,
        rule_mode_name(rules->scheduled_override.rule.mode),
        rules->scheduled_override.rule.minutes,
        rules->autonomy_policy.daily_buffer_minutes,
        rules->eye_care.enabled ? "true" : "false",
        rules->eye_care.play_minutes,
        rules->eye_care.rest_minutes,
        rules->holiday_enabled ? "true" : "false",
        rule_mode_name(rules->holiday_rule.mode),
        rules->holiday_rule.minutes,
        rule_mode_name(rules->makeup_workday_rule.mode),
        rules->makeup_workday_rule.minutes,
        rules->dock_policy.force_docked ? "true" : "false",
        rules->dock_policy.undocked_limit_enabled ? "true" : "false",
        rules->dock_policy.undocked_daily_minutes,
        rules->bedtime.enabled ? "true" : "false");
    for (i = 0; i < 7; ++i) {
        used = strlen(text);
        snprintf(text + used, sizeof(text) - used,
            "%s{\"enabled\":%s,\"start_minute\":%u,\"end_minute\":%u}",
            i ? "," : "", rules->bedtime.week[i].enabled ? "true" : "false",
            rules->bedtime.week[i].start_minute, rules->bedtime.week[i].end_minute);
    }
    used = strlen(text);
    int written = snprintf(text + used, sizeof(text) - used,
        "],\"bedtime_calendar_enabled\":%s,"
        "\"bedtime_holiday_mode\":\"%s\",\"bedtime_holiday_enabled\":%s,"
        "\"bedtime_holiday_start_minute\":%u,\"bedtime_holiday_end_minute\":%u,"
        "\"bedtime_makeup_mode\":\"%s\",\"bedtime_makeup_enabled\":%s,"
        "\"bedtime_makeup_start_minute\":%u,\"bedtime_makeup_end_minute\":%u,"
        "\"bedtime_scheduled_present\":%s,\"bedtime_scheduled_start_day_index\":%u,"
        "\"bedtime_scheduled_end_day_index\":%u,\"bedtime_scheduled_mode\":\"%s\","
        "\"bedtime_scheduled_enabled\":%s,\"bedtime_scheduled_start_minute\":%u,"
        "\"bedtime_scheduled_end_minute\":%u,\"bedtime_confirmation_version\":%u,"
        "\"bedtime_official_setting_confirmed_at\":%lld,\"bedtime_confirmed_environment\":\"%s\","
        "\"bedtime_overlay_risk_accepted\":%s",
        rules->bedtime.calendar_enabled ? "true" : "false",
        bedtime_mode_name(rules->bedtime.holiday_rule.mode),
        rules->bedtime.holiday_rule.window.enabled ? "true" : "false",
        rules->bedtime.holiday_rule.window.start_minute, rules->bedtime.holiday_rule.window.end_minute,
        bedtime_mode_name(rules->bedtime.makeup_workday_rule.mode),
        rules->bedtime.makeup_workday_rule.window.enabled ? "true" : "false",
        rules->bedtime.makeup_workday_rule.window.start_minute, rules->bedtime.makeup_workday_rule.window.end_minute,
        rules->bedtime.scheduled_override.present ? "true" : "false",
        rules->bedtime.scheduled_override.start_day_index, rules->bedtime.scheduled_override.end_day_index,
        bedtime_mode_name(rules->bedtime.scheduled_override.rule.mode),
        rules->bedtime.scheduled_override.rule.window.enabled ? "true" : "false",
        rules->bedtime.scheduled_override.rule.window.start_minute,
        rules->bedtime.scheduled_override.rule.window.end_minute,
        rules->bedtime.confirmation_version, (long long)rules->bedtime.official_setting_confirmed_at,
        rules->bedtime.confirmed_environment,
        rules->bedtime.unverified_overlay_risk_accepted ? "true" : "false");
    if (written < 0 || (size_t)written >= sizeof(text) - used) return false;
    used += (size_t)written;
    cJSON *school = ptc_school_policy_encode(&rules->school);
    char *school_text = school ? cJSON_PrintUnformatted(school) : NULL;
    cJSON_Delete(school);
    if (!school_text) return false;
    written = snprintf(text + used, sizeof(text) - used, ",\"school\":%s}\n", school_text);
    cJSON_free(school_text);
    if (written < 0 || (size_t)written >= sizeof(text) - used) return false;
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text)) return false;
    sysmodule->rules_cache_valid = parse_rules_text(text, &sysmodule->rules_cache) &&
        sysmodule->storage->vtable->metadata &&
        sysmodule->storage->vtable->metadata(sysmodule->storage, path, &sysmodule->rules_meta);
    return true;
}

bool restore_rules(PtcSysmodule *sysmodule, const PtcRules *rules, bool existed)
{
    char path[320];
    if (existed) {
        return save_rules(sysmodule, rules);
    }
    join_path(path, sizeof(path), sysmodule->app_root, "rules.json");
    return !sysmodule->storage->vtable->exists(sysmodule->storage, path) ||
        sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
}

static bool usage_u64(const char *text, const char *key, uint64_t limit, uint64_t *out)
{
    const char *pos = find_key(text, key);
    char *end;
    if (!pos || !(pos = strchr(pos, ':'))) return false;
    pos = skip_ws(pos + 1);
    if (*pos < '0' || *pos > '9' || (*pos == '0' && pos[1] >= '0' && pos[1] <= '9')) return false;
    errno = 0;
    unsigned long long value = strtoull(pos, &end, 10);
    if (errno == ERANGE || value > limit || (*skip_ws(end) != ',' && *skip_ws(end) != '}')) return false;
    *out = (uint64_t)value;
    return true;
}

static bool usage_bool(const char *text, const char *key, bool *out)
{
    const char *pos = find_key(text, key);
    if (!pos || !(pos = strchr(pos, ':'))) return false;
    pos = skip_ws(pos + 1);
    unsigned length = strncmp(pos, "true", 4) == 0 ? 4 : strncmp(pos, "false", 5) == 0 ? 5 : 0;
    if (!length || (*skip_ws(pos + length) != ',' && *skip_ws(pos + length) != '}')) return false;
    *out = length == 4;
    return true;
}

static bool load_usage_counter(const char *text, const char *prefix, PtcUsageCounter *counter)
{
    char key[40];
    uint64_t value;
    snprintf(key, sizeof(key), "%s_source", prefix);
    if (!find_key(text, key)) {
        const char *suffixes[] = {"known", "day_index", "total_ns", "captured_at"};
        for (unsigned i = 0; i < 4; ++i) {
            snprintf(key, sizeof(key), "%s_%s", prefix, suffixes[i]);
            if (find_key(text, key)) return false;
        }
        return true;
    }
    snprintf(key, sizeof(key), "%s_source", prefix);
    if (!usage_u64(text, key, UINT16_MAX, &value) ||
        (value != 0 && value != PTC_USAGE_SOURCE_PCTL_1952)) return false;
    counter->source = (uint16_t)value;
    snprintf(key, sizeof(key), "%s_known", prefix);
    if (!usage_bool(text, key, &counter->known)) return false;
    snprintf(key, sizeof(key), "%s_day_index", prefix);
    if (!usage_u64(text, key, UINT16_MAX, &value)) return false;
    counter->day_index = (uint16_t)value;
    snprintf(key, sizeof(key), "%s_total_ns", prefix);
    if (!usage_u64(text, key, INT64_MAX, &counter->total_ns)) return false;
    snprintf(key, sizeof(key), "%s_captured_at", prefix);
    if (!usage_u64(text, key, INT64_MAX, &value)) return false;
    counter->captured_at = (int64_t)value;
    return !counter->known || (counter->source == PTC_USAGE_SOURCE_PCTL_1952 && counter->captured_at > 0);
}

static bool parse_state_text(const char *text, PtcRuntimeState *state)
{
#ifdef PTC_RESOURCE_TEST
    ++ptc_resource_state_parses;
#endif
    int64_t version;
    memset(state, 0, sizeof(*state));
    if (!json_i64(text, "version", &version) || version != 1) {
        return false;
    }
    (void)json_u16(text, "last_enforced_day_index", &state->last_enforced_day_index);
    (void)json_u16(text, "last_enforced_minutes", &state->last_enforced_minutes);
    (void)json_bool_value(text, "apply_pending_confirmation", &state->apply_pending_confirmation);
    (void)json_i64(text, "apply_confirmation_deadline", &state->apply_confirmation_deadline);
    (void)json_u16(text, "pending_minutes", &state->pending_minutes);
    {
        uint16_t pending_mode = 0;
        if (json_u16(text, "pending_mode", &pending_mode)) state->pending_mode = (PtcPctlTargetMode)pending_mode;
    }
    (void)json_u16(text, "v2_failed_attempts", &state->v2_failed_attempts);
    (void)json_i64(text, "v2_cooldown_until", &state->v2_cooldown_until);
    (void)json_bool_value(text, "buffer_claimed", &state->buffer_claimed);
    (void)json_u16(text, "buffer_claim_day_index", &state->buffer_claim_day_index);
    (void)json_u16(text, "buffer_claimed_minutes", &state->buffer_claimed_minutes);
    (void)json_u16(text, "summary_day_index", &state->summary_day_index);
    (void)json_u16(text, "summary_grant_minutes", &state->summary_grant_minutes);
    (void)json_bool_value(text, "bedtime_enforced", &state->bedtime_enforced);
    (void)json_u64(text, "bedtime_window_instance_id", &state->bedtime_window_instance_id);
    (void)json_u16(text, "bedtime_start_day_index", &state->bedtime_start_day_index);
    (void)json_u64(text, "bedtime_skipped_instance_id", &state->bedtime_skipped_instance_id);
    if (find_key(text, "schedule_recompose") &&
        !usage_bool(text, "schedule_recompose", &state->schedule_recompose)) return false;
    for (unsigned i = 0; i < PTC_SCHOOL_SKIP_CAPACITY; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "school_skip_%u", i);
        if (find_key(text, key) && (!usage_u64(text, key, (UINT64_C(1) << 39) - 1u,
                &state->school_skips.ids[i]) || !ptc_schedule_id_is_school(state->school_skips.ids[i]))) return false;
    }
    (void)json_u16(text, "eye_care_day_index", &state->eye_care_day_index);
    (void)json_u16(text, "eye_care_accumulated_minutes", &state->eye_care_accumulated_minutes);
    (void)json_u16(text, "eye_care_last_used_minutes", &state->eye_care_last_used_minutes);
    (void)json_bool_value(text, "eye_care_usage_known", &state->eye_care_usage_known);
    (void)json_bool_value(text, "eye_care_resting", &state->eye_care_resting);
    (void)json_i64(text, "eye_care_rest_deadline", &state->eye_care_rest_deadline);
    (void)json_u64(text, "eye_care_break_id", &state->eye_care_break_id);
    (void)json_i64(text, "eye_care_idle_since", &state->eye_care_idle_since);
    if (!load_usage_counter(text, "eye_usage", &state->eye_usage_counter) ||
        !load_usage_counter(text, "dock_counter", &state->dock_usage_counter)) return false;
    if (find_key(text, "eye_cycle_used_ns") &&
        !usage_u64(text, "eye_cycle_used_ns", UINT64_C(240) * PTC_USAGE_MINUTE_NS, &state->eye_cycle_used_ns)) return false;
    if (find_key(text, "eye_usage_migrated") &&
        !usage_bool(text, "eye_usage_migrated", &state->eye_usage_migrated)) return false;
    if (find_key(text, "eye_usage_boundary_gap") &&
        !usage_bool(text, "eye_usage_boundary_gap", &state->eye_usage_boundary_gap)) return false;
    if (find_key(text, "dock_usage_incomplete") &&
        !usage_bool(text, "dock_usage_incomplete", &state->dock_usage_incomplete)) return false;
    if (state->eye_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952 &&
        (!find_key(text, "eye_cycle_used_ns") || !find_key(text, "eye_usage_migrated") ||
         !find_key(text, "eye_usage_boundary_gap") ||
         state->eye_care_accumulated_minutes != state->eye_cycle_used_ns / PTC_USAGE_MINUTE_NS)) return false;
    if (state->dock_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952 &&
        !find_key(text, "dock_usage_incomplete")) return false;
    {
        uint16_t mode = 0;
        bool complete = true;
        if (find_key(text, "dock_day_index")) {
            if (!json_u16(text, "dock_day_index", &state->dock_day_index)) return false;
        } else complete = false;
        if (find_key(text, "undocked_used_ns")) {
            if (!json_u64(text, "undocked_used_ns", &state->undocked_used_ns)) return false;
        } else complete = false;
        if (find_key(text, "dock_last_used_ns")) {
            if (!json_u64(text, "dock_last_used_ns", &state->dock_last_used_ns)) return false;
        } else complete = false;
        if (find_key(text, "dock_baseline_known")) {
            if (!json_bool_value(text, "dock_baseline_known", &state->dock_baseline_known)) return false;
        } else complete = false;
        if (find_key(text, "dock_usage_known")) {
            if (!json_bool_value(text, "dock_usage_known", &state->dock_usage_known)) return false;
        } else complete = false;
        if (find_key(text, "dock_tracking_started")) {
            if (!json_bool_value(text, "dock_tracking_started", &state->dock_tracking_started)) return false;
        } else complete = false;
        if (find_key(text, "dock_interval_unknown")) {
            if (!json_bool_value(text, "dock_interval_unknown", &state->dock_interval_unknown)) return false;
        } else complete = false;
        if (find_key(text, "dock_waived_day_index")) {
            if (!json_u16(text, "dock_waived_day_index", &state->dock_waived_day_index)) return false;
        } else complete = false;
        if (find_key(text, "dock_waived")) {
            if (!json_bool_value(text, "dock_waived", &state->dock_waived)) return false;
        } else complete = false;
        if (find_key(text, "dock_enforced")) {
            if (!json_bool_value(text, "dock_enforced", &state->dock_enforced)) return false;
        } else complete = false;
        if (find_key(text, "dock_last_mode")) {
            if (!json_u16(text, "dock_last_mode", &mode) || mode > PTC_OPERATION_MODE_DOCKED) return false;
        } else complete = false;
        state->dock_last_mode = (PtcOperationMode)mode;
        if (state->undocked_used_ns > 86400000000000ULL ||
            state->dock_last_used_ns > 86400000000000ULL) return false;
        if (!complete) {
            state->dock_usage_known = false;
            state->dock_baseline_known = false;
        }
    }
    {
        uint16_t mode = 0;
        if (json_u16(text, "last_enforced_mode", &mode)) {
            state->last_enforced_mode = (PtcPctlTargetMode)mode;
        }
    }
    if (find_key(text, "daily_limit_enforced")) {
        (void)json_bool_value(text, "daily_limit_enforced", &state->daily_limit_enforced);
    }
    if (find_key(text, "daily_limit_day_index")) {
        (void)json_u16(text, "daily_limit_day_index", &state->daily_limit_day_index);
    }
    return true;
}

bool load_state(PtcSysmodule *sysmodule, PtcRuntimeState *state)
{
    char text[4096];
    bool hit;
    memset(state, 0, sizeof(*state));
    if (!read_parsed_source(sysmodule, "state.json", &sysmodule->state_meta,
            &sysmodule->state_cache_valid, text, sizeof(text), &hit)) return false;
    if (!hit) {
        if (sysmodule->state_meta.type == PTC_STORAGE_ENTRY_MISSING)
            memset(&sysmodule->state_cache, 0, sizeof(sysmodule->state_cache));
        else if (!parse_state_text(text, &sysmodule->state_cache)) return false;
        sysmodule->state_cache_valid = true;
        /* 刚读回的磁盘内容与内存一致：合并间隔从此刻起算，未落盘的采样仍不会
           超过一个间隔。 */
        sysmodule->state_persisted = sysmodule->state_cache;
        sysmodule->state_persisted_valid = true;
        sysmodule->state_persisted_at = sysmodule->time_provider
            ? sysmodule->time_provider->vtable->now(sysmodule->time_provider).unix_seconds : 0;
        sysmodule->state_dirty = false;
    }
    *state = sysmodule->state_cache;
    return true;
}

bool save_state(PtcSysmodule *sysmodule, const PtcRuntimeState *state, int64_t updated_at)
{
    char path[320];
    char text[4096];
    snprintf(path, sizeof(path), "%s/state.json", sysmodule->app_root);
    int written = snprintf(
        text,
        sizeof(text),
        "{\"version\":1,\"last_enforced_day_index\":%u,"
        "\"last_enforced_mode\":%u,\"last_enforced_minutes\":%u,"
        "\"apply_status\":\"%s\",\"apply_pending_confirmation\":%s,"
        "\"apply_confirmation_deadline\":%lld,\"pending_mode\":%u,\"pending_minutes\":%u,"
        "\"v2_failed_attempts\":%u,\"v2_cooldown_until\":%lld,"
        "\"buffer_claimed\":%s,\"buffer_claim_day_index\":%u,\"buffer_claimed_minutes\":%u,"
        "\"summary_day_index\":%u,\"summary_grant_minutes\":%u,"
        "\"bedtime_enforced\":%s,\"bedtime_window_instance_id\":%llu,"
        "\"bedtime_start_day_index\":%u,\"bedtime_skipped_instance_id\":%llu,"
        "\"eye_care_day_index\":%u,\"eye_care_accumulated_minutes\":%u,"
        "\"eye_care_last_used_minutes\":%u,\"eye_care_usage_known\":%s,"
        "\"eye_care_resting\":%s,\"eye_care_rest_deadline\":%lld,\"eye_care_break_id\":%llu,"
        "\"eye_care_idle_since\":%lld,"
        "\"eye_usage_source\":%u,\"eye_usage_known\":%s,\"eye_usage_day_index\":%u,"
        "\"eye_usage_total_ns\":%llu,\"eye_usage_captured_at\":%lld,"
        "\"eye_cycle_used_ns\":%llu,\"eye_usage_migrated\":%s,\"eye_usage_boundary_gap\":%s,"
        "\"dock_day_index\":%u,\"undocked_used_ns\":%llu,\"dock_last_used_ns\":%llu,"
        "\"dock_baseline_known\":%s,\"dock_usage_known\":%s,\"dock_tracking_started\":%s,"
        "\"dock_interval_unknown\":%s,\"dock_last_mode\":%u,\"dock_waived_day_index\":%u,"
        "\"dock_waived\":%s,\"dock_enforced\":%s,"
        "\"dock_counter_source\":%u,\"dock_counter_known\":%s,\"dock_counter_day_index\":%u,"
        "\"dock_counter_total_ns\":%llu,\"dock_counter_captured_at\":%lld,"
        "\"dock_usage_incomplete\":%s,\"daily_limit_enforced\":%s,\"daily_limit_day_index\":%u,"
        "\"updated_at\":%lld,\"schedule_recompose\":%s",
        state->last_enforced_day_index,
        (unsigned int)state->last_enforced_mode,
        state->last_enforced_minutes,
        state->apply_pending_confirmation ? "applied_pending_confirmation" : "idle",
        state->apply_pending_confirmation ? "true" : "false",
        (long long)state->apply_confirmation_deadline,
        (unsigned int)state->pending_mode,
        state->pending_minutes,
        state->v2_failed_attempts,
        (long long)state->v2_cooldown_until,
        state->buffer_claimed ? "true" : "false",
        state->buffer_claim_day_index,
        state->buffer_claimed_minutes,
        state->summary_day_index,
        state->summary_grant_minutes,
        state->bedtime_enforced ? "true" : "false",
        (unsigned long long)state->bedtime_window_instance_id,
        state->bedtime_start_day_index,
        (unsigned long long)state->bedtime_skipped_instance_id,
        state->eye_care_day_index,
        state->eye_care_accumulated_minutes,
        state->eye_care_last_used_minutes,
        state->eye_care_usage_known ? "true" : "false",
        state->eye_care_resting ? "true" : "false",
        (long long)state->eye_care_rest_deadline,
        (unsigned long long)state->eye_care_break_id,
        (long long)state->eye_care_idle_since,
        state->eye_usage_counter.source, state->eye_usage_counter.known ? "true" : "false",
        state->eye_usage_counter.day_index, (unsigned long long)state->eye_usage_counter.total_ns,
        (long long)state->eye_usage_counter.captured_at, (unsigned long long)state->eye_cycle_used_ns,
        state->eye_usage_migrated ? "true" : "false", state->eye_usage_boundary_gap ? "true" : "false",
        state->dock_day_index, (unsigned long long)state->undocked_used_ns,
        (unsigned long long)state->dock_last_used_ns,
        state->dock_baseline_known ? "true" : "false",
        state->dock_usage_known ? "true" : "false",
        state->dock_tracking_started ? "true" : "false",
        state->dock_interval_unknown ? "true" : "false",
        (unsigned int)state->dock_last_mode, state->dock_waived_day_index,
        state->dock_waived ? "true" : "false", state->dock_enforced ? "true" : "false",
        state->dock_usage_counter.source, state->dock_usage_counter.known ? "true" : "false",
        state->dock_usage_counter.day_index, (unsigned long long)state->dock_usage_counter.total_ns,
        (long long)state->dock_usage_counter.captured_at, state->dock_usage_incomplete ? "true" : "false",
        state->daily_limit_enforced ? "true" : "false",
        (unsigned int)state->daily_limit_day_index,
        (long long)updated_at, state->schedule_recompose ? "true" : "false");
    if (written < 0 || (size_t)written >= sizeof(text)) return false;
    size_t used = (size_t)written;
    for (unsigned i = 0; i < PTC_SCHOOL_SKIP_CAPACITY; ++i) {
        if (!state->school_skips.ids[i]) continue;
        written = snprintf(text + used, sizeof(text) - used, ",\"school_skip_%u\":%llu", i,
            (unsigned long long)state->school_skips.ids[i]);
        if (written < 0 || (size_t)written >= sizeof(text) - used) return false;
        used += (size_t)written;
    }
    if (sizeof(text) - used < 3u) return false;
    memcpy(text + used, "}\n", 3);
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text)) return false;
    sysmodule->state_cache_valid = parse_state_text(text, &sysmodule->state_cache) &&
        sysmodule->storage->vtable->metadata &&
        sysmodule->storage->vtable->metadata(sysmodule->storage, path, &sysmodule->state_meta);
    /* 写入成功即不再有待写内容；缓存无法确认时停用合并，直到下一次读回。 */
    sysmodule->state_dirty = false;
    sysmodule->state_persisted_valid = sysmodule->state_cache_valid;
    if (sysmodule->state_persisted_valid) {
        sysmodule->state_persisted = sysmodule->state_cache;
        sysmodule->state_persisted_at = updated_at;
    }
    return true;
}

/* 采样字段：每次用量读数都会前进，但本身不改变任何控制决策。跨过额度或周期的
   那一次读数会同时改变限制状态，由下面的逐字段比较归为立即落盘。 */
static void state_copy_sampling(PtcRuntimeState *state, const PtcRuntimeState *from)
{
    state->eye_usage_counter.total_ns = from->eye_usage_counter.total_ns;
    state->eye_usage_counter.captured_at = from->eye_usage_counter.captured_at;
    state->eye_cycle_used_ns = from->eye_cycle_used_ns;
    state->eye_care_accumulated_minutes = from->eye_care_accumulated_minutes;
    state->eye_care_last_used_minutes = from->eye_care_last_used_minutes;
    state->eye_care_idle_since = from->eye_care_idle_since;
    state->dock_usage_counter.total_ns = from->dock_usage_counter.total_ns;
    state->dock_usage_counter.captured_at = from->dock_usage_counter.captured_at;
    state->undocked_used_ns = from->undocked_used_ns;
    state->dock_last_used_ns = from->dock_last_used_ns;
}

/* 任何采样字段回退（周期清零、基线重建、时钟回拨）都不是普通采样，立即落盘。 */
static bool state_sampling_advanced(const PtcRuntimeState *state, const PtcRuntimeState *persisted)
{
    return state->eye_usage_counter.total_ns >= persisted->eye_usage_counter.total_ns &&
        state->eye_usage_counter.captured_at >= persisted->eye_usage_counter.captured_at &&
        state->eye_cycle_used_ns >= persisted->eye_cycle_used_ns &&
        state->eye_care_accumulated_minutes >= persisted->eye_care_accumulated_minutes &&
        state->eye_care_last_used_minutes >= persisted->eye_care_last_used_minutes &&
        state->eye_care_idle_since >= persisted->eye_care_idle_since &&
        state->dock_usage_counter.total_ns >= persisted->dock_usage_counter.total_ns &&
        state->dock_usage_counter.captured_at >= persisted->dock_usage_counter.captured_at &&
        state->undocked_used_ns >= persisted->undocked_used_ns &&
        state->dock_last_used_ns >= persisted->dock_last_used_ns;
}

uint32_t sampled_state_interval(const PtcSysmodule *sysmodule, const PtcRuntimeState *state)
{
    if (sysmodule->timestamp_persist_interval_s > sysmodule->state_persist_interval_s) {
        PtcRuntimeState probe = *state;
        probe.eye_usage_counter.captured_at = sysmodule->state_persisted.eye_usage_counter.captured_at;
        probe.dock_usage_counter.captured_at = sysmodule->state_persisted.dock_usage_counter.captured_at;
        if (!memcmp(&probe, &sysmodule->state_persisted, sizeof(probe))) return sysmodule->timestamp_persist_interval_s;
    }
    return sysmodule->state_persist_interval_s;
}

bool save_state_sampled(PtcSysmodule *sysmodule, const PtcRuntimeState *state, int64_t updated_at)
{
    PtcRuntimeState probe;
    if (!sysmodule->state_persist_interval_s || !sysmodule->state_cache_valid ||
        !sysmodule->state_persisted_valid) return save_state(sysmodule, state, updated_at);
    /* 与内存中的最新状态完全相同：没有新的内容需要提交。 */
    if (memcmp(state, &sysmodule->state_cache, sizeof(*state)) == 0) return true;
    probe = *state;
    state_copy_sampling(&probe, &sysmodule->state_persisted);
    if (memcmp(&probe, &sysmodule->state_persisted, sizeof(probe)) != 0 ||
        !state_sampling_advanced(state, &sysmodule->state_persisted) ||
        updated_at < sysmodule->state_persisted_at ||
        (uint64_t)(updated_at - sysmodule->state_persisted_at) >= sampled_state_interval(sysmodule, state))
        return save_state(sysmodule, state, updated_at);
    /* 只留在缓存：load_state 的元数据校验仍然命中，后续读取看到的是最新采样。
       掉电只丢失不超过一个间隔的采样，计数器与累计值来自同一时刻，重启后的
       差值按既有保守规则重新计入。 */
    sysmodule->state_cache = *state;
    sysmodule->state_dirty = true;
    sysmodule->state_dirty_at = updated_at;
    return true;
}

bool ptc_sysmodule_flush_state(PtcSysmodule *sysmodule)
{
    PtcRuntimeState pending;
    int64_t now;
    if (!sysmodule || !sysmodule->state_dirty) return true;
    pending = sysmodule->state_cache;
    if (!save_state(sysmodule, &pending, sysmodule->state_dirty_at)) return false;
    /* updated_at 记录的是这份采样的时刻；合并间隔按实际写入时刻起算。 */
    now = sysmodule->time_provider
        ? sysmodule->time_provider->vtable->now(sysmodule->time_provider).unix_seconds : 0;
    if (now > sysmodule->state_persisted_at) sysmodule->state_persisted_at = now;
    return true;
}

bool ptc_sysmodule_refresh_caches(PtcSysmodule *sysmodule)
{
    PtcRuntimeConfig config;
    PtcRules rules;
    PtcRuntimeState state;
    bool config_ok;
    bool rules_ok;
    bool state_ok;
    if (!sysmodule) return false;
    config_ok = load_config(sysmodule, &config);
    rules_ok = load_rules(sysmodule, &rules);
    state_ok = load_state(sysmodule, &state);
    return config_ok && rules_ok && state_ok;
}
