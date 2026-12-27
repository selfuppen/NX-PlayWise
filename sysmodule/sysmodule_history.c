#include "sysmodule_internal.h"
#include "../third_party/cjson/cJSON.h"

#define PTC_NONCE_LEDGER_COMPACT_CAPACITY 65536u

typedef struct {
    uint16_t day_index;
    uint32_t nonce;
    unsigned int version;
    bool used;
    bool *consumed_v2_map;
    char *output;
    size_t length;
    bool changed;
} PtcLedgerScan;

static bool ledger_number(const cJSON *root, const char *key, uint32_t max, uint32_t *value)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(item) || item->valuedouble < 0 || item->valuedouble > max) return false;
    *value = (uint32_t)item->valuedouble;
    return item->valuedouble == *value;
}

static bool visit_ledger_line(const char *line, void *ctx)
{
    PtcLedgerScan *scan = (PtcLedgerScan *)ctx;
    cJSON *root;
    uint32_t day, nonce, version = 1;
    bool valid;
    if (*line == '\0' || strcmp(line, "\r") == 0) return true;
    root = cJSON_ParseWithOpts(line, NULL, true);
    /* Reject ambiguous duplicate keys before interpreting replay records. */
    if (cJSON_IsObject(root)) {
        const cJSON *item, *other;
        for (item = root->child; item; item = item->next) {
            for (other = item->next; other; other = other->next) {
                if (strcmp(item->string, other->string) == 0) {
                    cJSON_Delete(root);
                    return false;
                }
            }
        }
    }
    valid = cJSON_IsObject(root) && ledger_number(root, "day_index", UINT16_MAX, &day) &&
        ledger_number(root, "nonce", PTC_TOKEN_MAX_NONCE, &nonce) &&
        (!cJSON_HasObjectItem(root, "token_version") || ledger_number(root, "token_version", 2, &version)) &&
        (version == 1 || version == 2) && (version != 2 || nonce <= PTC_TOKEN_V2_MAX_NONCE);
    cJSON_Delete(root);
    if (!valid) return false;
    if (day == scan->day_index && nonce == scan->nonce && version == scan->version) scan->used = true;
    if (scan->consumed_v2_map && day == scan->day_index && version == 2u &&
        nonce <= PTC_TOKEN_V2_MAX_NONCE) {
        scan->consumed_v2_map[nonce] = true;
    }
    if (scan->output) {
        char normalized[128];
        int length;
        /* Only expired dates are discarded. Preserve future records if the
           clock has moved backwards; never forget a still-redeemable nonce. */
        if (day < scan->day_index) { scan->changed = true; return true; }
        length = version == 2
            ? snprintf(normalized, sizeof(normalized), "{\"day_index\":%u,\"nonce\":%lu,\"token_version\":2}\n",
                (unsigned)day, (unsigned long)nonce)
            : snprintf(normalized, sizeof(normalized), "{\"day_index\":%u,\"nonce\":%lu}\n",
                (unsigned)day, (unsigned long)nonce);
        if (length < 0 || (size_t)length >= sizeof(normalized)) return false;
        if (strstr(scan->output, normalized)) { scan->changed = true; return true; }
        if (strlen(line) != (size_t)length - 1 ||
            strncmp(line, normalized, (size_t)length - 1) != 0) scan->changed = true;
        /* Reserve room for the next append so a successful grant remains
           recoverable even at the bounded same-day legacy ledger limit. */
        if (length < 0 || scan->length + (size_t)length + 128 >= PTC_NONCE_LEDGER_COMPACT_CAPACITY) return false;
        memcpy(scan->output + scan->length, normalized, (size_t)length);
        scan->length += (size_t)length;
        scan->output[scan->length] = '\0';
    }
    return true;
}

static PtcErrorCode scan_ledger(PtcSysmodule *sysmodule, PtcLedgerScan *scan)
{
    char path[320], line[256];
    PtcStorageMetadata meta;
    join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_nonces.jsonl");
    if (!sysmodule->storage->vtable->metadata ||
        !sysmodule->storage->vtable->metadata(sysmodule->storage, path, &meta)) return PTC_ERR_STORAGE_READ_FAILED;
    if (meta.type == PTC_STORAGE_ENTRY_MISSING) return PTC_ERR_OK;
    if (meta.type != PTC_STORAGE_ENTRY_FILE || !sysmodule->storage->vtable->read_lines ||
        !sysmodule->storage->vtable->read_lines(sysmodule->storage, path, line, sizeof(line),
            visit_ledger_line, scan)) return PTC_ERR_STORAGE_READ_FAILED;
    return PTC_ERR_OK;
}

PtcErrorCode check_nonce_used(PtcSysmodule *sysmodule, uint16_t day_index, uint32_t nonce,
                            unsigned int version, bool *used)
{
    PtcLedgerScan scan = {0};
    PtcErrorCode error;
    scan.day_index = day_index; scan.nonce = nonce; scan.version = version;
    *used = false;
    error = scan_ledger(sysmodule, &scan);
    if (error == PTC_ERR_OK) *used = scan.used;
    return error;
}

PtcErrorCode collect_consumed_v2_nonces(PtcSysmodule *sysmodule, uint16_t day_index,
                                        bool consumed[PTC_TOKEN_V2_MAX_NONCE + 1u])
{
    PtcLedgerScan scan = {0};
    if (!sysmodule || !consumed) return PTC_ERR_BAD_REQUEST;
    memset(consumed, 0, (PTC_TOKEN_V2_MAX_NONCE + 1u) * sizeof(bool));
    scan.day_index = day_index;
    scan.version = 2u;
    scan.consumed_v2_map = consumed;
    return scan_ledger(sysmodule, &scan);
}

PtcErrorCode compact_nonce_ledger(PtcSysmodule *sysmodule, uint16_t day_index)
{
    PtcLedgerScan scan = {0};
    PtcErrorCode error;
    char path[320];
    scan.day_index = day_index;
    scan.output = (char *)calloc(PTC_NONCE_LEDGER_COMPACT_CAPACITY, 1);
    if (!scan.output) return PTC_ERR_STORAGE_READ_FAILED;
    error = scan_ledger(sysmodule, &scan);
    if (error == PTC_ERR_OK && scan.changed) {
        join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_nonces.jsonl");
        if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, scan.output))
            error = PTC_ERR_STORAGE_WRITE_FAILED;
    }
    free(scan.output);
    return error;
}

