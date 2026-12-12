#include "snapshot_reader.h"

#include <inttypes.h>

#include "net_json.h"
#include "../common/protocol/remote_auth.h"

static const char *const RULE_KEYS[] = {
    "week", "today_override_present", "today_override_day_index", "today_override_mode",
    "today_override_minutes", "scheduled_override_enabled", "scheduled_override_start_day_index",
    "scheduled_override_end_day_index", "scheduled_override_mode", "scheduled_override_minutes",
    "holiday_enabled", "holiday_mode", "holiday_minutes", "makeup_workday_mode", "makeup_workday_minutes",
    "daily_buffer_minutes",
    "bedtime_enabled", "bedtime_week", "bedtime_calendar_enabled",
    "bedtime_holiday_mode", "bedtime_holiday_enabled", "bedtime_holiday_start_minute",
    "bedtime_holiday_end_minute", "bedtime_makeup_mode", "bedtime_makeup_enabled",
    "bedtime_makeup_start_minute", "bedtime_makeup_end_minute",
    "bedtime_scheduled_present", "bedtime_scheduled_start_day_index", "bedtime_scheduled_end_day_index",
    "bedtime_scheduled_mode", "bedtime_scheduled_enabled", "bedtime_scheduled_start_minute",
    "bedtime_scheduled_end_minute", "school", "eye_care_enabled", "eye_care_play_minutes",
    "eye_care_rest_minutes", "force_docked", "undocked_limit_enabled", "undocked_daily_minutes",
};
static const char *const RULE_CHILD_KEYS[] = {
    "mode", "minutes", "enabled", "start_minute", "end_minute",
    "days", "date", "pause_on_holidays", "start", "end", "windows",
};
static const char *const PRIVATE_KEYS[] = {
    "pin", "pin_hash", "pin_salt", "grant_secret", "remote_secret", "lan_key",
    "secret_sha256", "credentials", "auth", "used_nonces",
};
static const char *const RULE_MODES[] = {"limit", "unlimited", "inherit", "disabled", "custom"};

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static bool name_in(JsonSpan name, const char *const *keys, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) if (json_name_is(name, keys[i])) return true;
    return false;
}

/* A NULL output validates a raw receipt without rewriting it. All spans have
   already passed the strict parser, including depth and UTF-8 checks. */
static bool project_value(PtcNetJson *out, JsonSpan span, bool rules, unsigned depth)
{
    char open = *span.start;
    const char *p;
    bool first = true;
    if (open != '{' && open != '[') {
        if (out) {
            if (rules && open == '"' && !name_in(span, RULE_MODES, COUNT(RULE_MODES)))
                net_json_put(out, "null");
            else net_json_raw(out, span);
        }
        return true;
    }
    if (out) net_json_text(out, span.start, 1);
    p = json_space(span.start + 1);
    while (p < span.end - 1) {
        JsonSpan name = {0}, value = {0};
        bool include = true;
        if (open == '{') {
            if (!json_member(p, &name, &value)) return false;
            if (rules) {
                include = depth == 0 ? name_in(name, RULE_KEYS, COUNT(RULE_KEYS)) :
                    name_in(name, RULE_CHILD_KEYS, COUNT(RULE_CHILD_KEYS));
            } else if (name_in(name, PRIVATE_KEYS, COUNT(PRIVATE_KEYS))) {
                if (!out) return false;
                include = false;
            } else if (out && (json_name_is(name, "detail") || json_name_is(name, "disable_reason"))) {
                include = false;
            }
        } else {
            value = (JsonSpan){p, json_value_end(p, depth + 1u)};
            if (!value.end) return false;
        }
        if (include) {
            if (out) {
                if (!first) net_json_put(out, ",");
                if (open == '{') {
                    net_json_raw(out, name);
                    net_json_put(out, ":");
                }
                first = false;
            }
            if (!project_value(out, value, rules, depth + 1u)) return false;
        }
        p = json_space(value.end);
        if (*p == ',') p = json_space(p + 1);
    }
    if (out) net_json_text(out, span.end - 1, 1);
    return true;
}

