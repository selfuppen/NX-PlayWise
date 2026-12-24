#include "passcode.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../time/ptc_time.h"
#include "../../third_party/cjson/cJSON.h"

void ptc_passcode_init_defaults(PtcDailyPasscode *item)
{
    if (!item) return;
    item->period_kind = PTC_PASSCODE_PERIOD_DAILY;
    item->interval_days = 1u;
    item->max_uses = 1u;
    item->day_filter = PTC_PASSCODE_DAYS_ANY;
}

bool ptc_passcode_period_from_string(const char *text, uint8_t *out)
{
    if (!text || !out) return false;
    if (strcmp(text, "daily") == 0) { *out = PTC_PASSCODE_PERIOD_DAILY; return true; }
    if (strcmp(text, "weekly") == 0) { *out = PTC_PASSCODE_PERIOD_WEEKLY; return true; }
    if (strcmp(text, "monthly") == 0) { *out = PTC_PASSCODE_PERIOD_MONTHLY; return true; }
    if (strcmp(text, "interval") == 0) { *out = PTC_PASSCODE_PERIOD_INTERVAL; return true; }
    if (strcmp(text, "total") == 0) { *out = PTC_PASSCODE_PERIOD_TOTAL; return true; }
    return false;
}

const char *ptc_passcode_period_to_string(uint8_t period_kind)
{
    switch (period_kind) {
    case PTC_PASSCODE_PERIOD_WEEKLY: return "weekly";
    case PTC_PASSCODE_PERIOD_MONTHLY: return "monthly";
    case PTC_PASSCODE_PERIOD_INTERVAL: return "interval";
    case PTC_PASSCODE_PERIOD_TOTAL: return "total";
    default: return "daily";
    }
}

bool ptc_passcode_day_filter_from_string(const char *text, uint8_t *out)
{
    if (!text || !out) return false;
    if (strcmp(text, "any") == 0) { *out = PTC_PASSCODE_DAYS_ANY; return true; }
    if (strcmp(text, "weekday") == 0) { *out = PTC_PASSCODE_DAYS_WEEKDAY; return true; }
    if (strcmp(text, "weekend") == 0) { *out = PTC_PASSCODE_DAYS_WEEKEND; return true; }
    return false;
}

const char *ptc_passcode_day_filter_to_string(uint8_t day_filter)
{
    switch (day_filter) {
    case PTC_PASSCODE_DAYS_WEEKDAY: return "weekday";
    case PTC_PASSCODE_DAYS_WEEKEND: return "weekend";
    default: return "any";
    }
}

static bool has_duplicate_keys(const cJSON *object)
{
    const cJSON *a;
    const cJSON *b;
    if (!cJSON_IsObject(object)) return false;
    for (a = object->child; a; a = a->next) {
        if (!a->string) return true;
        for (b = a->next; b; b = b->next) {
            if (!b->string || strcmp(a->string, b->string) == 0) return true;
        }
    }
    return false;
}