bool consume_nonce(PtcSysmodule *sysmodule, const PtcRequest *request, uint16_t day_index, uint32_t nonce, unsigned int token_version)
{
    char path[320];
    char line[128];
    bool ok;
    join_path(path, sizeof(path), sysmodule->app_root, "ledger/used_nonces.jsonl");
    if (token_version == 2u) {
        snprintf(line, sizeof(line), "{\"day_index\":%u,\"nonce\":%lu,\"token_version\":2}", day_index, (unsigned long)nonce);
    } else {
        snprintf(line, sizeof(line), "{\"day_index\":%u,\"nonce\":%lu}", day_index, (unsigned long)nonce);
    }
    ok = sysmodule->storage->vtable->append_line(sysmodule->storage, path, line);
    append_event(sysmodule, request, ok ? "nonce_consumed" : "nonce_failed", ok ? PTC_ERR_OK : PTC_ERR_STORAGE_WRITE_FAILED, "");
    return ok;
}

static bool append_history_line(
    char **buf, size_t *cap, size_t *used, size_t max_cap, const char *line)
{
    size_t length = strlen(line);
    size_t needed;
    if (length + 2u > max_cap || *used > max_cap - (length + 2u)) return false;
    needed = *used + length + 2u;
    if (needed > *cap) {
        size_t new_cap = *cap ? *cap : 1024u;
        char *grown;
        while (new_cap < needed) {
            if (new_cap >= max_cap) { new_cap = max_cap; break; }
            new_cap = new_cap <= max_cap / 2u ? new_cap * 2u : max_cap;
        }
        grown = (char *)realloc(*buf, new_cap);
        if (!grown) return false;
        *buf = grown;
        *cap = new_cap;
    }
    memcpy(*buf + *used, line, length);
    *used += length;
    (*buf)[(*used)++] = '\n';
    (*buf)[*used] = '\0';
    return true;
}

static bool file_ends_with_newline(PtcStorage *storage, const char *path, const PtcStorageMetadata *meta)
{
    char last = '\0';
    size_t got = 0;
    if (!meta->size_valid || meta->size == 0 || !storage->vtable->read_range) return false;
    return storage->vtable->read_range(storage, path, meta->size - 1u, &last, 1u, &got) &&
        got == 1u && last == '\n';
}

typedef struct {
    PtcRedemptionHistoryRecord *records;
    size_t head;
    size_t count;
    bool has_empty_line;
} PtcRedemptionHistoryCollect;

static bool collect_redemption_line(const char *line, void *ctx)
{
    PtcRedemptionHistoryCollect *collect = (PtcRedemptionHistoryCollect *)ctx;
    PtcRedemptionHistoryRecord parsed;
    if (line[0] == '\0') {
        collect->has_empty_line = true;
        return true;
    }
    if (!ptc_redemption_history_parse_line(line, &parsed)) return false;
    if (collect->count == PTC_REDEMPTION_HISTORY_MAX_RECORDS) {
        collect->records[collect->head] = parsed;
        collect->head = (collect->head + 1u) % PTC_REDEMPTION_HISTORY_MAX_RECORDS;
    } else {
        size_t slot = (collect->head + collect->count) % PTC_REDEMPTION_HISTORY_MAX_RECORDS;
        collect->records[slot] = parsed;
        ++collect->count;
    }
    return true;
}

bool save_redemption_history(
    PtcSysmodule *sysmodule,
    const PtcRedemptionHistoryRecord *record)
{
    char path[320];
    char line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
    char new_line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
    PtcStorage *storage = sysmodule->storage;
    PtcStorageMetadata meta = {0};
    bool has_meta = false;
    bool exists = false;
    PtcRedemptionHistoryRecord *records = NULL;
    PtcRedemptionHistoryCollect collect = {0};
    char *output = NULL;
    size_t out_cap = 0;
    size_t out_used = 0;
    size_t index;
    bool ok = false;

    join_path(path, sizeof(path), sysmodule->app_root, "ledger/redemption-history.jsonl");
    if (!ptc_redemption_history_format_line(new_line, sizeof(new_line), record)) return false;

    if (storage->vtable->metadata) {
        if (!storage->vtable->metadata(storage, path, &meta)) return false;
        has_meta = true;
        if (meta.type == PTC_STORAGE_ENTRY_MISSING) {
            exists = false;
        } else if (meta.type == PTC_STORAGE_ENTRY_FILE) {
            exists = true;
        } else {
            return false;
        }
    } else {
        exists = storage->vtable->exists(storage, path);
    }

    if (!exists || (has_meta && meta.size_valid && meta.size == 0)) {
        size_t len = strlen(new_line);
        if (len + 2u > sizeof(line)) return false;
        memcpy(line, new_line, len);
        line[len] = '\n';
        line[len + 1u] = '\0';
        return storage->vtable->write_text_atomic(storage, path, line);
    }

    records = (PtcRedemptionHistoryRecord *)calloc(PTC_REDEMPTION_HISTORY_MAX_RECORDS, sizeof(*records));
    if (!records) return false;
    collect.records = records;

    if (storage->vtable->read_lines) {
        if (!storage->vtable->read_lines(
                storage, path, line, sizeof(line), collect_redemption_line, &collect)) {
            goto done;
        }
    } else {
        char *existing = (char *)calloc(PTC_REDEMPTION_HISTORY_FILE_SIZE, 1);
        char *cursor;
        bool parsed_ok = true;
        if (!existing) goto done;
        if (!storage->vtable->read_text(
                storage, path, existing, PTC_REDEMPTION_HISTORY_FILE_SIZE)) {
            free(existing);
            goto done;
        }
        cursor = existing;
        while (*cursor) {
            char *newline = strchr(cursor, '\n');
            size_t length = newline ? (size_t)(newline - cursor) : strlen(cursor);
            if (length == 0) {
                collect.has_empty_line = true;
                cursor = newline ? newline + 1 : cursor + length;
                continue;
            }
            if (length >= PTC_REDEMPTION_HISTORY_LINE_SIZE) { parsed_ok = false; break; }
            if (newline) *newline = '\0';
            if (!collect_redemption_line(cursor, &collect)) { parsed_ok = false; break; }
            if (!newline) break;
            cursor = newline + 1;
        }
        free(existing);
        if (!parsed_ok) goto done;
    }

    /* Fast path: when below the retention cap and the file is clean with a trailing
       newline, append only the new line instead of rewriting the entire file. */
    if (collect.count > 0 && collect.count < PTC_REDEMPTION_HISTORY_MAX_RECORDS &&
        !collect.has_empty_line && storage->vtable->append_line &&
        has_meta && file_ends_with_newline(storage, path, &meta)) {
        ok = storage->vtable->append_line(storage, path, new_line);
        goto done;
    }

    if (collect.count == PTC_REDEMPTION_HISTORY_MAX_RECORDS) {
        records[collect.head] = *record;
        collect.head = (collect.head + 1u) % PTC_REDEMPTION_HISTORY_MAX_RECORDS;
    } else {
        size_t slot = (collect.head + collect.count) % PTC_REDEMPTION_HISTORY_MAX_RECORDS;
        records[slot] = *record;
        ++collect.count;
    }

    out_cap = collect.count * 144u + 256u;
    if (out_cap > PTC_REDEMPTION_HISTORY_FILE_SIZE) out_cap = PTC_REDEMPTION_HISTORY_FILE_SIZE;
    output = (char *)malloc(out_cap);
    if (!output) goto done;
    output[0] = '\0';
    for (index = 0; index < collect.count; ++index) {
        size_t slot = (collect.head + index) % PTC_REDEMPTION_HISTORY_MAX_RECORDS;
        if (!ptc_redemption_history_format_line(line, sizeof(line), &records[slot]) ||
            !append_history_line(&output, &out_cap, &out_used, PTC_REDEMPTION_HISTORY_FILE_SIZE, line)) {
            goto done;
        }
    }
    ok = storage->vtable->write_text_atomic(storage, path, output);
done:
    free(output);
    free(records);
    return ok;
}

