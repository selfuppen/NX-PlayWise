#include "sysmodule_internal.h"

#include "../common/protocol/remote_auth.h"
#include "../common/token/passcode.h"
#include "../third_party/cjson/cJSON.h"

static bool decode_hex_bytes(const char *hex, uint8_t *out, size_t byte_len)
{
    size_t i;
    if (!hex || !out || strlen(hex) != byte_len * 2u) return false;
    for (i = 0; i < byte_len; ++i) {
        int hi = -1;
        int lo = -1;
        unsigned char c1 = (unsigned char)hex[i * 2u];
        unsigned char c2 = (unsigned char)hex[i * 2u + 1u];
        if (c1 >= '0' && c1 <= '9') hi = c1 - '0';
        else if (c1 >= 'a' && c1 <= 'f') hi = c1 - 'a' + 10;
        else if (c1 >= 'A' && c1 <= 'F') hi = c1 - 'A' + 10;
        if (c2 >= '0' && c2 <= '9') lo = c2 - '0';
        else if (c2 >= 'a' && c2 <= 'f') lo = c2 - 'a' + 10;
        else if (c2 >= 'A' && c2 <= 'F') lo = c2 - 'A' + 10;
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

PtcErrorCode load_passcode_store(PtcSysmodule *sysmodule, PtcDailyPasscodeStore *out)
{
    char path[320];
    char *text;
    const PtcStorageVTable *io;
    if (!sysmodule || !out) return PTC_ERR_BAD_REQUEST;
    ptc_passcode_store_init(out);
    io = sysmodule->storage->vtable;
    join_path(path, sizeof(path), sysmodule->app_root, "passcodes.json");
    text = (char *)calloc(PTC_PASSCODE_STORE_FILE_SIZE, 1);
    if (!text) return PTC_ERR_STORAGE_READ_FAILED;
    if (io->read_text_status) {
        PtcStorageReadResult status = io->read_text_status(
            sysmodule->storage, path, text, PTC_PASSCODE_STORE_FILE_SIZE);
        if (status == PTC_STORAGE_READ_MISSING) {
            free(text);
            return PTC_ERR_OK;
        }
        if (status != PTC_STORAGE_READ_OK) {
            free(text);
            return PTC_ERR_STORAGE_READ_FAILED;
        }
    } else {
        if (!io->exists(sysmodule->storage, path)) {
            free(text);
            return PTC_ERR_OK;
        }
        if (!io->read_text(sysmodule->storage, path, text, PTC_PASSCODE_STORE_FILE_SIZE)) {
            free(text);
            return PTC_ERR_STORAGE_READ_FAILED;
        }
    }
    if (!ptc_passcode_store_parse(text, out)) {
        free(text);
        return PTC_ERR_STORAGE_READ_FAILED;
    }
    free(text);
    return PTC_ERR_OK;
}

bool save_passcode_store(PtcSysmodule *sysmodule, const PtcDailyPasscodeStore *store)
{
    char path[320];
    char *text;
    bool ok;
    if (!sysmodule || !store) return false;
    text = (char *)calloc(PTC_PASSCODE_STORE_FILE_SIZE, 1);
    if (!text) return false;
    ok = ptc_passcode_store_format(store, text, PTC_PASSCODE_STORE_FILE_SIZE);
    if (ok) {
        join_path(path, sizeof(path), sysmodule->app_root, "passcodes.json");
        ok = sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text);
    }
    free(text);
    return ok;
}

typedef struct {
    uint16_t day_index;
    const PtcDailyPasscode *target_item;
    const PtcDailyPasscodeStore *store;
    uint32_t used_count;
    char *output;
    size_t length;
    bool changed;
} PtcPasscodeLedgerScan;

static bool visit_passcode_ledger_line(const char *line, void *ctx)
{
    PtcPasscodeLedgerScan *scan = (PtcPasscodeLedgerScan *)ctx;
    PtcPasscodeUsageRecord rec;
    if (!line || *line == '\0' || strcmp(line, "\r") == 0) return true;
    if (!ptc_passcode_usage_parse_line(line, &rec)) return false;
    if (scan->target_item &&
        rec.passcode_id == scan->target_item->id &&
        ptc_passcode_same_period(scan->target_item, rec.day_index, scan->day_index)) {
        if (scan->used_count < UINT32_MAX) ++scan->used_count;
    }
    if (scan->output) {
        char normalized[PTC_PASSCODE_LEDGER_LINE_SIZE];
        size_t len;
        uint16_t keep_from = scan->day_index;
        /* Keep records within the passcode's active period window (or all
           records for total-use cards). Unknown/deleted IDs only keep today
           and future rows to guard against clock rollback. */
        if (scan->store) {
            int idx = ptc_passcode_store_find_by_id(scan->store, rec.passcode_id);
            if (idx >= 0) {
                uint16_t win_start = ptc_passcode_period_window_start(
                    &scan->store->items[idx], scan->day_index);
                if (win_start < keep_from) keep_from = win_start;
            }
        }
        if (rec.day_index < keep_from) {
            scan->changed = true;
            return true;
        }
        if (!ptc_passcode_usage_format_line(&rec, normalized, sizeof(normalized))) return false;
        len = strlen(normalized);
        if (len + 2u >= sizeof(normalized)) return false;
        if (strlen(line) != len || strncmp(line, normalized, len) != 0) scan->changed = true;
        if (scan->length + len + 1u + PTC_PASSCODE_LEDGER_LINE_SIZE >= PTC_PASSCODE_LEDGER_MAX_BYTES) {
            return false;
        }
        memcpy(scan->output + scan->length, normalized, len);
        scan->length += len;
        scan->output[scan->length++] = '\n';
        scan->output[scan->length] = '\0';
    }
    return true;
}

static PtcErrorCode scan_passcode_ledger(PtcSysmodule *sysmodule, PtcPasscodeLedgerScan *scan)
{
    char path[320];
    char line[PTC_PASSCODE_LEDGER_LINE_SIZE];
    PtcStorageMetadata meta;
    join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_passcodes.jsonl");
    if (!sysmodule->storage->vtable->metadata ||
        !sysmodule->storage->vtable->metadata(sysmodule->storage, path, &meta)) {
        return PTC_ERR_STORAGE_READ_FAILED;
    }
    if (meta.type == PTC_STORAGE_ENTRY_MISSING) return PTC_ERR_OK;
    if (meta.type != PTC_STORAGE_ENTRY_FILE || !sysmodule->storage->vtable->read_lines ||
        !sysmodule->storage->vtable->read_lines(sysmodule->storage, path, line, sizeof(line),
            visit_passcode_ledger_line, scan)) {
        return PTC_ERR_STORAGE_READ_FAILED;
    }
    return PTC_ERR_OK;
}

PtcErrorCode count_passcode_uses_in_period(
    PtcSysmodule *sysmodule,
    uint16_t day_index,
    const PtcDailyPasscode *item,
    uint8_t *used_count)
{
    PtcPasscodeLedgerScan scan;
    PtcErrorCode err;
    if (!sysmodule || !item || !used_count) return PTC_ERR_BAD_REQUEST;
    *used_count = 0u;
    memset(&scan, 0, sizeof(scan));
    scan.day_index = day_index;
    scan.target_item = item;
    err = scan_passcode_ledger(sysmodule, &scan);
    if (err == PTC_ERR_OK) {
        *used_count = scan.used_count > 255u ? 255u : (uint8_t)scan.used_count;
    }
    return err;
}

PtcErrorCode compact_passcode_ledger(
    PtcSysmodule *sysmodule,
    uint16_t day_index,
    const PtcDailyPasscodeStore *store)
{
    PtcPasscodeLedgerScan scan;
    PtcErrorCode err;
    char path[320];
    if (!sysmodule) return PTC_ERR_BAD_REQUEST;
    memset(&scan, 0, sizeof(scan));
    scan.day_index = day_index;
    scan.store = store;
    scan.output = (char *)calloc(PTC_PASSCODE_LEDGER_MAX_BYTES, 1);
    if (!scan.output) return PTC_ERR_STORAGE_READ_FAILED;
    err = scan_passcode_ledger(sysmodule, &scan);
    if (err == PTC_ERR_OK && scan.changed) {
        join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_passcodes.jsonl");
        if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, scan.output)) {
            err = PTC_ERR_STORAGE_WRITE_FAILED;
        }
    }
    free(scan.output);
    return err;
}