bool ptc_net_receipt_validate(const char *receipt, const char *request_id, bool raw, PtcRequestType *type)
{
    static const char *const names[] = {"request_id", "type", "status"};
    JsonSpan fields[COUNT(names)];
    char id[80], request_type[40], status[8];
    const char *start = json_space(receipt);
    if (!net_json_fields(start, names, fields, COUNT(names), false) ||
        !net_json_string(fields[0], id, sizeof(id)) || strcmp(id, request_id) != 0 ||
        !net_json_string(fields[1], request_type, sizeof(request_type)) ||
        !net_json_string(fields[2], status, sizeof(status)) ||
        (strcmp(status, "ok") != 0 && strcmp(status, "error") != 0)) return false;
    *type = ptc_request_type_from_string(request_type);
    return ptc_remote_request_allowed_lan_v1(*type) &&
        (!raw || project_value(NULL, (JsonSpan){start, json_value_end(start, 0)}, false, 0));
}

bool ptc_net_hash_rules(PtcStorage *storage, const char *app_root,
    char rules[PTC_NET_RULES_BUFFER_SIZE], size_t *length, char out_hex[65])
{
    char path[320];
    size_t count;
    out_hex[0] = '\0';
    /* One open/read keeps the digest bound to a single atomic file version. */
    if (!net_path(path, app_root, "rules.json") || !storage->vtable->read_range ||
        !storage->vtable->read_range(storage, path, 0, rules, PTC_NET_RULES_BUFFER_SIZE, &count) ||
        count >= PTC_NET_RULES_BUFFER_SIZE) return false;
    rules[count] = '\0';
    if (length) *length = count;
    return ptc_remote_sha256_hex((const uint8_t *)rules, count, out_hex);
}

bool ptc_net_compute_rules_sha256(PtcStorage *storage, const char *app_root, char out_hex[65])
{
    char raw[PTC_NET_RULES_BUFFER_SIZE];
    return ptc_net_hash_rules(storage, app_root, raw, NULL, out_hex);
}

static bool read_activity(PtcStorage *storage, const char *root, PtcNetSnapshotScratch *scratch,
    size_t *records)
{
    char path[320], line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    size_t count, i, used = 0;
    uint64_t offset = 0;
    bool discard = false;
    *records = 0;
    if (!net_path(path, root, "activity/history.jsonl")) return false;
    if (!storage->vtable->exists(storage, path)) return true;
    if (!storage->vtable->read_range) return false;
    do {
        if (!storage->vtable->read_range(storage, path, offset, scratch->chunk, sizeof(scratch->chunk), &count) ||
            count > sizeof(scratch->chunk) || offset + count > PTC_ACTIVITY_HISTORY_FILE_SIZE)
            return false;
        for (i = 0; i < count; ++i) {
            char c = scratch->chunk[i];
            if (c == '\n') {
                line[used] = '\0';
                if (!discard && *json_space(line) == '{') {
                    const char *end = json_value_end(json_space(line), 0);
                    if (end && !*json_space(end) && ptc_activity_history_parse_line(line,
                            &scratch->activity[*records % PTC_NET_ACTIVITY_COUNT])) ++*records;
                }
                used = 0;
                discard = false;
            } else if (!discard && c && used < sizeof(line) - 1u) {
                line[used++] = c;
            } else {
                discard = true;
            }
        }
        offset += count;
    } while (count == sizeof(scratch->chunk));
    return true;
}

static JsonSpan first_forecast(JsonSpan state)
{
    const char *p;
    if (!state.start || *state.start != '{') return (JsonSpan){0};
    p = json_space(state.start + 1);
    while (p < state.end - 1) {
        JsonSpan name, value;
        if (!json_member(p, &name, &value)) break;
        if (json_name_is(name, "forecast") && *value.start == '[') {
            const char *first = json_space(value.start + 1);
            if (*first == '{') return (JsonSpan){first, json_value_end(first, 0)};
            break;
        }
        p = json_space(value.end);
        if (*p == ',') p = json_space(p + 1);
    }
    return (JsonSpan){0};
}