bool clear_redemption_history(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "ledger/redemption-history.jsonl");
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, "");
}

typedef struct {
    PtcActivityHistoryRecord *records;
    size_t head;
    size_t count;
    bool has_empty_line;
} PtcActivityHistoryCollect;

static bool collect_activity_line(const char *line, void *ctx)
{
    PtcActivityHistoryCollect *collect = (PtcActivityHistoryCollect *)ctx;
    PtcActivityHistoryRecord parsed;
    if (line[0] == '\0') {
        collect->has_empty_line = true;
        return true;
    }
    if (!ptc_activity_history_parse_line(line, &parsed)) return false;
    if (collect->count == PTC_ACTIVITY_HISTORY_MAX_RECORDS) {
        collect->records[collect->head] = parsed;
        collect->head = (collect->head + 1u) % PTC_ACTIVITY_HISTORY_MAX_RECORDS;
    } else {
        size_t slot = (collect->head + collect->count) % PTC_ACTIVITY_HISTORY_MAX_RECORDS;
        collect->records[slot] = parsed;
        ++collect->count;
    }
    return true;
}

bool save_activity_history(PtcSysmodule *sysmodule, const PtcActivityHistoryRecord *record)
{
    char path[320];
    char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    char new_line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    PtcStorage *storage = sysmodule->storage;
    PtcStorageMetadata meta = {0};
    bool has_meta = false;
    bool exists = false;
    PtcActivityHistoryRecord *records = NULL;
    PtcActivityHistoryCollect collect = {0};
    char *output = NULL;
    size_t out_cap = 0;
    size_t out_used = 0;
    size_t index;
    bool ok = false;

    join_path(path, sizeof(path), sysmodule->app_root, "activity/history.jsonl");
    if (!ptc_activity_history_format_line(new_line, sizeof(new_line), record)) return false;

    if (storage->vtable->metadata) {
        if (!storage->vtable->metadata(storage, path, &meta)) return false;
        has_meta = true;
        if (meta.type == PTC_STORAGE_ENTRY_MISSING) {
            exists = false;
        } else if (meta.type == PTC_STORAGE_ENTRY_FILE) {
            exists = true;
        } else {
            return false;
        }
    } else {
        exists = storage->vtable->exists(storage, path);
    }

    if (!exists || (has_meta && meta.size_valid && meta.size == 0)) {
        size_t len = strlen(new_line);
        if (len + 2u > sizeof(line)) return false;
        memcpy(line, new_line, len);
        line[len] = '\n';
        line[len + 1u] = '\0';
        return storage->vtable->write_text_atomic(storage, path, line);
    }

    records = (PtcActivityHistoryRecord *)calloc(PTC_ACTIVITY_HISTORY_MAX_RECORDS, sizeof(*records));
    if (!records) return false;
    collect.records = records;

    if (storage->vtable->read_lines) {
        if (!storage->vtable->read_lines(
                storage, path, line, sizeof(line), collect_activity_line, &collect)) {
            goto done;
        }
    } else {
        char *existing = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
        char *cursor;
        bool parsed_ok = true;
        if (!existing) goto done;
        if (!storage->vtable->read_text(
                storage, path, existing, PTC_ACTIVITY_HISTORY_FILE_SIZE)) {
            free(existing);
            goto done;
        }
        cursor = existing;
        while (*cursor) {
            char *newline = strchr(cursor, '\n');
            size_t length = newline ? (size_t)(newline - cursor) : strlen(cursor);
            if (length == 0) {
                collect.has_empty_line = true;
                cursor = newline ? newline + 1 : cursor + length;
                continue;
            }
            if (length >= PTC_ACTIVITY_HISTORY_LINE_SIZE) { parsed_ok = false; break; }
            if (newline) *newline = '\0';
            if (!collect_activity_line(cursor, &collect)) { parsed_ok = false; break; }
            if (!newline) break;
            cursor = newline + 1;
        }
        free(existing);
        if (!parsed_ok) goto done;
    }

    /* Fast path: when below the retention cap and the file is clean with a trailing
       newline, append only the new line instead of rewriting the entire file. */
    if (collect.count > 0 && collect.count < PTC_ACTIVITY_HISTORY_MAX_RECORDS &&
        !collect.has_empty_line && storage->vtable->append_line &&
        has_meta && file_ends_with_newline(storage, path, &meta)) {
        ok = storage->vtable->append_line(storage, path, new_line);
        goto done;
    }

    if (collect.count == PTC_ACTIVITY_HISTORY_MAX_RECORDS) {
        records[collect.head] = *record;
        collect.head = (collect.head + 1u) % PTC_ACTIVITY_HISTORY_MAX_RECORDS;
    } else {
        size_t slot = (collect.head + collect.count) % PTC_ACTIVITY_HISTORY_MAX_RECORDS;
        records[slot] = *record;
        ++collect.count;
    }

    out_cap = collect.count * 144u + 256u;
    if (out_cap > PTC_ACTIVITY_HISTORY_FILE_SIZE) out_cap = PTC_ACTIVITY_HISTORY_FILE_SIZE;
    output = (char *)malloc(out_cap);
    if (!output) goto done;
    output[0] = '\0';
    for (index = 0; index < collect.count; ++index) {
        size_t slot = (collect.head + index) % PTC_ACTIVITY_HISTORY_MAX_RECORDS;
        if (!ptc_activity_history_format_line(line, sizeof(line), &records[slot]) ||
            !append_history_line(&output, &out_cap, &out_used, PTC_ACTIVITY_HISTORY_FILE_SIZE, line)) {
            goto done;
        }
    }
    ok = storage->vtable->write_text_atomic(storage, path, output);
done:
    free(output);
    free(records);
    return ok;
}

