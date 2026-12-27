#include "snapshot_reader.h"

#include <inttypes.h>

#include "net_json.h"
#include "../common/protocol/redemption_history.h"
#include "../common/protocol/remote_auth.h"
#include "../common/rules/holiday_calendar.h"
#include "../common/time/ptc_time.h"
#include "../common/token/passcode.h"
#include "../platform/calendar_store.h"
#include "../third_party/cjson/cJSON.h"
#include <stdlib.h>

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

static bool read_days(PtcStorage *storage, const char *root, const char *file, size_t max_rows,
    uint16_t today, PtcNetSnapshotScratch *scratch)
{
    char path[320], line[PTC_DAILY_SUMMARY_LINE_SIZE];
    size_t offset = 0, used = 0, count, rows = 0;
    if (!net_path(path, root, file)) return false;
    if (!storage->vtable->exists(storage, path)) return true;
    do {
        if (!storage->vtable->read_range(storage, path, offset, scratch->chunk, sizeof(scratch->chunk), &count) ||
            count > sizeof(scratch->chunk) || offset + count > max_rows * sizeof(line)) return false;
        for (size_t i = 0; i < count; ++i) {
            char c = scratch->chunk[i];
            if (c != '\n') {
                if (!c || used >= sizeof(line) - 1u) return false;
                line[used++] = c;
                continue;
            }
            if (!used) continue;
            PtcDailySummaryRecord sample;
            line[used] = '\0';
            used = 0;
            if (++rows > max_rows || !ptc_daily_summary_parse_line(line, &sample)) return false;
            if (sample.day_index > today || today - sample.day_index >= 30) continue;
            PtcDailySummaryRecord *day = &scratch->workspace.days[sample.direct_source][today - sample.day_index];
            if (!day->captured_at && !day->observed_at) *day = sample;
            else ptc_daily_summary_merge(day, &sample);
        }
        offset += count;
    } while (count == sizeof(scratch->chunk));
    return used == 0;
}

/* Rules have already been serialized. Reuse their scratch space and publish only
   daily minute counts, keeping observed usage and legacy estimates independent. */
static void append_usage(PtcNetJson *json, PtcStorage *storage, const char *root,
    PtcNetSnapshotScratch *scratch, uint16_t today, size_t reserved)
{
    if (!today || !json->ok || json->capacity - json->length <= reserved + 384u) return;
    memset(scratch->workspace.days, 0, sizeof(scratch->workspace.days));
    if (!read_days(storage, root, "stats/daily-summaries.jsonl", PTC_DAILY_SUMMARY_MAX_RECORDS, today, scratch) ||
        !read_days(storage, root, "stats/daily-summaries-current.jsonl", 2u, today, scratch)) return;
    net_json_put(json, ",\"usage_days\":{\"estimate\":[");
    for (unsigned source = 0; source < 2; ++source) {
        if (source) net_json_put(json, "],\"direct\":[");
        for (int age = 29; age >= 0; --age) {
            const PtcDailySummaryRecord *day = &scratch->workspace.days[source][age];
            if (age != 29) net_json_put(json, ",");
            if (day->consumed_available) net_json_format(json, "%u", (unsigned)day->consumed_minutes);
            else net_json_put(json, "null");
        }
    }
    net_json_put(json, "]}");
}