bool ptc_net_build_dashboard_json(PtcStorage *storage, const char *app_root,
    const char *status_receipt, const PtcNetConfig *config, const char *device_id,
    int64_t server_time, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    static const char *const names[] = {"status", "state", "setup", "environment", "recent_events"};
    JsonSpan fields[COUNT(names)], rules, today;
    char path[320], digest[65], status[8], line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    char suffix[256];
    PtcNetJson json = net_json_output(out, size);
    PtcNetJson tail = net_json_output(suffix, sizeof(suffix));
    size_t rules_length, records, i, first, available;
    bool disabled;

    if (!ptc_device_id_valid(device_id) ||
        !net_json_fields(status_receipt, names, fields, COUNT(names), false) ||
        !net_json_string(fields[0], status, sizeof(status)) ||
        !net_path(path, app_root, "flags/disable.flag")) return false;
    disabled = storage->vtable->exists(storage, path);
    if (!ptc_net_hash_rules(storage, app_root, scratch->rules, &rules_length, digest) ||
        memchr(scratch->rules, '\0', rules_length) ||
        !read_activity(storage, app_root, scratch, &records)) return false;
    rules.start = json_space(scratch->rules);
    rules.end = json_value_end(rules.start, 0);
    if (*rules.start != '{' || !rules.end || *json_space(rules.end)) return false;

    net_json_format(&json, "{\"ok\":%s", net_bool(strcmp(status, "ok") == 0));
    for (i = 1; i < COUNT(names); ++i) {
        net_json_format(&json, ",\"%s\":", names[i]);
        if (fields[i].start && *fields[i].start == (i == 4 ? '[' : '{')) {
            if (!project_value(&json, fields[i], false, 0)) goto fail;
        } else net_json_put(&json, i == 4 ? "[]" : "null");
    }
    net_json_format(&json, ",\"rules_sha256\":\"%s\",\"rules_summary\":", digest);
    if (!project_value(&json, rules, true, 0)) goto fail;
    today = first_forecast(fields[1]);
    if (json.ok && today.start) {
        json.data[--json.length] = '\0';
        net_json_put(&json, json.data[json.length - 1] == '{' ? "\"today\":" : ",\"today\":");
        if (!project_value(&json, today, false, 0)) goto fail;
        net_json_put(&json, "}");
    }
    net_json_put(&json, ",\"activity\":[");
    net_json_format(&tail, "],\"disable_flag_present\":%s,\"remote\":{\"protocol_version\":1,"
        "\"device_id\":\"%s\",\"lan_port\":%u,\"key_epoch\":%" PRIu32 ",\"server_time\":%" PRId64 "}}",
        net_bool(disabled), device_id, (unsigned)config->lan_port, config->key_epoch, server_time);
    if (!json.ok || !tail.ok || tail.length >= size - json.length) goto fail;
    available = size - json.length - tail.length - 1u;
    /* Reserve the suffix and keep the newest contiguous set of whole rows. */
    first = records;
    while (first && records - first < PTC_NET_ACTIVITY_COUNT) {
        size_t length;
        if (!ptc_activity_history_format_line(line, sizeof(line),
                &scratch->activity[(first - 1u) % PTC_NET_ACTIVITY_COUNT])) goto fail;
        length = strlen(line) + (first != records);
        if (length > available) break;
        available -= length;
        --first;
    }
    for (i = first; i < records; ++i) {
        if (!ptc_activity_history_format_line(line, sizeof(line), &scratch->activity[i % PTC_NET_ACTIVITY_COUNT]))
            goto fail;
        if (i != first) net_json_put(&json, ",");
        net_json_put(&json, line);
    }
    net_json_text(&json, suffix, tail.length);
    return json.ok;

fail:
    if (size) *out = '\0';
    return false;
}