bool clear_activity_history(PtcSysmodule *sysmodule)
{
    char path[320];
    join_path(path, sizeof(path), sysmodule->app_root, "activity/history.jsonl");
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, "");
}

#ifndef PLAYWISE_DEVICE_LAB
#define PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS 2u
#define PTC_DAILY_SUMMARY_CURRENT_FILE_SIZE \
    (PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS * PTC_DAILY_SUMMARY_LINE_SIZE + 1u)

static bool parse_daily_summary_buffer(const char *text, PtcDailySummaryRecord *records,
    size_t capacity, size_t *count)
{
    const char *cursor = text;
    *count = 0;
    while (*cursor) {
        const char *newline = strchr(cursor, '\n');
        size_t length = newline ? (size_t)(newline - cursor) : strlen(cursor);
        char line[PTC_DAILY_SUMMARY_LINE_SIZE];
        PtcDailySummaryRecord parsed;
        size_t index;
        if (length == 0) {
            cursor = newline ? newline + 1 : cursor + length;
            continue;
        }
        if (length >= sizeof(line)) return false;
        memcpy(line, cursor, length);
        line[length] = '\0';
        if (!ptc_daily_summary_parse_line(line, &parsed)) return false;
        for (index = 0; index < *count; ++index)
            if (records[index].day_index == parsed.day_index &&
                records[index].direct_source == parsed.direct_source) break;
        if (index < *count) ptc_daily_summary_merge(&records[index], &parsed);
        else {
            if (*count == capacity) return false;
            records[(*count)++] = parsed;
        }
        if (!newline) break;
        cursor = newline + 1;
    }
    return true;
}

static bool format_daily_summary_buffer(const PtcDailySummaryRecord *records, size_t count,
    char *out, size_t out_size)
{
    char formatted[PTC_DAILY_SUMMARY_LINE_SIZE];
    size_t used = 0;
    size_t index;
    for (index = 0; index < count; ++index) {
        size_t length;
        if (!ptc_daily_summary_format_line(formatted, sizeof(formatted), &records[index])) return false;
        length = strlen(formatted);
        if (used + length + 2u > out_size) return false;
        memcpy(out + used, formatted, length);
        used += length;
        out[used++] = '\n';
    }
    out[used] = '\0';
    return true;
}

static bool history_has_daily_summary_row(PtcSysmodule *sysmodule, uint16_t day_index, bool direct_source)
{
    char path[320];
    char *existing = NULL;
    PtcDailySummaryRecord records[PTC_DAILY_SUMMARY_MAX_RECORDS];
    size_t count = 0;
    size_t index;
    bool found = false;
    join_path(path, sizeof(path), sysmodule->app_root, "stats/daily-summaries.jsonl");
    if (!sysmodule->storage->vtable->exists(sysmodule->storage, path)) return false;
    existing = calloc(1, PTC_DAILY_SUMMARY_FILE_SIZE);
    if (!existing) return false;
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, existing, PTC_DAILY_SUMMARY_FILE_SIZE) ||
        !parse_daily_summary_buffer(existing, records, PTC_DAILY_SUMMARY_MAX_RECORDS, &count)) goto done;
    for (index = 0; index < count; ++index) {
        if (records[index].day_index == day_index && records[index].direct_source == direct_source) {
            found = true;
            break;
        }
    }
done:
    free(existing);
    return found;
}

static bool load_day_rows_from_history(PtcSysmodule *sysmodule, uint16_t day_index,
    PtcDailySummaryRecord *out_rows, size_t capacity, size_t *out_count)
{
    char path[320];
    char *existing = NULL;
    PtcDailySummaryRecord records[PTC_DAILY_SUMMARY_MAX_RECORDS];
    size_t count = 0;
    size_t index;
    bool ok = false;
    *out_count = 0;
    join_path(path, sizeof(path), sysmodule->app_root, "stats/daily-summaries.jsonl");
    if (!sysmodule->storage->vtable->exists(sysmodule->storage, path)) return true;
    existing = calloc(1, PTC_DAILY_SUMMARY_FILE_SIZE);
    if (!existing) return false;
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, existing, PTC_DAILY_SUMMARY_FILE_SIZE) ||
        !parse_daily_summary_buffer(existing, records, PTC_DAILY_SUMMARY_MAX_RECORDS, &count)) goto done;
    for (index = 0; index < count; ++index) {
        if (records[index].day_index != day_index) continue;
        if (*out_count == capacity) goto done;
        out_rows[(*out_count)++] = records[index];
    }
    ok = true;
done:
    free(existing);
    return ok;
}