static bool has_only_allowed_keys(const cJSON *object, const char *const *allowed, size_t count)
{
    const cJSON *item;
    size_t i;
    for (item = object->child; item; item = item->next) {
        bool matched = false;
        if (!item->string) return false;
        for (i = 0; i < count; ++i) {
            if (strcmp(item->string, allowed[i]) == 0) {
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }
    return true;
}

static bool json_number_u32(const cJSON *item, uint32_t *out)
{
    double v;
    if (!cJSON_IsNumber(item) || !out) return false;
    v = item->valuedouble;
    if (v < 0.0 || v > (double)UINT32_MAX || v != (double)(uint32_t)v) return false;
    *out = (uint32_t)v;
    return true;
}

static bool json_number_u16(const cJSON *item, uint16_t *out)
{
    uint32_t v;
    if (!json_number_u32(item, &v) || v > UINT16_MAX) return false;
    *out = (uint16_t)v;
    return true;
}

static bool json_number_i64(const cJSON *item, int64_t *out)
{
    double v;
    if (!cJSON_IsNumber(item) || !out) return false;
    v = item->valuedouble;
    if (v < 0.0 || v > 9007199254740991.0 || v != (double)(int64_t)v) return false;
    *out = (int64_t)v;
    return true;
}

bool ptc_passcode_code_valid(const char *code)
{
    size_t i;
    if (!code) return false;
    if (strlen(code) != PTC_PASSCODE_CODE_LEN) return false;
    for (i = 0; i < PTC_PASSCODE_CODE_LEN; ++i) {
        if (code[i] < '0' || code[i] > '9') return false;
    }
    return true;
}

static bool is_valid_utf8(const unsigned char *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned char c = s[i];
        if (c < 0x20u || c == 0x7fu || c == '"' || c == '\\') {
            return false;
        }
        if (c < 0x80u) {
            ++i;
        } else if ((c & 0xe0u) == 0xc0u) {
            if (i + 1u >= len || (s[i + 1u] & 0xc0u) != 0x80u) return false;
            if (c < 0xc2u) return false;
            i += 2u;
        } else if ((c & 0xf0u) == 0xe0u) {
            if (i + 2u >= len || (s[i + 1u] & 0xc0u) != 0x80u || (s[i + 2u] & 0xc0u) != 0x80u) return false;
            if (c == 0xe0u && s[i + 1u] < 0xa0u) return false;
            if (c == 0xedu && s[i + 1u] >= 0xa0u) return false;
            i += 3u;
        } else if ((c & 0xf8u) == 0xf0u) {
            if (i + 3u >= len || (s[i + 1u] & 0xc0u) != 0x80u ||
                (s[i + 2u] & 0xc0u) != 0x80u || (s[i + 3u] & 0xc0u) != 0x80u) return false;
            if (c == 0xf0u && s[i + 1u] < 0x90u) return false;
            if (c > 0xf4u || (c == 0xf4u && s[i + 1u] >= 0x90u)) return false;
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

bool ptc_passcode_label_valid(const char *label)
{
    size_t len;
    if (!label) return false;
    len = strlen(label);
    if (len > PTC_PASSCODE_LABEL_MAX_BYTES) return false;
    return is_valid_utf8((const unsigned char *)label, len);
}

bool ptc_passcode_item_valid(const PtcDailyPasscode *item, bool require_id)
{
    if (!item) return false;
    if (require_id && item->id == 0u) return false;
    if (!ptc_passcode_label_valid(item->label)) return false;
    if (!ptc_passcode_code_valid(item->code)) return false;
    if (item->minutes < PTC_PASSCODE_MIN_MINUTES || item->minutes > PTC_PASSCODE_MAX_MINUTES) return false;
    if (item->start_day_index == 0u) return false;
    if (item->end_day_index != 0u && item->end_day_index < item->start_day_index) return false;
    if (item->period_kind > PTC_PASSCODE_PERIOD_TOTAL) return false;
    if (item->day_filter > PTC_PASSCODE_DAYS_WEEKEND) return false;
    if (item->period_kind == PTC_PASSCODE_PERIOD_INTERVAL) {
        if (item->interval_days < PTC_PASSCODE_MIN_INTERVAL_DAYS ||
            item->interval_days > PTC_PASSCODE_MAX_INTERVAL_DAYS) {
            return false;
        }
    } else if (item->interval_days > 1u) {
        return false;
    }
    if (item->period_kind == PTC_PASSCODE_PERIOD_TOTAL) {
        if (item->max_uses < 1u || item->max_uses > PTC_PASSCODE_MAX_TOTAL_USES) return false;
    } else {
        uint8_t effective_max = item->max_uses == 0u ? 1u : item->max_uses;
        if (effective_max < 1u || effective_max > PTC_PASSCODE_MAX_PERIOD_USES) return false;
    }
    return true;
}

bool ptc_passcode_is_effective_on_day(const PtcDailyPasscode *item, uint16_t day_index)
{
    if (!item || day_index == 0u) return false;
    if (day_index < item->start_day_index) return false;
    if (item->end_day_index != 0u && day_index > item->end_day_index) return false;
    return true;
}

bool ptc_passcode_matches_day_filter(const PtcDailyPasscode *item, uint16_t day_index)
{
    uint8_t wd;
    if (!item || day_index == 0u) return false;
    if (item->day_filter == PTC_PASSCODE_DAYS_ANY) return true;
    wd = ptc_weekday_from_day_index(day_index);
    if (item->day_filter == PTC_PASSCODE_DAYS_WEEKDAY) {
        return wd >= 1u && wd <= 5u;
    }
    if (item->day_filter == PTC_PASSCODE_DAYS_WEEKEND) {
        return wd == 0u || wd == 6u;
    }
    return false;
}

static int32_t week_monday_index(uint16_t day_index)
{
    uint8_t wd = ptc_weekday_from_day_index(day_index);
    int32_t offset = (int32_t)((wd + 6u) % 7u);
    return (int32_t)day_index - offset;
}

bool ptc_passcode_same_period(const PtcDailyPasscode *item, uint16_t record_day, uint16_t target_day)
{
    if (!item || record_day == 0u || target_day == 0u) return false;
    switch (item->period_kind) {
    case PTC_PASSCODE_PERIOD_DAILY:
        return record_day == target_day;
    case PTC_PASSCODE_PERIOD_WEEKLY:
        return week_monday_index(record_day) == week_monday_index(target_day);
    case PTC_PASSCODE_PERIOD_MONTHLY: {
        uint16_t y1, y2;
        uint8_t m1, d1, m2, d2;
        if (!ptc_date_from_day_index(record_day, &y1, &m1, &d1) ||
            !ptc_date_from_day_index(target_day, &y2, &m2, &d2)) {
            return false;
        }
        return y1 == y2 && m1 == m2;
    }
    case PTC_PASSCODE_PERIOD_INTERVAL: {
        uint16_t step = item->interval_days >= PTC_PASSCODE_MIN_INTERVAL_DAYS
            ? item->interval_days : PTC_PASSCODE_MIN_INTERVAL_DAYS;
        if (record_day < item->start_day_index || target_day < item->start_day_index) {
            return false;
        }
        return ((uint32_t)(record_day - item->start_day_index) / step) ==
               ((uint32_t)(target_day - item->start_day_index) / step);
    }
    case PTC_PASSCODE_PERIOD_TOTAL:
        return true;
    default:
        return record_day == target_day;
    }
}

uint16_t ptc_passcode_period_window_start(const PtcDailyPasscode *item, uint16_t today)
{
    if (!item || today == 0u) return 1u;
    switch (item->period_kind) {
    case PTC_PASSCODE_PERIOD_DAILY:
        return today;
    case PTC_PASSCODE_PERIOD_WEEKLY: {
        int32_t monday = week_monday_index(today);
        return monday < 1 ? 1u : (uint16_t)monday;
    }
    case PTC_PASSCODE_PERIOD_MONTHLY: {
        uint16_t y, first;
        uint8_t m, d;
        if (!ptc_date_from_day_index(today, &y, &m, &d) ||
            !ptc_day_index_from_date(y, m, 1u, &first)) {
            return today;
        }
        return first == 0u ? 1u : first;
    }
    case PTC_PASSCODE_PERIOD_INTERVAL: {
        uint16_t step = item->interval_days >= PTC_PASSCODE_MIN_INTERVAL_DAYS
            ? item->interval_days : PTC_PASSCODE_MIN_INTERVAL_DAYS;
        uint32_t bucket;
        if (today < item->start_day_index) return today;
        bucket = (uint32_t)(today - item->start_day_index) / step;
        return (uint16_t)(item->start_day_index + bucket * step);
    }
    case PTC_PASSCODE_PERIOD_TOTAL:
        return 1u;
    default:
        return today;
    }
}

void ptc_passcode_store_init(PtcDailyPasscodeStore *store)
{
    if (!store) return;
    memset(store, 0, sizeof(*store));
    store->next_id = 1u;
}

int ptc_passcode_store_find_by_code(const PtcDailyPasscodeStore *store, const char *code)
{
    size_t i;
    if (!store || !code) return -1;
    for (i = 0; i < store->count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
        if (strcmp(store->items[i].code, code) == 0) return (int)i;
    }
    return -1;
}

int ptc_passcode_store_find_by_id(const PtcDailyPasscodeStore *store, uint32_t id)
{
    size_t i;
    if (!store || id == 0u) return -1;
    for (i = 0; i < store->count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
        if (store->items[i].id == id) return (int)i;
    }
    return -1;
}

static bool parse_passcode_object(const cJSON *obj, PtcDailyPasscode *out)
{
    static const char *const KEYS[] = {
        "id", "label", "code", "minutes", "enabled",
        "start_day_index", "end_day_index", "created_at",
        "period", "interval_days", "max_uses", "day_filter"
    };
    const cJSON *id_item;
    const cJSON *label_item;
    const cJSON *code_item;
    const cJSON *minutes_item;
    const cJSON *enabled_item;
    const cJSON *start_item;
    const cJSON *end_item;
    const cJSON *created_item;
    const cJSON *period_item;
    const cJSON *interval_item;
    const cJSON *max_uses_item;
    const cJSON *day_filter_item;
    PtcDailyPasscode item;
    if (!cJSON_IsObject(obj) || has_duplicate_keys(obj) ||
        !has_only_allowed_keys(obj, KEYS, sizeof(KEYS) / sizeof(KEYS[0]))) {
        return false;
    }
    id_item = cJSON_GetObjectItemCaseSensitive(obj, "id");
    label_item = cJSON_GetObjectItemCaseSensitive(obj, "label");
    code_item = cJSON_GetObjectItemCaseSensitive(obj, "code");
    minutes_item = cJSON_GetObjectItemCaseSensitive(obj, "minutes");
    enabled_item = cJSON_GetObjectItemCaseSensitive(obj, "enabled");
    start_item = cJSON_GetObjectItemCaseSensitive(obj, "start_day_index");
    end_item = cJSON_GetObjectItemCaseSensitive(obj, "end_day_index");
    created_item = cJSON_GetObjectItemCaseSensitive(obj, "created_at");
    period_item = cJSON_GetObjectItemCaseSensitive(obj, "period");
    interval_item = cJSON_GetObjectItemCaseSensitive(obj, "interval_days");
    max_uses_item = cJSON_GetObjectItemCaseSensitive(obj, "max_uses");
    day_filter_item = cJSON_GetObjectItemCaseSensitive(obj, "day_filter");
    if (!cJSON_IsString(label_item) || !cJSON_IsString(code_item) ||
        !cJSON_IsBool(enabled_item)) {
        return false;
    }
    memset(&item, 0, sizeof(item));
    ptc_passcode_init_defaults(&item);
    if (!json_number_u32(id_item, &item.id) ||
        !json_number_u16(minutes_item, &item.minutes) ||
        !json_number_u16(start_item, &item.start_day_index) ||
        !json_number_u16(end_item, &item.end_day_index) ||
        !json_number_i64(created_item, &item.created_at)) {
        return false;
    }
    if (period_item) {
        if (!cJSON_IsString(period_item) ||
            !ptc_passcode_period_from_string(period_item->valuestring, &item.period_kind)) {
            return false;
        }
    }
    if (interval_item) {
        if (!json_number_u16(interval_item, &item.interval_days)) {
            return false;
        }
    }
    if (max_uses_item) {
        uint32_t mu = 0u;
        if (!json_number_u32(max_uses_item, &mu) || mu < 1u || mu > PTC_PASSCODE_MAX_TOTAL_USES) {
            return false;
        }
        item.max_uses = (uint8_t)mu;
    }
    if (day_filter_item) {
        if (!cJSON_IsString(day_filter_item) ||
            !ptc_passcode_day_filter_from_string(day_filter_item->valuestring, &item.day_filter)) {
            return false;
        }
    }
    if (item.period_kind != PTC_PASSCODE_PERIOD_INTERVAL) {
        item.interval_days = 1u;
    }
    item.enabled = cJSON_IsTrue(enabled_item);
    if (strlen(label_item->valuestring) >= sizeof(item.label) ||
        strlen(code_item->valuestring) >= sizeof(item.code)) {
        return false;
    }
    memcpy(item.label, label_item->valuestring, strlen(label_item->valuestring) + 1u);
    memcpy(item.code, code_item->valuestring, strlen(code_item->valuestring) + 1u);
    if (!ptc_passcode_item_valid(&item, true)) return false;
    *out = item;
    return true;
}

bool ptc_passcode_store_parse(const char *json_text, PtcDailyPasscodeStore *out)
{
    static const char *const ROOT_KEYS[] = {"version", "next_id", "items"};
    const char *end = NULL;
    cJSON *root;
    const cJSON *version_item;
    const cJSON *next_id_item;
    const cJSON *items_item;
    const cJSON *entry;
    uint32_t version = 0u;
    uint32_t max_id = 0u;
    PtcDailyPasscodeStore parsed;
    if (!json_text || !out) return false;
    if (strlen(json_text) >= PTC_PASSCODE_STORE_FILE_SIZE) return false;
    root = cJSON_ParseWithOpts(json_text, &end, true);
    if (!root) return false;
    ptc_passcode_store_init(&parsed);
    if (!cJSON_IsObject(root) || has_duplicate_keys(root) ||
        !has_only_allowed_keys(root, ROOT_KEYS, sizeof(ROOT_KEYS) / sizeof(ROOT_KEYS[0]))) {
        cJSON_Delete(root);
        return false;
    }
    version_item = cJSON_GetObjectItemCaseSensitive(root, "version");
    next_id_item = cJSON_GetObjectItemCaseSensitive(root, "next_id");
    items_item = cJSON_GetObjectItemCaseSensitive(root, "items");
    if (!json_number_u32(version_item, &version) || version != 1u ||
        !json_number_u32(next_id_item, &parsed.next_id) || parsed.next_id == 0u ||
        !cJSON_IsArray(items_item)) {
        cJSON_Delete(root);
        return false;
    }
    for (entry = items_item->child; entry; entry = entry->next) {
        PtcDailyPasscode item;
        if (parsed.count >= PTC_PASSCODE_MAX_COUNT || !parse_passcode_object(entry, &item)) {
            cJSON_Delete(root);
            return false;
        }
        if (ptc_passcode_store_find_by_id(&parsed, item.id) >= 0 ||
            ptc_passcode_store_find_by_code(&parsed, item.code) >= 0) {
            cJSON_Delete(root);
            return false;
        }
        if (item.id > max_id) max_id = item.id;
        parsed.items[parsed.count++] = item;
    }
    cJSON_Delete(root);
    if (parsed.next_id <= max_id) return false;
    *out = parsed;
    return true;
}

bool ptc_passcode_store_format(
    const PtcDailyPasscodeStore *store,
    char *out,
    size_t out_size)
{
    cJSON *root;
    cJSON *items;
    char *printed;
    size_t i;
    size_t len;
    uint32_t max_id = 0u;
    if (!store || !out || out_size == 0u || store->count > PTC_PASSCODE_MAX_COUNT) return false;
    if (store->next_id == 0u) return false;
    root = cJSON_CreateObject();
    items = root ? cJSON_AddArrayToObject(root, "items") : NULL;
    if (!root || !items ||
        !cJSON_AddNumberToObject(root, "version", 1) ||
        !cJSON_AddNumberToObject(root, "next_id", (double)store->next_id)) {
        cJSON_Delete(root);
        return false;
    }
    for (i = 0; i < store->count; ++i) {
        const PtcDailyPasscode *it = &store->items[i];
        cJSON *obj;
        if (!ptc_passcode_item_valid(it, true) || it->id >= store->next_id) {
            cJSON_Delete(root);
            return false;
        }
        if (it->id > max_id) max_id = it->id;
        obj = cJSON_CreateObject();
        if (!obj ||
            !cJSON_AddNumberToObject(obj, "id", (double)it->id) ||
            !cJSON_AddStringToObject(obj, "label", it->label) ||
            !cJSON_AddStringToObject(obj, "code", it->code) ||
            !cJSON_AddNumberToObject(obj, "minutes", (double)it->minutes) ||
            !cJSON_AddBoolToObject(obj, "enabled", it->enabled) ||
            !cJSON_AddNumberToObject(obj, "start_day_index", (double)it->start_day_index) ||
            !cJSON_AddNumberToObject(obj, "end_day_index", (double)it->end_day_index) ||
            !cJSON_AddNumberToObject(obj, "created_at", (double)it->created_at) ||
            !cJSON_AddStringToObject(obj, "period", ptc_passcode_period_to_string(it->period_kind)) ||
            !cJSON_AddNumberToObject(obj, "interval_days",
                (double)(it->period_kind == PTC_PASSCODE_PERIOD_INTERVAL ? it->interval_days : 1u)) ||
            !cJSON_AddNumberToObject(obj, "max_uses",
                (double)(it->max_uses == 0u ? 1u : it->max_uses)) ||
            !cJSON_AddStringToObject(obj, "day_filter", ptc_passcode_day_filter_to_string(it->day_filter)) ||
            !cJSON_AddItemToArray(items, obj)) {
            cJSON_Delete(obj);
            cJSON_Delete(root);
            return false;
        }
    }
    (void)max_id;
    printed = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!printed) return false;
    len = strlen(printed);
    if (len + 2u > out_size) {
        free(printed);
        return false;
    }
    memcpy(out, printed, len);
    out[len] = '\n';
    out[len + 1u] = '\0';
    free(printed);
    return true;
}

bool ptc_passcode_usage_parse_line(const char *line, PtcPasscodeUsageRecord *out)
{
    static const char *const KEYS[] = {
        "day_index", "passcode_id", "used_at", "effective_minutes"
    };
    const char *end = NULL;
    cJSON *obj;
    PtcPasscodeUsageRecord parsed;
    if (!line || !out) return false;
    if (strlen(line) >= PTC_PASSCODE_LEDGER_LINE_SIZE) return false;
    obj = cJSON_ParseWithOpts(line, &end, true);
    if (!obj) return false;
    if (!cJSON_IsObject(obj) || has_duplicate_keys(obj) ||
        !has_only_allowed_keys(obj, KEYS, sizeof(KEYS) / sizeof(KEYS[0]))) {
        cJSON_Delete(obj);
        return false;
    }
    memset(&parsed, 0, sizeof(parsed));
    if (!json_number_u16(cJSON_GetObjectItemCaseSensitive(obj, "day_index"), &parsed.day_index) ||
        parsed.day_index == 0u ||
        !json_number_u32(cJSON_GetObjectItemCaseSensitive(obj, "passcode_id"), &parsed.passcode_id) ||
        parsed.passcode_id == 0u ||
        !json_number_i64(cJSON_GetObjectItemCaseSensitive(obj, "used_at"), &parsed.used_at) ||
        parsed.used_at <= 0 ||
        !json_number_u16(cJSON_GetObjectItemCaseSensitive(obj, "effective_minutes"), &parsed.effective_minutes) ||
        parsed.effective_minutes > 1440u) {
        cJSON_Delete(obj);
        return false;
    }
    cJSON_Delete(obj);
    *out = parsed;
    return true;
}

bool ptc_passcode_usage_format_line(
    const PtcPasscodeUsageRecord *record,
    char *out,
    size_t out_size)
{
    int written;
    PtcPasscodeUsageRecord checked;
    if (!record || !out || out_size == 0u) return false;
    written = snprintf(
        out,
        out_size,
        "{\"day_index\":%u,\"passcode_id\":%u,\"used_at\":%lld,\"effective_minutes\":%u}",
        (unsigned int)record->day_index,
        (unsigned int)record->passcode_id,
        (long long)record->used_at,
        (unsigned int)record->effective_minutes);
    return written > 0 && (size_t)written < out_size &&
        ptc_passcode_usage_parse_line(out, &checked);
}