bool consume_passcode_today(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    uint16_t day_index,
    uint32_t passcode_id,
    int64_t used_at,
    uint16_t effective_minutes)
{
    char path[320];
    char line[PTC_PASSCODE_LEDGER_LINE_SIZE];
    PtcPasscodeUsageRecord rec;
    bool ok;
    rec.day_index = day_index;
    rec.passcode_id = passcode_id;
    rec.used_at = used_at > 0 ? used_at : 1;
    rec.effective_minutes = effective_minutes;
    if (!ptc_passcode_usage_format_line(&rec, line, sizeof(line))) return false;
    join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_passcodes.jsonl");
    ok = sysmodule->storage->vtable->append_line(sysmodule->storage, path, line);
    append_event(sysmodule, request, ok ? "passcode_consumed" : "passcode_consume_failed",
        ok ? PTC_ERR_OK : PTC_ERR_STORAGE_WRITE_FAILED, "");
    return ok;
}

bool passcode_conflicts_pin_auth_json(const char *auth_text, const char *code)
{
    char salt_hex[64];
    char hash_hex[80];
    char computed_hex[65];
    uint8_t salt[16];
    uint8_t expected[32];
    uint8_t actual[32];
    if (!auth_text || !code) return false;
    if (!json_string(auth_text, "pin_salt", salt_hex, sizeof(salt_hex)) ||
        !json_string(auth_text, "pin_hash", hash_hex, sizeof(hash_hex)) ||
        salt_hex[0] == '\0' || hash_hex[0] == '\0') {
        return false;
    }
    if (!decode_hex_bytes(salt_hex, salt, sizeof(salt)) ||
        !decode_hex_bytes(hash_hex, expected, sizeof(expected))) {
        return false;
    }
    if (!ptc_remote_compute_pin_hash(code, salt, computed_hex) ||
        !decode_hex_bytes(computed_hex, actual, sizeof(actual))) {
        return false;
    }
    return ptc_remote_ct_equal(actual, expected, sizeof(actual));
}