static bool archive_daily_summaries(PtcSysmodule *sysmodule,
    const PtcDailySummaryRecord *incoming, size_t incoming_count)
{
    char path[320];
    /* History grows to two source rows per date; allocate full archive buffers
       only when rolling over across days rather than every minute. */
    char *existing = calloc(1, PTC_DAILY_SUMMARY_FILE_SIZE);
    char *output = calloc(1, PTC_DAILY_SUMMARY_FILE_SIZE);
    PtcDailySummaryRecord records[PTC_DAILY_SUMMARY_MAX_RECORDS];
    size_t count = 0;
    size_t k;
    bool modified = false;
    bool ok = false;
    if (!existing || !output) goto done;
    if (incoming_count == 0) { ok = true; goto done; }
    join_path(path, sizeof(path), sysmodule->app_root, "stats/daily-summaries.jsonl");
    if (sysmodule->storage->vtable->exists(sysmodule->storage, path)) {
        if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, existing, PTC_DAILY_SUMMARY_FILE_SIZE)) goto done;
    } else existing[0] = '\0';
    if (!parse_daily_summary_buffer(existing, records, PTC_DAILY_SUMMARY_MAX_RECORDS, &count)) goto done;
    for (k = 0; k < incoming_count; ++k) {
        const PtcDailySummaryRecord *record = &incoming[k];
        size_t index;
        bool replaced = false;
        for (index = 0; index < count; ++index) {
            if (records[index].day_index == record->day_index && records[index].direct_source == record->direct_source) {
                ptc_daily_summary_merge(&records[index], record);
                replaced = true;
                modified = true;
            }
        }
        /* Retain 30 distinct dates, including both old estimates and direct rows.
           Removing a date removes both sources; never silently truncate a file. */
        if (!replaced) {
            size_t dates = 0;
            uint16_t oldest = UINT16_MAX;
            bool date_present = false;
            for (index = 0; index < count; ++index) {
                size_t prior;
                if (records[index].day_index == record->day_index) date_present = true;
                if (records[index].day_index < oldest) oldest = records[index].day_index;
                for (prior = 0; prior < index; ++prior)
                    if (records[prior].day_index == records[index].day_index) break;
                if (prior == index) ++dates;
            }
            if (!date_present && dates >= 30u) {
                size_t kept = 0;
                if (record->day_index <= oldest) continue;
                for (index = 0; index < count; ++index)
                    if (records[index].day_index != oldest) records[kept++] = records[index];
                count = kept;
            }
            if (count == PTC_DAILY_SUMMARY_MAX_RECORDS) goto done;
            records[count++] = *record;
            modified = true;
        }
    }
    if (!modified) { ok = true; goto done; }
    if (!format_daily_summary_buffer(records, count, output, PTC_DAILY_SUMMARY_FILE_SIZE)) goto done;
    ok = sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, output);
done:
    free(existing);
    free(output);
    return ok;
}

static bool save_daily_summary(PtcSysmodule *sysmodule, const PtcDailySummaryRecord *record, bool only_existing)
{
    char current_path[320];
    char current_text[PTC_DAILY_SUMMARY_CURRENT_FILE_SIZE];
    char output[PTC_DAILY_SUMMARY_CURRENT_FILE_SIZE];
    PtcDailySummaryRecord current_rows[PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS];
    size_t current_count = 0;
    size_t index;
    bool current_existed;
    bool replaced = false;
    join_path(current_path, sizeof(current_path), sysmodule->app_root, "stats/daily-summaries-current.jsonl");
    current_existed = sysmodule->storage->vtable->exists(sysmodule->storage, current_path);
    if (current_existed) {
        if (!sysmodule->storage->vtable->read_text(
                sysmodule->storage, current_path, current_text, sizeof(current_text))) return false;
        if (!parse_daily_summary_buffer(
                current_text, current_rows, PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS, &current_count)) return false;
        for (index = 1; index < current_count; ++index) {
            if (current_rows[index].day_index != current_rows[0].day_index) return false;
        }
    } else {
        current_text[0] = '\0';
    }
    if (current_count > 0 && current_rows[0].day_index != record->day_index) {
        if (only_existing && !history_has_daily_summary_row(sysmodule, record->day_index, record->direct_source)) {
            return false;
        }
        if (!archive_daily_summaries(sysmodule, current_rows, current_count)) return false;
        current_count = 0;
    }
    if (current_count == 0) {
        if (!load_day_rows_from_history(sysmodule, record->day_index,
                current_rows, PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS, &current_count)) return false;
    }
    for (index = 0; index < current_count; ++index) {
        if (current_rows[index].day_index == record->day_index &&
            current_rows[index].direct_source == record->direct_source) {
            ptc_daily_summary_merge(&current_rows[index], record);
            replaced = true;
        }
    }
    if (!replaced) {
        if (only_existing || current_count == PTC_DAILY_SUMMARY_CURRENT_MAX_RECORDS) return false;
        current_rows[current_count++] = *record;
    }
    if (!format_daily_summary_buffer(current_rows, current_count, output, sizeof(output))) return false;
    if (current_existed && strcmp(current_text, output) == 0) return true;
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, current_path, output);
}
#endif

static const char *activity_action_for_request(PtcRequestType type)
{
    switch (type) {
    case PTC_REQUEST_SET_TODAY_LIMIT: return "today_limit";
    case PTC_REQUEST_ADD_TODAY_MINUTES: return "today_add";
    case PTC_REQUEST_DISABLE_TODAY_LIMIT: return "today_unlimited";
    case PTC_REQUEST_RESTORE_TODAY_POLICY: return "today_restore";
    case PTC_REQUEST_SET_WEEKLY_TEMPLATE: return "weekly_update";
    case PTC_REQUEST_SET_HOLIDAY_POLICY: return "holiday_update";
    case PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR: return "calendar_activate";
    case PTC_REQUEST_SET_SCHEDULED_OVERRIDE: return "scheduled_update";
    case PTC_REQUEST_SET_AUTONOMY_POLICY: return "autonomy_update";
    case PTC_REQUEST_SET_BEDTIME_POLICY: return "bedtime_update";
    case PTC_REQUEST_SET_SCHOOL_POLICY: return "school_update";
    case PTC_REQUEST_SKIP_SCHOOL: return "school_skip";
    case PTC_REQUEST_CLEAR_SCHOOL_SKIP: return "school_skip_cleared";
    case PTC_REQUEST_SET_EYE_CARE_POLICY: return "eye_care_update";
    case PTC_REQUEST_SKIP_EYE_CARE_BREAK: return "eye_care_skip";
    case PTC_REQUEST_SET_DOCK_POLICY: return "dock_update";
    case PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY: return "dock_waive";
    case PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS: return "bedtime_confirm";
    case PTC_REQUEST_SKIP_BEDTIME: return "bedtime_skip";
    case PTC_REQUEST_CLEAR_BEDTIME_SKIP: return "bedtime_skip_cleared";
    case PTC_REQUEST_DISABLE_BEDTIME: return "bedtime_disable";
    case PTC_REQUEST_RETRY_SETUP_RELEASE: return "control_resumed";
    case PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT: return "install_restored";
    case PTC_REQUEST_OFFLINE_CODE: return "offline_grant";
    case PTC_REQUEST_CLAIM_DAILY_BUFFER: return "daily_buffer";
    default: return NULL;
    }
}