static JsonSpan first_forecast(JsonSpan state, uint16_t *day)
{
    const char *p;
    JsonSpan forecast = {0};
    if (!state.start || *state.start != '{') return (JsonSpan){0};
    p = json_space(state.start + 1);
    while (p < state.end - 1) {
        JsonSpan name, value;
        if (!json_member(p, &name, &value)) break;
        if (json_name_is(name, "forecast") && *value.start == '[') {
            const char *first = json_space(value.start + 1);
            if (*first == '{') forecast = (JsonSpan){first, json_value_end(first, 0)};
        } else if (json_name_is(name, "day_index")) {
            uint64_t index;
            if (json_uint64(value, &index) && index <= UINT16_MAX) *day = (uint16_t)index;
        }
        p = json_space(value.end);
        if (*p == ',') p = json_space(p + 1);
    }
    return forecast;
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
    uint16_t day = 0;

    if (!ptc_device_id_valid(device_id) ||
        !net_json_fields(status_receipt, names, fields, COUNT(names), false) ||
        !net_json_string(fields[0], status, sizeof(status)) ||
        !net_path(path, app_root, "flags/disable.flag")) return false;
    disabled = storage->vtable->exists(storage, path);
    if (!ptc_net_hash_rules(storage, app_root, scratch->workspace.rules, &rules_length, digest) ||
        memchr(scratch->workspace.rules, '\0', rules_length) ||
        !read_activity(storage, app_root, scratch, &records)) return false;
    rules.start = json_space(scratch->workspace.rules);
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
    today = first_forecast(fields[1], &day);
    if (json.ok && today.start) {
        json.data[--json.length] = '\0';
        net_json_put(&json, json.data[json.length - 1] == '{' ? "\"today\":" : ",\"today\":");
        if (!project_value(&json, today, false, 0)) goto fail;
        net_json_put(&json, "}");
    }
    net_json_format(&tail, "],\"disable_flag_present\":%s,\"remote\":{\"protocol_version\":1,"
        "\"device_id\":\"%s\",\"lan_port\":%u,\"key_epoch\":%" PRIu32 ",\"server_time\":%" PRId64 "}}",
        net_bool(disabled), device_id, (unsigned)config->lan_port, config->key_epoch, server_time);
    append_usage(&json, storage, app_root, scratch, day, tail.length + sizeof(",\"activity\":["));
    net_json_put(&json, ",\"activity\":[");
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

static bool read_timeline_file(PtcStorage *storage, const char *root, const char *file,
    size_t max_rows, uint16_t today, PtcNetSnapshotScratch *scratch)
{
    char path[320], line[PTC_USAGE_TIMELINE_LINE_SIZE];
    size_t offset = 0, used = 0, count, rows = 0;
    if (!net_path(path, root, file)) return false;
    if (!storage->vtable->exists(storage, path)) return true;
    if (!storage->vtable->read_range) return false;
    do {
        if (!storage->vtable->read_range(storage, path, offset, scratch->chunk, sizeof(scratch->chunk), &count) ||
            count > sizeof(scratch->chunk) || offset + count > max_rows * sizeof(line)) return false;
        for (size_t i = 0; i < count; ++i) {
            char c = scratch->chunk[i];
            if (c != '\n') {
                if (!c || used >= sizeof(line) - 1u) return false;
                line[used++] = c;
                continue;
            }
            if (!used) continue;
            PtcUsageTimelineDay sample;
            line[used] = '\0';
            used = 0;
            if (++rows > max_rows) return false;
            if (!ptc_usage_timeline_parse_line(line, &sample)) continue;
            if (sample.day_index > today || (unsigned int)(today - sample.day_index) >= PTC_USAGE_TIMELINE_MAX_DAYS) continue;
            PtcUsageTimelineDay *slot = &scratch->workspace.timeline[today - sample.day_index];
            if (slot->day_index == 0 && slot->updated_at == 0) *slot = sample;
            else ptc_usage_timeline_merge(slot, &sample);
        }
        offset += count;
    } while (count == sizeof(scratch->chunk));
    if (used > 0) {
        PtcUsageTimelineDay sample;
        line[used] = '\0';
        if (rows < max_rows && ptc_usage_timeline_parse_line(line, &sample) &&
            sample.day_index <= today && (unsigned int)(today - sample.day_index) < PTC_USAGE_TIMELINE_MAX_DAYS) {
            PtcUsageTimelineDay *slot = &scratch->workspace.timeline[today - sample.day_index];
            if (slot->day_index == 0 && slot->updated_at == 0) *slot = sample;
            else ptc_usage_timeline_merge(slot, &sample);
        }
    }
    return true;
}

bool ptc_net_build_usage_timeline_json(PtcStorage *storage, const char *app_root,
    uint16_t today, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    PtcNetJson json = net_json_output(out, size);
    char entry[PTC_USAGE_TIMELINE_LINE_SIZE];
    bool first_day = true;
    if (!storage || !app_root || !scratch || !out || size < 128u) return false;
    memset(scratch->workspace.timeline, 0, sizeof(scratch->workspace.timeline));
    if (today > 0) {
        if (!read_timeline_file(storage, app_root, "stats/daily-timeline.jsonl",
                PTC_USAGE_TIMELINE_MAX_DAYS, today, scratch) ||
            !read_timeline_file(storage, app_root, "stats/daily-timeline-current.jsonl",
                2u, today, scratch)) {
            if (size) *out = '\0';
            return false;
        }
    }
    net_json_format(&json, "{\"ok\":true,\"today\":%u,\"slot_minutes\":%u,\"days\":[",
        (unsigned)today, (unsigned)PTC_USAGE_TIMELINE_SLOT_MINUTES);
    for (size_t age = 0; age < PTC_USAGE_TIMELINE_MAX_DAYS && today > 0; ++age) {
        const PtcUsageTimelineDay *day = &scratch->workspace.timeline[age];
        PtcNetJson row;
        bool first_slot = true;
        if (day->day_index == 0 && day->updated_at == 0) continue;
        row = net_json_output(entry, sizeof(entry));
        net_json_format(&row, "%s{\"day_index\":%u,\"total_s\":%" PRIu32 ",\"unattributed_s\":%" PRIu32 ",\"slots\":[",
            first_day ? "" : ",", (unsigned)day->day_index, day->total_seconds, day->unattributed_seconds);
        for (size_t s = 0; s < PTC_USAGE_TIMELINE_SLOTS; ++s) {
            if (day->slot_seconds[s] == 0) continue;
            net_json_format(&row, "%s[%u,%u]", first_slot ? "" : ",", (unsigned)s, (unsigned)day->slot_seconds[s]);
            first_slot = false;
        }
        net_json_put(&row, "]}");
        if (!row.ok || json.length + row.length + 3u >= json.capacity) break;
        net_json_text(&json, entry, row.length);
        first_day = false;
    }
    net_json_put(&json, "]}");
    return json.ok;
}

static void net_json_escaped_string(PtcNetJson *out, const char *text)
{
    static const char hex[] = "0123456789abcdef";
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    net_json_put(out, "\"");
    while (*p && out->ok) {
        unsigned char c = *p++;
        if (c == '"' || c == '\\') {
            char esc[2] = {'\\', (char)c};
            net_json_text(out, esc, 2u);
        } else if (c < 0x20u) {
            char esc[6] = {'\\', 'u', '0', '0', hex[(c >> 4) & 0x0fu], hex[c & 0x0fu]};
            net_json_text(out, esc, 6u);
        } else {
            char ch = (char)c;
            net_json_text(out, &ch, 1u);
        }
    }
    net_json_put(out, "\"");
}

bool ptc_net_build_passcodes_json(PtcStorage *storage, const char *app_root,
    uint16_t today, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    char path[320];
    char line[PTC_PASSCODE_LEDGER_LINE_SIZE];
    PtcDailyPasscodeStore store;
    uint8_t used_count[PTC_PASSCODE_MAX_COUNT] = {0};
    PtcNetJson json = net_json_output(out, size);
    if (!storage || !app_root || !scratch || !out || size < 64u) return false;
    ptc_passcode_store_init(&store);
    if (!net_path(path, app_root, "passcodes.json")) return false;
    if (storage->vtable->exists(storage, path)) {
        if (storage->vtable->read_range) {
            size_t count = 0;
            if (!storage->vtable->read_range(storage, path, 0, scratch->chunk, sizeof(scratch->chunk), &count) ||
                count >= sizeof(scratch->chunk)) return false;
            scratch->chunk[count] = '\0';
        } else if (!storage->vtable->read_text(storage, path, scratch->chunk, sizeof(scratch->chunk))) {
            return false;
        }
        if (!ptc_passcode_store_parse(scratch->chunk, &store)) return false;
    }
    if (today > 0 && store.count > 0 && net_path(path, app_root, "ledger/used_passcodes.jsonl") &&
        storage->vtable->exists(storage, path)) {
        if (storage->vtable->read_range) {
            size_t offset = 0, used = 0, count = 0;
            bool discard = false;
            do {
                if (!storage->vtable->read_range(storage, path, offset, scratch->chunk, sizeof(scratch->chunk), &count) ||
                    count > sizeof(scratch->chunk) || offset + count > PTC_PASSCODE_LEDGER_MAX_BYTES) return false;
                for (size_t i = 0; i < count; ++i) {
                    char c = scratch->chunk[i];
                    if (c == '\n') {
                        line[used] = '\0';
                        if (!discard && used > 0) {
                            PtcPasscodeUsageRecord rec;
                            if (ptc_passcode_usage_parse_line(line, &rec)) {
                                int idx = ptc_passcode_store_find_by_id(&store, rec.passcode_id);
                                if (idx >= 0 && (size_t)idx < PTC_PASSCODE_MAX_COUNT &&
                                    ptc_passcode_same_period(&store.items[idx], rec.day_index, today) &&
                                    used_count[idx] < 255u) {
                                    ++used_count[idx];
                                }
                            }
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
            if (!discard && used > 0) {
                PtcPasscodeUsageRecord rec;
                line[used] = '\0';
                if (ptc_passcode_usage_parse_line(line, &rec)) {
                    int idx = ptc_passcode_store_find_by_id(&store, rec.passcode_id);
                    if (idx >= 0 && (size_t)idx < PTC_PASSCODE_MAX_COUNT &&
                        ptc_passcode_same_period(&store.items[idx], rec.day_index, today) &&
                        used_count[idx] < 255u) {
                        ++used_count[idx];
                    }
                }
            }
        }
    }
    net_json_format(&json, "{\"ok\":true,\"today\":%u,\"max_count\":%u,\"passcodes\":[",
        (unsigned)today, (unsigned)PTC_PASSCODE_MAX_COUNT);
    for (size_t i = 0; i < store.count && json.ok; ++i) {
        const PtcDailyPasscode *item = &store.items[i];
        uint8_t limit = item->max_uses == 0u ? 1u : item->max_uses;
        bool day_allowed = today > 0 ? ptc_passcode_matches_day_filter(item, today) : true;
        if (i > 0) net_json_put(&json, ",");
        net_json_format(&json, "{\"id\":%" PRIu32 ",\"label\":", item->id);
        net_json_escaped_string(&json, item->label);
        net_json_format(&json,
            ",\"code\":\"%s\",\"minutes\":%u,\"enabled\":%s,\"start_day_index\":%u,"
            "\"end_day_index\":%u,\"created_at\":%" PRId64 ",\"period\":\"%s\","
            "\"interval_days\":%u,\"max_uses\":%u,\"day_filter\":\"%s\","
            "\"used_count\":%u,\"day_allowed\":%s,\"used_today\":%s}",
            item->code, (unsigned)item->minutes, net_bool(item->enabled),
            (unsigned)item->start_day_index, (unsigned)item->end_day_index,
            item->created_at,
            ptc_passcode_period_to_string(item->period_kind),
            (unsigned)(item->period_kind == PTC_PASSCODE_PERIOD_INTERVAL ? item->interval_days : 1u),
            (unsigned)limit,
            ptc_passcode_day_filter_to_string(item->day_filter),
            (unsigned)used_count[i],
            net_bool(day_allowed),
            net_bool(used_count[i] >= limit));
    }
    net_json_put(&json, "]}");
    return json.ok;
}

static uint16_t read_config_max_add_minutes(PtcStorage *storage, const char *app_root)
{
    char path[320];
    char *text;
    cJSON *root;
    const cJSON *max_item;
    uint16_t result = 240u;
    if (!net_path(path, app_root, "config.json") || !storage->vtable->exists(storage, path)) return result;
    text = (char *)calloc(4096u, 1u);
    if (!text) return result;
    if (storage->vtable->read_text(storage, path, text, 4096u)) {
        root = cJSON_Parse(text);
        if (cJSON_IsObject(root)) {
            max_item = cJSON_GetObjectItemCaseSensitive(root, "max_add_minutes");
            if (cJSON_IsNumber(max_item) && max_item->valueint >= 1 && max_item->valueint <= 240) {
                result = (uint16_t)max_item->valueint;
            }
        }
        cJSON_Delete(root);
    }
    free(text);
    return result;
}

static uint16_t read_issued_today_count(PtcStorage *storage, const char *app_root, uint16_t today)
{
    enum { ISSUED_MAX_BYTES = 16384u };
    char path[320];
    char day_key[16];
    char *text;
    cJSON *root;
    uint16_t count = 0u;
    if (today == 0u || !net_path(path, app_root, "issued_nonces.json") ||
        !storage->vtable->exists(storage, path)) {
        return 0u;
    }
    text = (char *)calloc(ISSUED_MAX_BYTES, 1u);
    if (!text) return 0u;
    if (storage->vtable->read_text(storage, path, text, ISSUED_MAX_BYTES)) {
        root = cJSON_Parse(text);
        if (cJSON_IsObject(root)) {
            const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "version");
            const cJSON *days = cJSON_GetObjectItemCaseSensitive(root, "days");
            if (cJSON_IsNumber(version) && version->valueint == 2 && cJSON_IsObject(days)) {
                const cJSON *arr;
                snprintf(day_key, sizeof(day_key), "%u", (unsigned int)today);
                arr = cJSON_GetObjectItemCaseSensitive(days, day_key);
                if (cJSON_IsArray(arr)) {
                    int n = cJSON_GetArraySize(arr);
                    if (n > 0) count = n > 512 ? 512u : (uint16_t)n;
                }
            } else {
                const cJSON *stored_day = cJSON_GetObjectItemCaseSensitive(root, "day_index");
                const cJSON *nonces = cJSON_GetObjectItemCaseSensitive(root, "nonces");
                if (cJSON_IsNumber(stored_day) && stored_day->valueint == (int)today &&
                    cJSON_IsArray(nonces)) {
                    int n = cJSON_GetArraySize(nonces);
                    if (n > 0) count = n > 512 ? 512u : (uint16_t)n;
                }
            }
        }
        cJSON_Delete(root);
    }
    free(text);
    return count;
}

bool ptc_net_build_redemptions_json(PtcStorage *storage, const char *app_root,
    uint16_t today, unsigned limit, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    char path[320];
    char line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
    char row_buf[320];
    PtcRedemptionHistoryRecord *ring = NULL;
    size_t total = 0u;
    size_t keep = 0u;
    uint16_t max_add_minutes;
    uint16_t issued_today;
    PtcNetJson json = net_json_output(out, size);
    bool ok = false;

    if (!storage || !app_root || !scratch || !out || size < 128u || limit < 1u || limit > 100u) return false;
    ring = (PtcRedemptionHistoryRecord *)calloc(limit, sizeof(*ring));
    if (!ring) return false;

    if (!net_path(path, app_root, "ledger/redemption-history.jsonl")) goto cleanup;
    if (storage->vtable->exists(storage, path) && storage->vtable->read_range) {
        size_t offset = 0u, used = 0u, count = 0u;
        bool discard = false;
        do {
            if (!storage->vtable->read_range(storage, path, offset, scratch->chunk,
                    sizeof(scratch->chunk), &count) ||
                count > sizeof(scratch->chunk) ||
                offset + count > PTC_REDEMPTION_HISTORY_FILE_SIZE) {
                goto cleanup;
            }
            for (size_t i = 0u; i < count; ++i) {
                char c = scratch->chunk[i];
                if (c == '\n') {
                    line[used] = '\0';
                    if (!discard && used > 0u) {
                        PtcRedemptionHistoryRecord rec;
                        if (ptc_redemption_history_parse_line(line, &rec)) {
                            ring[total % limit] = rec;
                            ++total;
                        }
                    }
                    used = 0u;
                    discard = false;
                } else if (!discard && c && used < sizeof(line) - 1u) {
                    line[used++] = c;
                } else {
                    discard = true;
                }
            }
            offset += count;
        } while (count == sizeof(scratch->chunk));
        if (!discard && used > 0u) {
            PtcRedemptionHistoryRecord rec;
            line[used] = '\0';
            if (ptc_redemption_history_parse_line(line, &rec)) {
                ring[total % limit] = rec;
                ++total;
            }
        }
    }

    max_add_minutes = read_config_max_add_minutes(storage, app_root);
    issued_today = read_issued_today_count(storage, app_root, today);
    keep = total < limit ? total : limit;

    net_json_format(&json,
        "{\"ok\":true,\"today\":%u,\"max_add_minutes\":%u,\"issued_today_count\":%u,"
        "\"max_daily_nonces\":512,\"total_count\":%u,\"redemptions\":[",
        (unsigned)today, (unsigned)max_add_minutes, (unsigned)issued_today, (unsigned)total);
    for (size_t idx = 0u; idx < keep && json.ok; ++idx) {
        size_t pos = (total - 1u - idx) % limit;
        const PtcRedemptionHistoryRecord *rec = &ring[pos];
        PtcNetJson row = net_json_output(row_buf, sizeof(row_buf));
        net_json_format(&row,
            "%s{\"redeemed_at\":%" PRId64 ",\"day_index\":%u,\"token_version\":%u,"
            "\"grant_minutes\":%u,\"effective_add_minutes\":%u,"
            "\"remaining_after_available\":%s,\"remaining_after_minutes\":%" PRId64
            ",\"passcode_id\":%" PRIu32 ",\"passcode_label\":",
            idx == 0u ? "" : ",",
            rec->redeemed_at, (unsigned)rec->day_index, rec->token_version,
            (unsigned)rec->grant_minutes, (unsigned)rec->effective_add_minutes,
            net_bool(rec->remaining_after_available), rec->remaining_after_minutes,
            rec->passcode_id);
        net_json_escaped_string(&row, rec->passcode_label);
        net_json_put(&row, "}");
        if (!row.ok || json.length + row.length + 3u >= json.capacity) break;
        net_json_text(&json, row_buf, row.length);
    }
    net_json_put(&json, "]}");
    ok = json.ok;

cleanup:
    free(ring);
    if (!ok && size) out[0] = '\0';
    return ok;
}

static bool scan_activity_file(PtcStorage *storage, const char *path, PtcNetSnapshotScratch *scratch,
    size_t start_idx, size_t end_idx, PtcActivityHistoryRecord *records_out, size_t *total_out)
{
    char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    size_t offset = 0u, used = 0u, count = 0u, total = 0u;
    bool discard = false;
    do {
        if (!storage->vtable->read_range(storage, path, offset, scratch->chunk,
                sizeof(scratch->chunk), &count) ||
            count > sizeof(scratch->chunk) ||
            offset + count > PTC_ACTIVITY_HISTORY_FILE_SIZE) {
            return false;
        }
        for (size_t i = 0u; i < count; ++i) {
            char c = scratch->chunk[i];
            if (c == '\n') {
                line[used] = '\0';
                if (!discard && *json_space(line) == '{') {
                    const char *end = json_value_end(json_space(line), 0);
                    PtcActivityHistoryRecord rec;
                    if (end && !*json_space(end) && ptc_activity_history_parse_line(line, &rec)) {
                        if (records_out && total >= start_idx && total < end_idx) {
                            records_out[total - start_idx] = rec;
                        }
                        ++total;
                    }
                }
                used = 0u;
                discard = false;
            } else if (!discard && c && used < sizeof(line) - 1u) {
                line[used++] = c;
            } else {
                discard = true;
            }
        }
        offset += count;
    } while (count == sizeof(scratch->chunk));
    if (total_out) *total_out = total;
    return true;
}

bool ptc_net_build_activity_json(PtcStorage *storage, const char *app_root,
    unsigned limit, unsigned offset, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    char path[320];
    char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    size_t total = 0u;
    size_t take = 0u;
    size_t emitted = 0u;
    PtcActivityHistoryRecord *rows = NULL;
    char *arr_buf = NULL;
    PtcNetJson arr_json;
    PtcNetJson json = net_json_output(out, size);
    bool ok = false;

    if (!storage || !app_root || !scratch || !out || size < 128u ||
        limit < 1u || limit > 100u || offset > 500u) {
        return false;
    }
    if (!net_path(path, app_root, "activity/history.jsonl")) return false;
    if (storage->vtable->exists(storage, path)) {
        if (!storage->vtable->read_range ||
            !scan_activity_file(storage, path, scratch, 0u, 0u, NULL, &total)) {
            goto cleanup;
        }
    }
    if (offset < total) {
        size_t remaining = total - offset;
        size_t start_idx;
        take = remaining < limit ? remaining : limit;
        start_idx = total - offset - take;
        rows = (PtcActivityHistoryRecord *)calloc(take, sizeof(*rows));
        arr_buf = (char *)calloc(size, 1u);
        if (!rows || !arr_buf) goto cleanup;
        if (!scan_activity_file(storage, path, scratch, start_idx, start_idx + take, rows, NULL)) {
            goto cleanup;
        }
        arr_json = net_json_output(arr_buf, size - 128u);
        for (size_t i = 0u; i < take; ++i) {
            size_t pos = take - 1u - i;
            size_t len;
            if (!ptc_activity_history_format_line(line, sizeof(line), &rows[pos])) goto cleanup;
            len = strlen(line) + (emitted > 0u ? 1u : 0u);
            if (arr_json.length + len + 4u >= arr_json.capacity) break;
            if (emitted > 0u) net_json_put(&arr_json, ",");
            net_json_put(&arr_json, line);
            ++emitted;
        }
    }
    net_json_format(&json,
        "{\"ok\":true,\"total_count\":%u,\"offset\":%u,\"limit\":%u,\"has_more\":%s,\"activity\":[",
        (unsigned)total, offset, limit, net_bool(offset + emitted < total));
    if (arr_buf && emitted > 0u) net_json_text(&json, arr_buf, strlen(arr_buf));
    net_json_put(&json, "]}");
    ok = json.ok;

cleanup:
    free(rows);
    free(arr_buf);
    if (!ok && size) out[0] = '\0';
    return ok;
}

static bool has_year_in_list(const uint16_t *years, size_t count, uint16_t year)
{
    for (size_t i = 0u; i < count; ++i) {
        if (years[i] == year) return true;
    }
    return false;
}

static void add_sorted_year(uint16_t *years, size_t *count, size_t max_count, uint16_t year)
{
    size_t i;
    if (!year || *count >= max_count || has_year_in_list(years, *count, year)) return;
    years[(*count)++] = year;
    for (i = *count - 1u; i > 0u && years[i - 1u] > years[i]; --i) {
        uint16_t tmp = years[i - 1u];
        years[i - 1u] = years[i];
        years[i] = tmp;
    }
}

static void append_imported_year_json(PtcNetJson *json, const PtcImportedCalendarYear *cal, uint16_t year)
{
    uint16_t jan1 = 0u;
    bool first = true;
    net_json_format(json, "{\"year\":%u,\"covered\":true,\"holidays\":[", (unsigned)year);
    for (uint16_t i = 0u; i < cal->group_count && json->ok; ++i) {
        const PtcCalendarHolidayGroup *g = &cal->groups[i];
        if (i > 0u) net_json_put(json, ",");
        net_json_put(json, "{\"name\":");
        net_json_escaped_string(json, g->name);
        net_json_format(json, ",\"start_day\":%u,\"end_day\":%u}",
            (unsigned)g->first_day_index, (unsigned)g->last_day_index);
    }
    net_json_put(json, "],\"makeup_workdays\":[");
    if (ptc_day_index_from_date(year, 1u, 1u, &jan1)) {
        uint16_t total_days = ((year % 4u == 0u && year % 100u != 0u) || (year % 400u == 0u)) ? 366u : 365u;
        for (uint16_t off = 0u; off < total_days && json->ok; ++off) {
            if (cal->days[off] == PTC_CALENDAR_DAY_MAKEUP_WORKDAY) {
                net_json_format(json, "%s%u", first ? "" : ",", (unsigned)(jan1 + off));
                first = false;
            }
        }
    }
    net_json_put(json, "]}");
}

bool ptc_net_build_calendars_json(PtcStorage *storage, const char *app_root,
    uint16_t today, uint16_t requested_year, PtcNetSnapshotScratch *scratch, char *out, size_t size)
{
    PtcCalendarIndex *catalog = NULL;
    PtcCalendarIndex *active = NULL;
    PtcImportedCalendarYear *year_buf = NULL;
    PtcCalendarRuntime *runtime = NULL;
    char catalog_sha[65] = "";
    char active_id[PTC_CALENDAR_REGION_ID_SIZE] = "builtin-cn";
    bool active_builtin = true;
    uint16_t today_year = 2026u;
    uint8_t m = 1u, d = 1u;
    uint16_t target_years[2] = {0u, 0u};
    size_t target_count = 0u;
    PtcNetJson json = net_json_output(out, size);
    bool ok = false;
    const PtcHolidayCalendarInfo *info = ptc_holiday_calendar_info();
    char catalog_path[320], active_path[320];

    (void)scratch;
    if (!storage || !app_root || !out || size < 256u) return false;
    catalog = (PtcCalendarIndex *)calloc(1u, sizeof(*catalog));
    active = (PtcCalendarIndex *)calloc(1u, sizeof(*active));
    year_buf = (PtcImportedCalendarYear *)calloc(1u, sizeof(*year_buf));
    if (!catalog || !active || !year_buf) goto cleanup;

    if (!net_path(catalog_path, app_root, "calendars/catalog.json") ||
        !net_path(active_path, app_root, "calendars/active.json")) {
        goto cleanup;
    }
    if (storage->vtable->exists(storage, catalog_path)) {
        if (!ptc_calendar_index_load(storage, app_root, false, catalog, catalog_sha)) {
            catalog->count = 0u;
            catalog_sha[0] = '\0';
        }
    }
    if (storage->vtable->exists(storage, active_path)) {
        if (ptc_calendar_index_load(storage, app_root, true, active, NULL) && active->option_id[0]) {
            snprintf(active_id, sizeof(active_id), "%s", active->option_id);
            active_builtin = strcmp(active_id, "builtin-cn") == 0;
        }
    }
    if (today > 0u) (void)ptc_date_from_day_index(today, &today_year, &m, &d);
    if (requested_year >= 2020u && requested_year <= PTC_CALENDAR_PUBLISHED_MAX_YEAR) {
        target_years[target_count++] = requested_year;
    } else {
        target_years[target_count++] = today_year;
        if (today_year < PTC_CALENDAR_PUBLISHED_MAX_YEAR) {
            target_years[target_count++] = (uint16_t)(today_year + 1u);
        }
    }

    net_json_format(&json,
        "{\"ok\":true,\"today\":%u,\"active_option_id\":", (unsigned)today);
    net_json_escaped_string(&json, active_id);
    net_json_format(&json, ",\"active_source\":\"%s\",\"catalog_sha256\":\"%s\",\"options\":[",
        active_builtin ? "builtin" : "user_import", catalog_sha);

    /* Builtin option first */
    {
        uint16_t builtin_years[16];
        size_t builtin_count = 0u;
        for (uint16_t y = info->first_year; y <= info->last_year; ++y) {
            add_sorted_year(builtin_years, &builtin_count, 16u, y);
        }
        for (size_t i = 0u; i < target_count; ++i) {
            uint16_t y = target_years[i];
            if ((y < info->first_year || y > info->last_year) &&
                ptc_calendar_published_load(storage, app_root, y, year_buf)) {
                add_sorted_year(builtin_years, &builtin_count, 16u, y);
            }
        }
        net_json_put(&json, "{\"option_id\":\"builtin-cn\",\"name\":\"中国大陆（内置）\",\"source\":\"builtin\",\"years\":[");
        for (size_t i = 0u; i < builtin_count && json.ok; ++i) {
            net_json_format(&json, "%s%u", i == 0u ? "" : ",", (unsigned)builtin_years[i]);
        }
        net_json_put(&json, "]}");
    }

    /* Imported region options grouped by region_id */
    for (size_t i = 0u; i < catalog->count && json.ok; ++i) {
        const PtcCalendarIndexEntry *entry = &catalog->entries[i];
        bool seen = false;
        uint16_t region_years[32];
        size_t region_count = 0u;
        for (size_t p = 0u; p < i; ++p) {
            if (strcmp(catalog->entries[p].region_id, entry->region_id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) continue;
        for (size_t j = i; j < catalog->count; ++j) {
            if (strcmp(catalog->entries[j].region_id, entry->region_id) == 0) {
                add_sorted_year(region_years, &region_count, 32u, catalog->entries[j].year);
            }
        }
        net_json_put(&json, ",{\"option_id\":");
        net_json_escaped_string(&json, entry->region_id);
        net_json_put(&json, ",\"name\":");
        net_json_escaped_string(&json, entry->region_name);
        net_json_put(&json, ",\"source\":\"user_import\",\"years\":[");
        for (size_t k = 0u; k < region_count && json.ok; ++k) {
            net_json_format(&json, "%s%u", k == 0u ? "" : ",", (unsigned)region_years[k]);
        }
        net_json_put(&json, "]}");
    }

    net_json_put(&json, "],\"years\":[");
    for (size_t ti = 0u; ti < target_count && json.ok; ++ti) {
        uint16_t y = target_years[ti];
        if (ti > 0u) net_json_put(&json, ",");
        if (active_builtin) {
            size_t arr_count = ptc_holiday_calendar_arrangement_count(y);
            if (arr_count > 0u) {
                uint16_t jan1 = 0u;
                bool first = true;
                net_json_format(&json, "{\"year\":%u,\"covered\":true,\"holidays\":[", (unsigned)y);
                for (size_t ai = 0u; ai < arr_count && json.ok; ++ai) {
                    const PtcHolidayArrangement *arr = ptc_holiday_calendar_arrangement(y, ai);
                    uint16_t s_day = 0u, e_day = 0u;
                    if (!arr || !ptc_day_index_from_date(y, arr->start_month, arr->start_day, &s_day) ||
                        !ptc_day_index_from_date(y, arr->end_month, arr->end_day, &e_day)) continue;
                    net_json_format(&json, "%s{\"name\":", first ? "" : ",");
                    net_json_escaped_string(&json, arr->display_name);
                    net_json_format(&json, ",\"start_day\":%u,\"end_day\":%u}",
                        (unsigned)s_day, (unsigned)e_day);
                    first = false;
                }
                net_json_put(&json, "],\"makeup_workdays\":[");
                first = true;
                if (ptc_day_index_from_date(y, 1u, 1u, &jan1)) {
                    uint16_t total_days = ((y % 4u == 0u && y % 100u != 0u) || (y % 400u == 0u)) ? 366u : 365u;
                    for (uint16_t off = 0u; off < total_days && json.ok; ++off) {
                        bool covered = false;
                        if (ptc_holiday_calendar_classify((uint16_t)(jan1 + off), &covered) ==
                            PTC_CALENDAR_DAY_MAKEUP_WORKDAY && covered) {
                            net_json_format(&json, "%s%u", first ? "" : ",", (unsigned)(jan1 + off));
                            first = false;
                        }
                    }
                }
                net_json_put(&json, "]}");
            } else if (ptc_calendar_published_load(storage, app_root, y, year_buf)) {
                append_imported_year_json(&json, year_buf, y);
            } else {
                net_json_format(&json, "{\"year\":%u,\"covered\":false,\"holidays\":[],\"makeup_workdays\":[]}", (unsigned)y);
            }
        } else {
            bool has_entry = false;
            for (size_t ei = 0u; ei < active->count; ++ei) {
                if (active->entries[ei].year == y) { has_entry = true; break; }
            }
            if (has_entry) {
                uint16_t jan1 = 0u;
                bool matched = false;
                if (!runtime) runtime = (PtcCalendarRuntime *)calloc(1u, sizeof(*runtime));
                if (runtime && ptc_day_index_from_date(y, 1u, 1u, &jan1) &&
                    ptc_calendar_runtime_from_selection(storage, app_root, active, jan1, runtime)) {
                    for (size_t ri = 0u; ri < runtime->set.count; ++ri) {
                        if (runtime->set.years[ri] && runtime->set.years[ri]->year == y) {
                            append_imported_year_json(&json, runtime->set.years[ri], y);
                            matched = true;
                            break;
                        }
                    }
                }
                if (!matched) {
                    net_json_format(&json, "{\"year\":%u,\"covered\":false,\"holidays\":[],\"makeup_workdays\":[]}", (unsigned)y);
                }
            } else {
                net_json_format(&json, "{\"year\":%u,\"covered\":false,\"holidays\":[],\"makeup_workdays\":[]}", (unsigned)y);
            }
        }
    }
    net_json_put(&json, "]}");
    ok = json.ok;

cleanup:
    free(runtime);
    free(year_buf);
    free(active);
    free(catalog);
    if (!ok && size) out[0] = '\0';
    return ok;
}