static bool passcode_conflicts_parent_pin(PtcSysmodule *sysmodule, const char *code)
{
    char path[320];
    char text[1024];
    const PtcStorageVTable *io;
    if (!sysmodule || !code) return false;
    io = sysmodule->storage->vtable;
    join_path(path, sizeof(path), sysmodule->app_root, "auth.json");
    if (io->read_text_status) {
        if (io->read_text_status(sysmodule->storage, path, text, sizeof(text)) != PTC_STORAGE_READ_OK) {
            return false;
        }
    } else if (!io->exists(sysmodule->storage, path) ||
               !io->read_text(sysmodule->storage, path, text, sizeof(text))) {
        return false;
    }
    return passcode_conflicts_pin_auth_json(text, code);
}

bool process_passcode_management_request(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const PtcRuntimeConfig *config,
    bool disable_flag,
    PtcClockSnapshot now)
{
    PtcDailyPasscodeStore store;
    PtcErrorCode err;
    uint16_t max_minutes;
    int idx;
    if (!sysmodule || !request) return false;
    if (request->type != PTC_REQUEST_UPSERT_DAILY_PASSCODE &&
        request->type != PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED &&
        request->type != PTC_REQUEST_DELETE_DAILY_PASSCODE) {
        return false;
    }
    /* Allow emergency disabling of a passcode even under disable.flag. */
    if (disable_flag &&
        !(request->type == PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED && !request->passcode.enabled)) {
        (void)finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
        return true;
    }
    err = load_passcode_store(sysmodule, &store);
    if (err != PTC_ERR_OK) {
        (void)finish_with_error(sysmodule, request, "release", true, err, now.day_index);
        return true;
    }
    max_minutes = (config && config->max_add_minutes >= 1u && config->max_add_minutes <= PTC_PASSCODE_MAX_MINUTES)
        ? config->max_add_minutes
        : PTC_PASSCODE_MAX_MINUTES;
    const char *activity_action = "passcode_update";
    char activity_label[PTC_PASSCODE_LABEL_SIZE] = "";
    uint16_t activity_minutes = 0u;
    if (request->type == PTC_REQUEST_UPSERT_DAILY_PASSCODE) {
        int dup_idx;
        if (!ptc_passcode_item_valid(&request->passcode, false)) {
            (void)finish_with_error(sysmodule, request, "release", true, PTC_ERR_BAD_REQUEST, now.day_index);
            return true;
        }
        if (request->passcode.minutes > max_minutes) {
            (void)finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_MINUTES_EXCEED_LIMIT, now.day_index);
            return true;
        }
        if (passcode_conflicts_parent_pin(sysmodule, request->passcode.code)) {
            (void)finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_PASSCODE_CONFLICTS_PIN, now.day_index);
            return true;
        }
        dup_idx = ptc_passcode_store_find_by_code(&store, request->passcode.code);
        activity_minutes = request->passcode.minutes;
        memcpy(activity_label, request->passcode.label, sizeof(activity_label));
        if (request->passcode.id == 0u) {
            PtcDailyPasscode created;
            activity_action = "passcode_create";
            if (store.count >= PTC_PASSCODE_MAX_COUNT) {
                (void)finish_with_error(sysmodule, request, "release", true,
                    PTC_ERR_PASSCODE_LIMIT_REACHED, now.day_index);
                return true;
            }
            if (dup_idx >= 0) {
                (void)finish_with_error(sysmodule, request, "release", true,
                    PTC_ERR_PASSCODE_DUPLICATE, now.day_index);
                return true;
            }
            created = request->passcode;
            created.id = store.next_id;
            if (created.id == 0u || created.id == UINT32_MAX) {
                (void)finish_with_error(sysmodule, request, "release", true,
                    PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
                return true;
            }
            if (created.period_kind != PTC_PASSCODE_PERIOD_INTERVAL) created.interval_days = 1u;
            if (created.max_uses == 0u) created.max_uses = 1u;
            created.created_at = now.unix_seconds > 0 ? now.unix_seconds : 1;
            store.next_id = created.id + 1u;
            store.items[store.count++] = created;
        } else {
            activity_action = "passcode_update";
            idx = ptc_passcode_store_find_by_id(&store, request->passcode.id);
            if (idx < 0) {
                (void)finish_with_error(sysmodule, request, "release", true,
                    PTC_ERR_PASSCODE_NOT_FOUND, now.day_index);
                return true;
            }
            if (dup_idx >= 0 && dup_idx != idx) {
                (void)finish_with_error(sysmodule, request, "release", true,
                    PTC_ERR_PASSCODE_DUPLICATE, now.day_index);
                return true;
            }
            store.items[idx].label[0] = '\0';
            memcpy(store.items[idx].label, request->passcode.label, sizeof(store.items[idx].label));
            memcpy(store.items[idx].code, request->passcode.code, sizeof(store.items[idx].code));
            store.items[idx].minutes = request->passcode.minutes;
            store.items[idx].enabled = request->passcode.enabled;
            store.items[idx].start_day_index = request->passcode.start_day_index;
            store.items[idx].end_day_index = request->passcode.end_day_index;
            store.items[idx].period_kind = request->passcode.period_kind;
            store.items[idx].interval_days = request->passcode.period_kind == PTC_PASSCODE_PERIOD_INTERVAL
                ? request->passcode.interval_days : 1u;
            store.items[idx].max_uses = request->passcode.max_uses == 0u ? 1u : request->passcode.max_uses;
            store.items[idx].day_filter = request->passcode.day_filter;
        }
    } else if (request->type == PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED) {
        idx = ptc_passcode_store_find_by_id(&store, request->passcode.id);
        if (idx < 0) {
            (void)finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_PASSCODE_NOT_FOUND, now.day_index);
            return true;
        }
        store.items[idx].enabled = request->passcode.enabled;
        activity_action = request->passcode.enabled ? "passcode_enable" : "passcode_disable";
        activity_minutes = store.items[idx].minutes;
        memcpy(activity_label, store.items[idx].label, sizeof(activity_label));
    } else {
        idx = ptc_passcode_store_find_by_id(&store, request->passcode.id);
        if (idx < 0) {
            (void)finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_PASSCODE_NOT_FOUND, now.day_index);
            return true;
        }
        activity_action = "passcode_delete";
        activity_minutes = store.items[idx].minutes;
        memcpy(activity_label, store.items[idx].label, sizeof(activity_label));
        if ((size_t)idx + 1u < store.count) {
            memmove(&store.items[idx], &store.items[idx + 1],
                (store.count - (size_t)idx - 1u) * sizeof(store.items[0]));
        }
        --store.count;
        memset(&store.items[store.count], 0, sizeof(store.items[0]));
    }
    if (!save_passcode_store(sysmodule, &store)) {
        (void)finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
        return true;
    }
    (void)record_activity_action_with_label(sysmodule, now, activity_action,
        activity_minutes, activity_minutes, activity_label);
    append_event(sysmodule, request, "passcode_updated", PTC_ERR_OK, "");
    (void)write_current_status_result(sysmodule, request, "release", false, now, false);
    return true;
}