bool record_activity_action_with_label(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const char *action, uint16_t minutes, uint16_t effective_minutes, const char *label)
{
    PtcActivityHistoryRecord record;
    if (!action || action[0] == '\0') return true;
    memset(&record, 0, sizeof(record));
    record.occurred_at = now.unix_seconds;
    record.day_index = now.day_index;
    snprintf(record.action, sizeof(record.action), "%s", action);
    record.minutes = minutes;
    record.effective_minutes = effective_minutes;
    if (label && label[0] != '\0') {
        snprintf(record.label, sizeof(record.label), "%s", label);
    }
    return save_activity_history(sysmodule, &record);
}

bool record_activity_action(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const char *action, uint16_t minutes, uint16_t effective_minutes)
{
    return record_activity_action_with_label(sysmodule, now, action, minutes, effective_minutes, NULL);
}

bool record_activity(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now, uint16_t minutes, uint16_t effective_minutes)
{
    const char *action = activity_action_for_request(request ? request->type : PTC_REQUEST_UNKNOWN);
    if (!action) return true;
    return record_activity_action(sysmodule, now, action, minutes, effective_minutes);
}

#ifndef PLAYWISE_DEVICE_LAB
bool ptc_sysmodule_flush_summary(PtcSysmodule *sysmodule)
{
    if (!sysmodule->summary_dirty) return true;
    const PtcDailySummaryRecord *pending = &sysmodule->summary_latest;
    if (!save_daily_summary(sysmodule, pending, false)) {
        sysmodule->summary_retry = true;
        return false;
    }
    sysmodule->summary_saved_at = pending->observed_at;
    sysmodule->summary_saved_ns = pending->total_ns;
    sysmodule->summary_dirty = sysmodule->summary_retry = false;
    return true;
}

static bool parse_usage_timeline_buffer(const char *text, PtcUsageTimelineDay *records,
    size_t capacity, size_t *count)
{
    const char *cursor = text;
    *count = 0;
    while (*cursor) {
        const char *newline = strchr(cursor, '\n');
        size_t length = newline ? (size_t)(newline - cursor) : strlen(cursor);
        char line[PTC_USAGE_TIMELINE_LINE_SIZE];
        PtcUsageTimelineDay parsed;
        size_t index;
        if (length == 0) {
            cursor = newline ? newline + 1 : cursor + length;
            continue;
        }
        if (length >= sizeof(line)) return false;
        memcpy(line, cursor, length);
        line[length] = '\0';
        if (!ptc_usage_timeline_parse_line(line, &parsed)) return false;
        for (index = 0; index < *count; ++index)
            if (records[index].day_index == parsed.day_index) break;
        if (index < *count) ptc_usage_timeline_merge(&records[index], &parsed);
        else {
            if (*count == capacity) return false;
            records[(*count)++] = parsed;
        }
        if (!newline) break;
        cursor = newline + 1;
    }
    return true;
}

static bool format_usage_timeline_buffer(const PtcUsageTimelineDay *records, size_t count,
    char *out, size_t out_size)
{
    char formatted[PTC_USAGE_TIMELINE_LINE_SIZE];
    size_t used = 0;
    size_t index;
    for (index = 0; index < count; ++index) {
        size_t length;
        if (!ptc_usage_timeline_format_line(formatted, sizeof(formatted), &records[index])) return false;
        length = strlen(formatted);
        if (used + length + 2u > out_size) return false;
        memcpy(out + used, formatted, length);
        used += length;
        out[used++] = '\n';
    }
    out[used] = '\0';
    return true;
}

static bool load_usage_timeline_day_from_file(PtcSysmodule *sysmodule, const char *rel_path,
    size_t max_file_size, uint16_t day_index, PtcUsageTimelineDay *out, bool *found)
{
    char path[320];
    char *text = NULL;
    PtcUsageTimelineDay *records = NULL;
    size_t max_records = max_file_size == PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE
        ? 2u : PTC_USAGE_TIMELINE_MAX_DAYS;
    size_t count = 0;
    size_t i;
    bool ok = false;
    *found = false;
    join_path(path, sizeof(path), sysmodule->app_root, rel_path);
    if (!sysmodule->storage->vtable->exists(sysmodule->storage, path)) return true;
    text = (char *)calloc(1, max_file_size);
    records = (PtcUsageTimelineDay *)calloc(max_records, sizeof(*records));
    if (!text || !records) goto done;
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, max_file_size) ||
        !parse_usage_timeline_buffer(text, records, max_records, &count)) goto done;
    for (i = 0; i < count; ++i) {
        if (records[i].day_index != day_index) continue;
        *out = records[i];
        *found = true;
        break;
    }
    ok = true;
done:
    free(records);
    free(text);
    return ok;
}

static bool archive_usage_timeline(PtcSysmodule *sysmodule,
    const PtcUsageTimelineDay *incoming, size_t incoming_count)
{
    char path[320];
    char *existing = NULL;
    char *output = NULL;
    PtcUsageTimelineDay *records = NULL;
    size_t count = 0;
    size_t k;
    bool modified = false;
    bool ok = false;
    if (incoming_count == 0) return true;
    existing = (char *)calloc(1, PTC_USAGE_TIMELINE_FILE_SIZE);
    output = (char *)calloc(1, PTC_USAGE_TIMELINE_FILE_SIZE);
    records = (PtcUsageTimelineDay *)calloc(PTC_USAGE_TIMELINE_MAX_DAYS, sizeof(*records));
    if (!existing || !output || !records) goto done;
    join_path(path, sizeof(path), sysmodule->app_root, "stats/daily-timeline.jsonl");
    if (sysmodule->storage->vtable->exists(sysmodule->storage, path)) {
        if (!sysmodule->storage->vtable->read_text(
                sysmodule->storage, path, existing, PTC_USAGE_TIMELINE_FILE_SIZE)) goto done;
    } else {
        existing[0] = '\0';
    }
    if (!parse_usage_timeline_buffer(existing, records, PTC_USAGE_TIMELINE_MAX_DAYS, &count)) goto done;
    for (k = 0; k < incoming_count; ++k) {
        const PtcUsageTimelineDay *record = &incoming[k];
        size_t i;
        bool merged = false;
        for (i = 0; i < count; ++i) {
            if (records[i].day_index == record->day_index) {
                ptc_usage_timeline_merge(&records[i], record);
                merged = true;
                modified = true;
                break;
            }
        }
        if (!merged) {
            if (count >= PTC_USAGE_TIMELINE_MAX_DAYS) {
                uint16_t oldest = UINT16_MAX;
                size_t kept = 0;
                for (i = 0; i < count; ++i) {
                    if (records[i].day_index < oldest) oldest = records[i].day_index;
                }
                if (record->day_index <= oldest) continue;
                for (i = 0; i < count; ++i) {
                    if (records[i].day_index != oldest) records[kept++] = records[i];
                }
                count = kept;
            }
            if (count >= PTC_USAGE_TIMELINE_MAX_DAYS) goto done;
            records[count++] = *record;
            modified = true;
        }
    }
    if (!modified) { ok = true; goto done; }
    if (!format_usage_timeline_buffer(records, count, output, PTC_USAGE_TIMELINE_FILE_SIZE)) goto done;
    ok = sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, output);
done:
    free(records);
    free(output);
    free(existing);
    return ok;
}

static bool save_usage_timeline(PtcSysmodule *sysmodule, const PtcUsageTimelineDay *record)
{
    char current_path[320];
    char current_text[PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE];
    char output[PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE];
    PtcUsageTimelineDay current_rows[2];
    size_t current_count = 0;
    bool current_existed;
    bool merged = false;
    size_t i;
    join_path(current_path, sizeof(current_path), sysmodule->app_root, "stats/daily-timeline-current.jsonl");
    current_existed = sysmodule->storage->vtable->exists(sysmodule->storage, current_path);
    if (current_existed) {
        if (!sysmodule->storage->vtable->read_text(
                sysmodule->storage, current_path, current_text, sizeof(current_text))) return false;
        if (!parse_usage_timeline_buffer(current_text, current_rows, 2u, &current_count)) return false;
        if (current_count > 1u && current_rows[1].day_index != current_rows[0].day_index) return false;
    } else {
        current_text[0] = '\0';
    }
    if (current_count > 0 && current_rows[0].day_index != record->day_index) {
        if (!archive_usage_timeline(sysmodule, current_rows, current_count)) return false;
        current_count = 0;
    }
    if (current_count == 0) {
        PtcUsageTimelineDay archived;
        bool found = false;
        if (!load_usage_timeline_day_from_file(sysmodule, "stats/daily-timeline.jsonl",
                PTC_USAGE_TIMELINE_FILE_SIZE, record->day_index, &archived, &found)) return false;
        if (found) current_rows[current_count++] = archived;
    }
    for (i = 0; i < current_count; ++i) {
        if (current_rows[i].day_index == record->day_index) {
            ptc_usage_timeline_merge(&current_rows[i], record);
            merged = true;
            break;
        }
    }
    if (!merged) {
        if (current_count >= 2u) return false;
        current_rows[current_count++] = *record;
    }
    if (!format_usage_timeline_buffer(current_rows, current_count, output, sizeof(output))) return false;
    if (current_existed && strcmp(current_text, output) == 0) return true;
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, current_path, output);
}

bool ptc_sysmodule_flush_timeline(PtcSysmodule *sysmodule)
{
    if (!sysmodule->timeline_dirty) return true;
    if (!save_usage_timeline(sysmodule, &sysmodule->timeline_current)) {
        sysmodule->timeline_retry = true;
        return false;
    }
    sysmodule->timeline_saved_at = sysmodule->timeline_current.updated_at;
    sysmodule->timeline_saved_total_s = sysmodule->timeline_current.total_seconds;
    sysmodule->timeline_dirty = sysmodule->timeline_retry = false;
    return true;
}

static bool record_usage_timeline_sample(PtcSysmodule *sysmodule, PtcClockSnapshot observed,
    uint64_t total_ns, int64_t captured_at)
{
    bool changed;
    bool fresh_baseline = false;
    if (!sysmodule->timeline_loaded || sysmodule->timeline_current.day_index != observed.day_index) {
        PtcUsageTimelineDay loaded;
        bool found_current = false;
        bool found_archive = false;
        if (sysmodule->timeline_dirty && sysmodule->timeline_current.day_index != observed.day_index) {
            if (!ptc_sysmodule_flush_timeline(sysmodule)) return false;
            sysmodule->timeline_saved_at = 0;
            sysmodule->timeline_saved_total_s = 0;
        }
        memset(&loaded, 0, sizeof(loaded));
        loaded.day_index = observed.day_index;
        if (load_usage_timeline_day_from_file(sysmodule, "stats/daily-timeline-current.jsonl",
                PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE, observed.day_index, &loaded, &found_current)) {
            if (!found_current) {
                (void)load_usage_timeline_day_from_file(sysmodule, "stats/daily-timeline.jsonl",
                    PTC_USAGE_TIMELINE_FILE_SIZE, observed.day_index, &loaded, &found_archive);
            }
        }
        sysmodule->timeline_current = loaded;
        sysmodule->timeline_loaded = true;
        sysmodule->timeline_dirty = false;
        sysmodule->timeline_retry = false;
        sysmodule->timeline_saved_total_s = (found_current || found_archive) ? loaded.total_seconds : 0u;
        sysmodule->timeline_saved_at = (found_current || found_archive) ? loaded.updated_at : 0;
        fresh_baseline = !found_current && !found_archive;
    }
    changed = ptc_usage_timeline_apply_sample(&sysmodule->timeline_tracker,
        &sysmodule->timeline_current, observed.day_index, observed.minute_of_day,
        observed.second_of_minute, total_ns, captured_at, observed.unix_seconds);
    if (sysmodule->coalesce_summary && fresh_baseline) {
        /* 首次建立当天基线时不触发多余 SD 写入，保证 1 小时静止预算不变；
           仅在后续观测到消费增长时才置脏并按 300s 合并落盘。 */
        sysmodule->timeline_saved_at = observed.unix_seconds;
        sysmodule->timeline_saved_total_s = sysmodule->timeline_current.total_seconds;
        return true;
    }
    if (!changed && !sysmodule->timeline_retry) return true;
    if (sysmodule->coalesce_summary && !sysmodule->timeline_retry &&
        sysmodule->timeline_current.total_seconds <= sysmodule->timeline_saved_total_s) {
        return true;
    }
    sysmodule->timeline_dirty = true;
    if (!sysmodule->coalesce_summary || sysmodule->timeline_retry || sysmodule->timeline_saved_at <= 0 ||
        observed.unix_seconds - sysmodule->timeline_saved_at >= 300) {
        return ptc_sysmodule_flush_timeline(sysmodule);
    }
    return true;
}

static bool store_sample(PtcSysmodule *sysmodule, const PtcDailySummaryRecord *record, bool read_failed)
{
    const PtcDailySummaryRecord *last = &sysmodule->summary_latest;
    bool reliable = record->direct_source && record->latest_available;
    bool continuous = reliable && (sysmodule->summary_saved_at > 0 || sysmodule->summary_dirty) &&
        last->day_index == record->day_index &&
        record->observed_at >= last->observed_at && record->captured_at >= last->captured_at &&
        record->total_ns >= last->total_ns;
    if (!continuous) {
        /* Never discard a pending lower bound on a fault, rollover or clock jump. */
        if (!ptc_sysmodule_flush_summary(sysmodule)) return false;
        sysmodule->summary_saved_at = 0;
    }
    if (!sysmodule->coalesce_summary || !reliable)
        return save_daily_summary(sysmodule, record, read_failed);
    bool changed = !continuous || sysmodule->summary_retry || record->limited != last->limited ||
        record->configured_minutes != last->configured_minutes || record->granted_minutes != last->granted_minutes ||
        record->remaining_available != last->remaining_available || strcmp(record->rule_source, last->rule_source);
    sysmodule->summary_latest = *record;
    sysmodule->summary_dirty = true;
    int64_t interval = record->total_ns == sysmodule->summary_saved_ns ? 900 : 300;
    if (!changed && record->observed_at - sysmodule->summary_saved_at < interval) return true;
    return ptc_sysmodule_flush_summary(sysmodule);
}

int usage_summary_for_tick(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const PtcControlObservation *observation, const PtcRules *validated_rules, bool active_setup)
{
    PtcSetupState setup;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcPctlStatus pctl_status;
    PtcEffectiveRule effective;
    PtcDailySummaryRecord record;
    int64_t consumed;
    bool read_failed;
    if (!active_setup && (!load_setup_state(sysmodule, &setup) || strcmp(setup.phase, "active") != 0)) return 0;
    if (!validated_rules) {
        if (!load_rules(sysmodule, &rules)) return 0;
        validated_rules = &rules;
    }
    if (!load_state(sysmodule, &runtime_state)) return 0;
    PtcClockSnapshot current = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (observation && observation->sampled && observation->error == PTC_ERR_OK &&
        observation->clock.day_index == now.day_index && observation->clock.day_index == current.day_index &&
        observation->clock.unix_seconds == current.unix_seconds) {
        pctl_status = observation->status;
        read_failed = false;
    } else {
        memset(&pctl_status, 0, sizeof(pctl_status));
        read_failed = sysmodule->pctl->vtable->read_status(sysmodule->pctl,
                ptc_weekday_from_day_index(now.day_index), &pctl_status) != PTC_ERR_OK;
        if (read_failed) memset(&pctl_status, 0, sizeof(pctl_status));
    }
    memset(&record, 0, sizeof(record));
    effective = ptc_rules_resolve(validated_rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
    record.day_index = now.day_index;
    record.captured_at = now.unix_seconds;
    snprintf(record.rule_source, sizeof(record.rule_source), "%s", ptc_rule_source_name(effective.source));
    record.limited = pctl_status.limited_today;
    record.configured_minutes = pctl_status.configured_minutes_available
        ? pctl_status.configured_minutes : (effective.rule.mode == PTC_RULE_MODE_LIMIT ? effective.rule.minutes : 0u);
    record.remaining_available = pctl_status.remaining_available &&
        pctl_status.remaining_minutes <= 1440u;
    record.remaining_minutes = record.remaining_available
        ? (uint16_t)pctl_status.remaining_minutes : 0u;
    consumed = result_played_minutes(&pctl_status);
    record.consumed_available = consumed >= 0 && consumed <= 1440;
    record.consumed_minutes = consumed >= 0 && consumed <= 1440 ? (uint16_t)consumed : 0u;
    record.granted_minutes = runtime_state.summary_day_index == now.day_index
        ? runtime_state.summary_grant_minutes : 0u;
    if (pctl_status.usage_supported || read_failed) {
        PtcUsageCounter sample;
        PtcClockSnapshot observed = usage_sample_clock(sysmodule, now);
        record.direct_source = true;
        record.observed_at = observed.unix_seconds;
        record.consumed_available = !read_failed && direct_usage_sample(&pctl_status, observed, &sample) &&
            sample.total_ns <= PTC_DAILY_SUMMARY_DAY_NS;
        record.latest_available = record.consumed_available;
        record.total_ns = record.consumed_available ? sample.total_ns : 0;
        record.captured_at = record.consumed_available ? sample.captured_at : 0;
        record.consumed_minutes = (uint16_t)(record.total_ns / PTC_USAGE_MINUTE_NS);
        if (record.observed_at <= 0) return 0;
        if (record.consumed_available) {
            (void)record_usage_timeline_sample(sysmodule, observed, sample.total_ns, sample.captured_at);
        }
    }
    return store_sample(sysmodule, &record, read_failed) ? 1 : 0;
}

int usage_summary_tick(PtcSysmodule *sysmodule, PtcClockSnapshot now, const PtcControlObservation *observation)
{
    return usage_summary_for_tick(sysmodule, now, observation, NULL, false);
}
#endif
