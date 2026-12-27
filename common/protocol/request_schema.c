#include "request_schema.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_view.h"
#include "schema_version.h"

static const cJSON *school_field(const cJSON *object, const char *key)
{
    if (!cJSON_IsObject(object)) return NULL;
    const cJSON *match = NULL;
    for (const cJSON *item = object->child; item; item = item->next) {
        if (strcmp(item->string, key) != 0) continue;
        if (match) return NULL;
        match = item;
    }
    return match;
}

static bool school_number(const cJSON *item, uint16_t *out)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < 0 || item->valuedouble > UINT16_MAX ||
        item->valuedouble != item->valueint) return false;
    *out = (uint16_t)item->valueint;
    return true;
}

static bool decode_school_day(const cJSON *array, PtcSchoolDay *out)
{
    if (!cJSON_IsArray(array)) return false;
    for (const cJSON *item = array->child; item; item = item->next) {
        if (!cJSON_IsArray(item) || cJSON_GetArraySize(item) != 2 ||
            out->count >= PTC_SCHOOL_WINDOWS_PER_DAY) return false;
        PtcSchoolWindow *span = &out->windows[out->count++];
        if (!school_number(item->child, &span->start_minute) ||
            !school_number(item->child->next, &span->end_minute)) return false;
    }
    return true;
}

bool ptc_school_policy_decode(const cJSON *json, PtcSchoolPolicy *out)
{
    const cJSON *enabled = school_field(json, "enabled");
    const cJSON *holiday = school_field(json, "pause_on_holidays");
    const cJSON *week = school_field(json, "days");
    const cJSON *date = school_field(json, "date");
    PtcSchoolPolicy policy = {0};
    uint16_t mode;
    if (!cJSON_IsBool(enabled) || !cJSON_IsBool(holiday) || !cJSON_IsArray(week) ||
        cJSON_GetArraySize(week) != 7 || !school_number(school_field(date, "mode"), &mode) ||
        mode > PTC_BEDTIME_OVERRIDE_CUSTOM ||
        !school_number(school_field(date, "start"), &policy.date_start) ||
        !school_number(school_field(date, "end"), &policy.date_end) ||
        !decode_school_day(school_field(date, "windows"), &policy.date_windows)) return false;
    policy.enabled = cJSON_IsTrue(enabled);
    policy.pause_on_holidays = cJSON_IsTrue(holiday);
    policy.date_mode = (PtcBedtimeOverrideMode)mode;
    for (int day = 0; day < 7; ++day)
        if (!decode_school_day(cJSON_GetArrayItem(week, day), &policy.week[day])) return false;
    if (!ptc_school_policy_is_valid(&policy)) return false;
    *out = policy;
    return true;
}

static bool encode_school_day(cJSON *parent, const char *key, const PtcSchoolDay *day)
{
    cJSON *array = cJSON_CreateArray();
    if (!(key ? cJSON_AddItemToObject(parent, key, array) : cJSON_AddItemToArray(parent, array))) {
        cJSON_Delete(array);
        return false;
    }
    for (unsigned i = 0; i < day->count; ++i) {
        const int span[] = {day->windows[i].start_minute, day->windows[i].end_minute};
        cJSON *item = cJSON_CreateIntArray(span, 2);
        if (!cJSON_AddItemToArray(array, item)) {
            cJSON_Delete(item);
            return false;
        }
    }
    return true;
}

cJSON *ptc_school_policy_encode(const PtcSchoolPolicy *policy)
{
    if (!ptc_school_policy_is_valid(policy)) return NULL;
    cJSON *json = cJSON_CreateObject();
    cJSON *week = cJSON_AddArrayToObject(json, "days");
    cJSON *date = cJSON_AddObjectToObject(json, "date");
    bool ok = week && date && cJSON_AddBoolToObject(json, "enabled", policy->enabled) &&
        cJSON_AddBoolToObject(json, "pause_on_holidays", policy->pause_on_holidays) &&
        cJSON_AddNumberToObject(date, "mode", policy->date_mode) &&
        cJSON_AddNumberToObject(date, "start", policy->date_start) &&
        cJSON_AddNumberToObject(date, "end", policy->date_end) &&
        encode_school_day(date, "windows", &policy->date_windows);
    for (unsigned day = 0; ok && day < 7; ++day)
        ok = encode_school_day(week, NULL, &policy->week[day]);
    if (ok) return json;
    cJSON_Delete(json);
    return NULL;
}

bool ptc_request_id_is_valid(const char *request_id)
{
    size_t len;
    size_t i;
    if (!request_id) return false;
    len = strlen(request_id);
    if (len == 0 || len >= 80) return false;
    for (i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)request_id[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) {
            return false;
        }
    }
    return true;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        ++p;
    }
    return p;
}

static const char *find_key(const char *text, const char *key)
{
    char pattern[64];
    const char *match;
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    match = text;
    while ((match = strstr(match, pattern)) != NULL) {
        const char *after = skip_ws(match + strlen(pattern));
        if (*after == ':') return match;
        match += strlen(pattern);
    }
    return NULL;
}

static bool json_string(const char *text, const char *key, char *out, size_t out_size)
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

static bool json_bool_required(const char *text, const char *key, bool *out)
{
    const char *pos = find_key(text, key);
    if (!pos) return false;
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) return false;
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

#ifdef PLAYWISE_DEVICE_LAB
static bool lab_phase_is_valid(const char *value)
{
    static const char *const VALUES[] = {
        "home_stopped", "home_started", "game_foreground",
        "game_suspended", "sleep_wake", "restriction_effect",
        "ab_home_awake", "ab_sleep_wake", "ab_limited_settings_only",
        "ab_restriction_settings_only", "ab_grant_settings_only",
        "ab_restriction_before_unlimited", "ab_unlimited_settings_only",
        "ab_start_fallback"
    };
    size_t i;
    for (i = 0; i < sizeof(VALUES) / sizeof(VALUES[0]); ++i) {
        if (strcmp(value, VALUES[i]) == 0) return true;
    }
    return false;
}

static bool lab_observation_is_valid(const char *value)
{
    return strcmp(value, "restriction_visible") == 0 ||
        strcmp(value, "no_visible_restriction") == 0 ||
        strcmp(value, "unsure") == 0;
}

static bool lab_mode_is_valid(const char *value)
{
    return strcmp(value, "restriction_quick") == 0 || strcmp(value, "full") == 0 ||
        strcmp(value, "timer_activation_ab") == 0;
}

static bool lab_runtime_effect_is_valid(const char *value)
{
    return strcmp(value, "continued") == 0 ||
        strcmp(value, "paused_or_suspended") == 0 ||
        strcmp(value, "exited") == 0 ||
        strcmp(value, "unsure") == 0;
}

static bool lab_pause_state_is_valid(const char *value)
{
    return value && (strcmp(value, "on") == 0 || strcmp(value, "off") == 0);
}

static bool lab_campaign_slot_is_valid(const char *value)
{
    return value && (strcmp(value, "timer_activation_ab") == 0 ||
        strcmp(value, "pause_on_game_a") == 0 ||
        strcmp(value, "pause_on_game_b") == 0 ||
        strcmp(value, "pause_off_game_b") == 0);
}

static bool lab_game_slot_is_valid(const char *value)
{
    return value && (strcmp(value, "none") == 0 || strcmp(value, "a") == 0 || strcmp(value, "b") == 0);
}

static bool lab_pause_expectation_is_valid(const char *value)
{
    return value && (strcmp(value, "not_applicable") == 0 ||
        strcmp(value, "on") == 0 || strcmp(value, "off") == 0);
}

static bool json_bool_optional(const char *text, const char *key, bool default_value, bool *out)
{
    const char *pos = find_key(text, key);
    if (!pos) {
        *out = default_value;
        return true;
    }
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) return false;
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
#endif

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

static bool parse_week_template(const char *text, PtcDayRule week[7])
{
    const char *days = find_key(text, "days");
    unsigned int i;
    if (!days) {
        return false;
    }
    days = strchr(days, '[');
    if (!days) {
        return false;
    }
    for (i = 0; i < 7; ++i) {
        const char *obj_start = strchr(days, '{');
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
        /* A LIMIT day must carry 1..1440 minutes (same bound as parse_named_rule);
           UNLIMITED ignores minutes. Reject out-of-range so a template cannot
           persist a day that later fails enforce. */
        if (week[i].mode == PTC_RULE_MODE_LIMIT &&
            (week[i].minutes < 1u || week[i].minutes > 1440u)) {
            return false;
        }
        days = obj_end + 1;
    }
    return true;
}

static bool parse_named_rule(const char *text, const char *key, PtcDayRule *rule)
{
    const char *pos = find_key(text, key);
    const char *start;
    const char *end;
    char item[192];
    char mode[24];
    size_t len;
    if (!pos || !rule) return false;
    start = strchr(pos, '{');
    if (!start || !(end = strchr(start, '}'))) return false;
    len = (size_t)(end - start + 1);
    if (len >= sizeof(item)) return false;
    memcpy(item, start, len);
    item[len] = '\0';
    if (!json_string(item, "mode", mode, sizeof(mode)) || !parse_rule_mode(mode, &rule->mode)) return false;
    if (!json_u16(item, "minutes", &rule->minutes)) rule->minutes = 0;
    return rule->mode == PTC_RULE_MODE_UNLIMITED || (rule->minutes >= 1 && rule->minutes <= 1440);
}

static bool parse_bedtime_mode(const char *value, PtcBedtimeOverrideMode *out)
{
    if (strcmp(value, "inherit") == 0) *out = PTC_BEDTIME_OVERRIDE_INHERIT;
    else if (strcmp(value, "disabled") == 0) *out = PTC_BEDTIME_OVERRIDE_DISABLED;
    else if (strcmp(value, "custom") == 0) *out = PTC_BEDTIME_OVERRIDE_CUSTOM;
    else return false;
    return true;
}

static bool parse_bedtime_days(const char *text, PtcBedtimeWindow week[7])
{
    const char *days = find_key(text, "bedtime_days");
    unsigned int i;
    if (!days || !(days = strchr(days, '['))) return false;
    for (i = 0; i < 7; ++i) {
        const char *start = strchr(days, '{');
        const char *end;
        char item[192];
        size_t length;
        if (!start || !(end = strchr(start, '}'))) return false;
        length = (size_t)(end - start + 1);
        if (length >= sizeof(item)) return false;
        memcpy(item, start, length);
        item[length] = '\0';
        if (!json_bool_required(item, "enabled", &week[i].enabled) ||
            !json_u16(item, "start_minute", &week[i].start_minute) ||
            !json_u16(item, "end_minute", &week[i].end_minute) ||
            !ptc_bedtime_window_is_valid(&week[i])) return false;
        days = end + 1;
    }
    return true;
}

static bool parse_bedtime_special(const char *text, const char *prefix, PtcBedtimeSpecialRule *out)
{
    char mode_key[64];
    char enabled_key[64];
    char start_key[64];
    char end_key[64];
    char mode[24];
    snprintf(mode_key, sizeof(mode_key), "%s_mode", prefix);
    snprintf(enabled_key, sizeof(enabled_key), "%s_enabled", prefix);
    snprintf(start_key, sizeof(start_key), "%s_start_minute", prefix);
    snprintf(end_key, sizeof(end_key), "%s_end_minute", prefix);
    if (!json_string(text, mode_key, mode, sizeof(mode)) || !parse_bedtime_mode(mode, &out->mode)) return false;
    if (out->mode != PTC_BEDTIME_OVERRIDE_CUSTOM) {
        /* Inactive values still belong to the saved partition. Preserve
         * explicit values instead of clearing them during a different page's save. */
        return (!find_key(text, enabled_key) || json_bool_required(text, enabled_key, &out->window.enabled)) &&
            (!find_key(text, start_key) || json_u16(text, start_key, &out->window.start_minute)) &&
            (!find_key(text, end_key) || json_u16(text, end_key, &out->window.end_minute)) &&
            out->window.start_minute < 1440u && out->window.end_minute < 1440u &&
            ptc_bedtime_window_is_valid(&out->window);
    }
    return json_bool_required(text, enabled_key, &out->window.enabled) && out->window.enabled &&
        json_u16(text, start_key, &out->window.start_minute) &&
        json_u16(text, end_key, &out->window.end_minute) &&
        ptc_bedtime_window_is_valid(&out->window);
}

static bool parse_bedtime_policy(const char *text, PtcBedtimePolicy *out)
{
    bool scheduled_present;
    PtcRules defaults;
    ptc_rules_default(&defaults);
    *out = defaults.bedtime;
    if (!json_bool_required(text, "bedtime_enabled", &out->enabled) ||
        !parse_bedtime_days(text, out->week) ||
        !json_bool_required(text, "bedtime_calendar_enabled", &out->calendar_enabled) ||
        !parse_bedtime_special(text, "bedtime_holiday", &out->holiday_rule) ||
        !parse_bedtime_special(text, "bedtime_makeup", &out->makeup_workday_rule) ||
        !json_bool_required(text, "bedtime_scheduled_present", &scheduled_present)) return false;
    out->scheduled_override.present = scheduled_present;
    if (scheduled_present) {
        if (!json_u16(text, "bedtime_scheduled_start_day_index", &out->scheduled_override.start_day_index) ||
            !json_u16(text, "bedtime_scheduled_end_day_index", &out->scheduled_override.end_day_index) ||
            !parse_bedtime_special(text, "bedtime_scheduled", &out->scheduled_override.rule)) return false;
    } else {
        if ((find_key(text, "bedtime_scheduled_start_day_index") &&
             !json_u16(text, "bedtime_scheduled_start_day_index", &out->scheduled_override.start_day_index)) ||
            (find_key(text, "bedtime_scheduled_end_day_index") &&
             !json_u16(text, "bedtime_scheduled_end_day_index", &out->scheduled_override.end_day_index)) ||
            (find_key(text, "bedtime_scheduled_mode") &&
             !parse_bedtime_special(text, "bedtime_scheduled", &out->scheduled_override.rule))) return false;
    }
    return ptc_bedtime_policy_is_valid(out);
}

PtcRequestType ptc_request_type_from_string(const char *value)
{
    if (!value) {
        return PTC_REQUEST_UNKNOWN;
    }
    if (strcmp(value, "offline_code") == 0) {
        return PTC_REQUEST_OFFLINE_CODE;
    }
    if (strcmp(value, "preview_offline_code") == 0) {
        return PTC_REQUEST_PREVIEW_OFFLINE_CODE;
    }
    if (strcmp(value, "status") == 0) {
        return PTC_REQUEST_STATUS;
    }
    if (strcmp(value, "set_today_limit") == 0) {
        return PTC_REQUEST_SET_TODAY_LIMIT;
    }
    if (strcmp(value, "add_today_minutes") == 0) {
        return PTC_REQUEST_ADD_TODAY_MINUTES;
    }
    if (strcmp(value, "disable_today_limit") == 0) {
        return PTC_REQUEST_DISABLE_TODAY_LIMIT;
    }
    if (strcmp(value, "restore_today_policy") == 0) {
        return PTC_REQUEST_RESTORE_TODAY_POLICY;
    }
    if (strcmp(value, "set_weekly_template") == 0) {
        return PTC_REQUEST_SET_WEEKLY_TEMPLATE;
    }
    if (strcmp(value, "set_holiday_policy") == 0) {
        return PTC_REQUEST_SET_HOLIDAY_POLICY;
    }
    if (strcmp(value, "import_holiday_calendar") == 0) return PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR;
    if (strcmp(value, "activate_holiday_calendar") == 0) return PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR;
    if (strcmp(value, "clear_redemption_history") == 0) {
        return PTC_REQUEST_CLEAR_REDEMPTION_HISTORY;
    }
    if (strcmp(value, "set_scheduled_override") == 0) {
        return PTC_REQUEST_SET_SCHEDULED_OVERRIDE;
    }
    if (strcmp(value, "set_autonomy_policy") == 0) {
        return PTC_REQUEST_SET_AUTONOMY_POLICY;
    }
    if (strcmp(value, "claim_daily_buffer") == 0) {
        return PTC_REQUEST_CLAIM_DAILY_BUFFER;
    }
    if (strcmp(value, "clear_activity_history") == 0) {
        return PTC_REQUEST_CLEAR_ACTIVITY_HISTORY;
    }
    if (strcmp(value, "set_bedtime_policy") == 0) return PTC_REQUEST_SET_BEDTIME_POLICY;
    if (strcmp(value, "set_school_policy") == 0) return PTC_REQUEST_SET_SCHOOL_POLICY;
    if (strcmp(value, "skip_school") == 0) return PTC_REQUEST_SKIP_SCHOOL;
    if (strcmp(value, "clear_school_skip") == 0) return PTC_REQUEST_CLEAR_SCHOOL_SKIP;
    if (strcmp(value, "upsert_daily_passcode") == 0) return PTC_REQUEST_UPSERT_DAILY_PASSCODE;
    if (strcmp(value, "set_daily_passcode_enabled") == 0) return PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED;
    if (strcmp(value, "delete_daily_passcode") == 0) return PTC_REQUEST_DELETE_DAILY_PASSCODE;
    if (strcmp(value, "log_activity") == 0) return PTC_REQUEST_LOG_ACTIVITY;
    if (strcmp(value, "issue_offline_code") == 0) return PTC_REQUEST_ISSUE_OFFLINE_CODE;
    if (strcmp(value, "skip_bedtime") == 0) return PTC_REQUEST_SKIP_BEDTIME;
    if (strcmp(value, "clear_bedtime_skip") == 0) return PTC_REQUEST_CLEAR_BEDTIME_SKIP;
    if (strcmp(value, "disable_bedtime") == 0) return PTC_REQUEST_DISABLE_BEDTIME;
    if (strcmp(value, "confirm_bedtime_requirements") == 0) return PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS;
    if (strcmp(value, "overlay_ready") == 0) return PTC_REQUEST_OVERLAY_READY;
    if (strcmp(value, "create_config_backup") == 0) return PTC_REQUEST_CREATE_CONFIG_BACKUP;
    if (strcmp(value, "restore_config_backup") == 0) return PTC_REQUEST_RESTORE_CONFIG_BACKUP;
    if (strcmp(value, "set_dock_policy") == 0) return PTC_REQUEST_SET_DOCK_POLICY;
    if (strcmp(value, "waive_dock_policy_today") == 0) return PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY;
    if (strcmp(value, "set_eye_care_policy") == 0) return PTC_REQUEST_SET_EYE_CARE_POLICY;
    if (strcmp(value, "skip_eye_care_break") == 0) return PTC_REQUEST_SKIP_EYE_CARE_BREAK;
    if (strcmp(value, "complete_setup") == 0) {
        return PTC_REQUEST_COMPLETE_SETUP;
    }
    if (strcmp(value, "retry_setup_release") == 0) {
        return PTC_REQUEST_RETRY_SETUP_RELEASE;
    }
    if (strcmp(value, "restore_install_snapshot") == 0) {
        return PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT;
    }
#ifdef PLAYWISE_DEVICE_LAB
    if (strcmp(value, "lab_session_start") == 0) return PTC_REQUEST_LAB_SESSION_START;
    if (strcmp(value, "lab_phase_start") == 0) return PTC_REQUEST_LAB_PHASE_START;
    if (strcmp(value, "lab_session_status") == 0) return PTC_REQUEST_LAB_SESSION_STATUS;
    if (strcmp(value, "lab_observation") == 0) return PTC_REQUEST_LAB_OBSERVATION;
    if (strcmp(value, "lab_session_restore") == 0) return PTC_REQUEST_LAB_SESSION_RESTORE;
    if (strcmp(value, "lab_campaign_start") == 0) return PTC_REQUEST_LAB_CAMPAIGN_START;
    if (strcmp(value, "lab_campaign_status") == 0) return PTC_REQUEST_LAB_CAMPAIGN_STATUS;
    if (strcmp(value, "lab_campaign_abandon") == 0) return PTC_REQUEST_LAB_CAMPAIGN_ABANDON;
    if (strcmp(value, "lab_selfdrive_start") == 0) return PTC_REQUEST_LAB_SELFDRIVE_START;
#endif
    return PTC_REQUEST_UNKNOWN;
}

const char *ptc_request_type_name(PtcRequestType type)
{
    switch (type) {
    case PTC_REQUEST_OFFLINE_CODE:
        return "offline_code";
    case PTC_REQUEST_PREVIEW_OFFLINE_CODE:
        return "preview_offline_code";
    case PTC_REQUEST_STATUS:
        return "status";
    case PTC_REQUEST_SET_TODAY_LIMIT:
        return "set_today_limit";
    case PTC_REQUEST_ADD_TODAY_MINUTES:
        return "add_today_minutes";
    case PTC_REQUEST_DISABLE_TODAY_LIMIT:
        return "disable_today_limit";
    case PTC_REQUEST_RESTORE_TODAY_POLICY:
        return "restore_today_policy";
    case PTC_REQUEST_SET_WEEKLY_TEMPLATE:
        return "set_weekly_template";
    case PTC_REQUEST_SET_HOLIDAY_POLICY:
        return "set_holiday_policy";
    case PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR:
        return "import_holiday_calendar";
    case PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR:
        return "activate_holiday_calendar";
    case PTC_REQUEST_CLEAR_REDEMPTION_HISTORY:
        return "clear_redemption_history";
    case PTC_REQUEST_SET_SCHEDULED_OVERRIDE:
        return "set_scheduled_override";
    case PTC_REQUEST_SET_AUTONOMY_POLICY:
        return "set_autonomy_policy";
    case PTC_REQUEST_CLAIM_DAILY_BUFFER:
        return "claim_daily_buffer";
    case PTC_REQUEST_CLEAR_ACTIVITY_HISTORY:
        return "clear_activity_history";
    case PTC_REQUEST_SET_BEDTIME_POLICY: return "set_bedtime_policy";
    case PTC_REQUEST_SET_SCHOOL_POLICY: return "set_school_policy";
    case PTC_REQUEST_SKIP_SCHOOL: return "skip_school";
    case PTC_REQUEST_CLEAR_SCHOOL_SKIP: return "clear_school_skip";
    case PTC_REQUEST_UPSERT_DAILY_PASSCODE: return "upsert_daily_passcode";
    case PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED: return "set_daily_passcode_enabled";
    case PTC_REQUEST_DELETE_DAILY_PASSCODE: return "delete_daily_passcode";
    case PTC_REQUEST_LOG_ACTIVITY: return "log_activity";
    case PTC_REQUEST_ISSUE_OFFLINE_CODE: return "issue_offline_code";
    case PTC_REQUEST_SKIP_BEDTIME: return "skip_bedtime";
    case PTC_REQUEST_CLEAR_BEDTIME_SKIP: return "clear_bedtime_skip";
    case PTC_REQUEST_DISABLE_BEDTIME: return "disable_bedtime";
    case PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS: return "confirm_bedtime_requirements";
    case PTC_REQUEST_OVERLAY_READY: return "overlay_ready";
    case PTC_REQUEST_CREATE_CONFIG_BACKUP: return "create_config_backup";
    case PTC_REQUEST_RESTORE_CONFIG_BACKUP: return "restore_config_backup";
    case PTC_REQUEST_SET_DOCK_POLICY: return "set_dock_policy";
    case PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY: return "waive_dock_policy_today";
    case PTC_REQUEST_SET_EYE_CARE_POLICY: return "set_eye_care_policy";
    case PTC_REQUEST_SKIP_EYE_CARE_BREAK: return "skip_eye_care_break";
    case PTC_REQUEST_COMPLETE_SETUP:
        return "complete_setup";
    case PTC_REQUEST_RETRY_SETUP_RELEASE:
        return "retry_setup_release";
    case PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT:
        return "restore_install_snapshot";
#ifdef PLAYWISE_DEVICE_LAB
    case PTC_REQUEST_LAB_SESSION_START:
        return "lab_session_start";
    case PTC_REQUEST_LAB_PHASE_START:
        return "lab_phase_start";
    case PTC_REQUEST_LAB_SESSION_STATUS:
        return "lab_session_status";
    case PTC_REQUEST_LAB_OBSERVATION:
        return "lab_observation";
    case PTC_REQUEST_LAB_SESSION_RESTORE:
        return "lab_session_restore";
    case PTC_REQUEST_LAB_CAMPAIGN_START:
        return "lab_campaign_start";
    case PTC_REQUEST_LAB_CAMPAIGN_STATUS:
        return "lab_campaign_status";
    case PTC_REQUEST_LAB_CAMPAIGN_ABANDON:
        return "lab_campaign_abandon";
    case PTC_REQUEST_LAB_SELFDRIVE_START:
        return "lab_selfdrive_start";
#endif
    case PTC_REQUEST_UNKNOWN:
    default:
        return "unknown";
    }
}

static const char RULES_HASH_FIELD[] = "expected_rules_sha256";

typedef struct {
    const char *first;
    const char *hash_key;
    char *digest;
    bool found;
} RulesHashField;

static bool collect_rules_hash(JsonSpan name, JsonSpan value, void *context)
{
    RulesHashField *field = context;
    const char *p = field->first;
    while (p < name.start) {
        JsonSpan prior, prior_value;
        if (!json_member(p, &prior, &prior_value) || json_names_equal(name, prior)) return false;
        p = json_space(json_space(prior_value.end) + 1);
    }
    if (name.start != field->hash_key) return true;
    field->found = true;
    if (!json_ascii(value, field->digest, 65u)) return false;
    if (!*field->digest) return true;
    if (strlen(field->digest) != 64u) return false;
    for (size_t i = 0; i < 64u; ++i) {
        int digit = json_hex_digit((unsigned char)field->digest[i]);
        if (digit < 0) return false;
        field->digest[i] = "0123456789abcdef"[digit];
    }
    return true;
}

static bool parse_expected_rules_hash(const char *text, char digest[65])
{
    const char *p = text;
    const char *root = json_space(text);
    RulesHashField field = {NULL, NULL, digest, false};
    if (!strstr(text, "\"expected_rules_sha256\"") && !strchr(text, '\\')) return true;
    /* Find decoded keys at any depth so a nested copy cannot silently turn
       off CAS. Leave requests without the field on the legacy parser path. */
    while ((p = strchr(p, '"')) != NULL) {
        const char *end = json_string_end(p);
        if (!end) return !field.hash_key && !find_key(text, RULES_HASH_FIELD);
        if (*json_space(end) == ':' && json_name_is((JsonSpan){p, end}, RULES_HASH_FIELD)) {
            if (field.hash_key) return false;
            field.hash_key = p;
        }
        p = end;
    }
    if (!field.hash_key) return true;
    if (*root != '{') return false;
    field.first = json_space(root + 1);
    return json_visit_members(root, collect_rules_hash, &field) && field.found;
}

PtcErrorCode ptc_request_parse(const char *text, PtcRequest *out)
{
    int64_t version;
    if (!text || !out || strchr(text, '{') == NULL || strchr(text, '}') == NULL) {
        return PTC_ERR_BAD_REQUEST;
    }
    memset(out, 0, sizeof(*out));
    if (!parse_expected_rules_hash(text, out->expected_rules_sha256)) return PTC_ERR_BAD_REQUEST;
    if (!json_i64(text, "version", &version)) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (version != PTC_SCHEMA_VERSION) {
        return PTC_ERR_UNSUPPORTED_VERSION;
    }
    if (!json_string(text, "request_id", out->request_id, sizeof(out->request_id)) ||
        !ptc_request_id_is_valid(out->request_id) ||
        !json_string(text, "type", out->type_text, sizeof(out->type_text)) ||
        !json_i64(text, "created_at", &out->created_at) ||
        !find_key(text, "payload")) {
        return PTC_ERR_BAD_REQUEST;
    }
    out->type = ptc_request_type_from_string(out->type_text);
    if (out->type == PTC_REQUEST_UNKNOWN) {
        return PTC_ERR_UNKNOWN_REQUEST_TYPE;
    }

    switch (out->type) {
    case PTC_REQUEST_OFFLINE_CODE:
    case PTC_REQUEST_PREVIEW_OFFLINE_CODE:
        return json_string(text, "code", out->code, sizeof(out->code)) ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_TODAY_LIMIT:
    case PTC_REQUEST_ADD_TODAY_MINUTES:
        /* Today's quota is a single-day LIMIT: reject 0 and anything the PCTL
           0x44 day slot cannot hold (>1440). Caught at the inbox, a bad value
           can no longer be persisted to today_override and then fail every
           later enforce (LIMIT 0 decodes as BLOCKED; >1440 fails the write). */
        return json_u16(text, "minutes", &out->minutes) &&
            out->minutes >= 1u && out->minutes <= 1440u ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_WEEKLY_TEMPLATE:
        return parse_week_template(text, out->week) ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_HOLIDAY_POLICY:
        return json_bool_required(text, "enabled", &out->holiday_enabled) &&
            parse_named_rule(text, "holiday_rule", &out->holiday_rule) &&
            parse_named_rule(text, "makeup_workday_rule", &out->makeup_workday_rule)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR:
        return json_string(text, "file_name", out->calendar_file_name,
            sizeof(out->calendar_file_name)) &&
            json_string(text, "sha256", out->calendar_sha256,
            sizeof(out->calendar_sha256)) ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR:
        return json_string(text, "option_id", out->calendar_option_id,
            sizeof(out->calendar_option_id)) &&
            json_string(text, "catalog_sha256", out->calendar_catalog_sha256,
            sizeof(out->calendar_catalog_sha256)) ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_SCHEDULED_OVERRIDE:
        if (!json_bool_required(text, "enabled", &out->scheduled_override.enabled)) {
            return PTC_ERR_BAD_REQUEST;
        }
        if (!out->scheduled_override.enabled) {
            out->scheduled_override.start_day_index = 0;
            out->scheduled_override.end_day_index = 0;
            out->scheduled_override.rule.mode = PTC_RULE_MODE_LIMIT;
            out->scheduled_override.rule.minutes = 60;
            return PTC_ERR_OK;
        }
        return json_u16(text, "start_day_index", &out->scheduled_override.start_day_index) &&
            json_u16(text, "end_day_index", &out->scheduled_override.end_day_index) &&
            parse_named_rule(text, "rule", &out->scheduled_override.rule) &&
            ptc_scheduled_override_is_valid(&out->scheduled_override)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_AUTONOMY_POLICY:
        return json_u16(text, "daily_buffer_minutes", &out->autonomy_policy.daily_buffer_minutes) &&
            ptc_autonomy_policy_is_valid(&out->autonomy_policy)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_CREATE_CONFIG_BACKUP:
        return PTC_ERR_OK;
    case PTC_REQUEST_RESTORE_CONFIG_BACKUP:
        return json_u16(text, "groups", &out->config_groups) && out->config_groups > 0 && out->config_groups <= 8191 &&
            json_string(text, "stage_id", out->config_stage_id, sizeof(out->config_stage_id)) &&
            ptc_request_id_is_valid(out->config_stage_id) &&
            json_string(text, "sha256", out->config_sha256, sizeof(out->config_sha256)) && strlen(out->config_sha256) == 64
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_DOCK_POLICY:
        return json_bool_required(text, "force_docked", &out->dock_policy.force_docked) &&
            json_bool_required(text, "undocked_limit_enabled", &out->dock_policy.undocked_limit_enabled) &&
            json_u16(text, "undocked_daily_minutes", &out->dock_policy.undocked_daily_minutes) &&
            out->dock_policy.undocked_daily_minutes <= 1440u ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY:
        return json_u16(text, "expected_day_index", &out->dock_expected_day_index)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_EYE_CARE_POLICY:
        return json_bool_required(text, "enabled", &out->eye_care_policy.enabled) &&
            json_u16(text, "play_minutes", &out->eye_care_policy.play_minutes) &&
            json_u16(text, "rest_minutes", &out->eye_care_policy.rest_minutes) &&
            ptc_eye_care_policy_is_valid(&out->eye_care_policy)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SKIP_EYE_CARE_BREAK:
        return json_u64(text, "break_id", &out->eye_care_break_id) && out->eye_care_break_id != 0
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_BEDTIME_POLICY: {
        char activation[16];
        if (!parse_bedtime_policy(text, &out->bedtime_policy) ||
            !json_string(text, "activation", activation, sizeof(activation))) return PTC_ERR_BAD_REQUEST;
        if (strcmp(activation, "immediate") == 0) out->bedtime_apply_immediately = true;
        else if (strcmp(activation, "next_window") == 0) out->bedtime_apply_immediately = false;
        else return PTC_ERR_BAD_REQUEST;
        return PTC_ERR_OK;
    }
    case PTC_REQUEST_SKIP_BEDTIME:
    case PTC_REQUEST_CLEAR_BEDTIME_SKIP:
        return json_u64(text, "window_instance_id", &out->bedtime_window_instance_id)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_SET_SCHOOL_POLICY: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        bool ok = ptc_school_policy_decode(school_field(payload, "school"), &out->school_policy);
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_SKIP_SCHOOL:
    case PTC_REQUEST_CLEAR_SCHOOL_SKIP: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *window = school_field(school_field(json, "payload"), "window_instance_id");
        bool ok = cJSON_IsNumber(window) && window->valuedouble >= 0 &&
            window->valuedouble < (double)(UINT64_C(1) << 39) &&
            window->valuedouble == (double)(uint64_t)window->valuedouble &&
            ptc_schedule_id_is_school((uint64_t)window->valuedouble);
        if (ok) out->bedtime_window_instance_id = (uint64_t)window->valuedouble;
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_UPSERT_DAILY_PASSCODE: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        const cJSON *id_item = school_field(payload, "id");
        const cJSON *label_item = school_field(payload, "label");
        const cJSON *code_item = school_field(payload, "code");
        const cJSON *minutes_item = school_field(payload, "minutes");
        const cJSON *enabled_item = school_field(payload, "enabled");
        const cJSON *start_item = school_field(payload, "start_day_index");
        const cJSON *end_item = school_field(payload, "end_day_index");
        const cJSON *period_item = school_field(payload, "period");
        const cJSON *interval_item = school_field(payload, "interval_days");
        const cJSON *max_uses_item = school_field(payload, "max_uses");
        const cJSON *day_filter_item = school_field(payload, "day_filter");
        bool ok = false;
        ptc_passcode_init_defaults(&out->passcode);
        ok = cJSON_IsObject(payload) &&
            cJSON_IsNumber(id_item) && id_item->valuedouble >= 0.0 &&
            id_item->valuedouble <= (double)UINT32_MAX &&
            id_item->valuedouble == (double)(uint32_t)id_item->valuedouble &&
            cJSON_IsString(label_item) && cJSON_IsString(code_item) &&
            cJSON_IsBool(enabled_item) &&
            school_number(minutes_item, &out->passcode.minutes) &&
            school_number(start_item, &out->passcode.start_day_index) &&
            school_number(end_item, &out->passcode.end_day_index);
        if (ok && period_item) {
            ok = cJSON_IsString(period_item) &&
                ptc_passcode_period_from_string(period_item->valuestring, &out->passcode.period_kind);
        }
        if (ok && interval_item) {
            ok = school_number(interval_item, &out->passcode.interval_days);
        }
        if (ok && max_uses_item) {
            uint16_t mu = 0u;
            ok = school_number(max_uses_item, &mu) && mu >= 1u && mu <= PTC_PASSCODE_MAX_TOTAL_USES;
            if (ok) out->passcode.max_uses = (uint8_t)mu;
        }
        if (ok && day_filter_item) {
            ok = cJSON_IsString(day_filter_item) &&
                ptc_passcode_day_filter_from_string(day_filter_item->valuestring, &out->passcode.day_filter);
        }
        if (ok) {
            if (out->passcode.period_kind != PTC_PASSCODE_PERIOD_INTERVAL) {
                out->passcode.interval_days = 1u;
            }
            out->passcode.id = (uint32_t)id_item->valuedouble;
            out->passcode.enabled = cJSON_IsTrue(enabled_item);
            if (strlen(label_item->valuestring) < sizeof(out->passcode.label) &&
                strlen(code_item->valuestring) < sizeof(out->passcode.code)) {
                memcpy(out->passcode.label, label_item->valuestring,
                       strlen(label_item->valuestring) + 1u);
                memcpy(out->passcode.code, code_item->valuestring,
                       strlen(code_item->valuestring) + 1u);
                ok = ptc_passcode_item_valid(&out->passcode, false);
            } else {
                ok = false;
            }
        }
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_LOG_ACTIVITY: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        const cJSON *action_item = school_field(payload, "action");
        const cJSON *minutes_item = school_field(payload, "minutes");
        const cJSON *label_item = school_field(payload, "label");
        bool ok = cJSON_IsObject(payload) && cJSON_IsString(action_item);
        if (ok) {
            const char *act = action_item->valuestring;
            ok = strcmp(act, "grant_local_issue") == 0 ||
                 strcmp(act, "grant_device_update") == 0 ||
                 strcmp(act, "grant_secret_update") == 0 ||
                 strcmp(act, "grant_url_update") == 0;
            if (ok) {
                snprintf(out->activity_log.action, sizeof(out->activity_log.action), "%s", act);
            }
        }
        if (ok && minutes_item) {
            ok = school_number(minutes_item, &out->activity_log.minutes) &&
                 out->activity_log.minutes <= PTC_PASSCODE_MAX_MINUTES;
        }
        if (ok && label_item) {
            ok = cJSON_IsString(label_item) &&
                 strlen(label_item->valuestring) < sizeof(out->activity_log.label) &&
                 ptc_passcode_label_valid(label_item->valuestring);
            if (ok) {
                snprintf(out->activity_log.label, sizeof(out->activity_log.label),
                         "%s", label_item->valuestring);
            }
        }
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        const cJSON *id_item = school_field(payload, "id");
        const cJSON *enabled_item = school_field(payload, "enabled");
        bool ok = cJSON_IsObject(payload) &&
            cJSON_IsNumber(id_item) && id_item->valuedouble >= 1.0 &&
            id_item->valuedouble <= (double)UINT32_MAX &&
            id_item->valuedouble == (double)(uint32_t)id_item->valuedouble &&
            cJSON_IsBool(enabled_item);
        if (ok) {
            out->passcode.id = (uint32_t)id_item->valuedouble;
            out->passcode.enabled = cJSON_IsTrue(enabled_item);
        }
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_DELETE_DAILY_PASSCODE: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        const cJSON *id_item = school_field(payload, "id");
        bool ok = cJSON_IsObject(payload) &&
            cJSON_IsNumber(id_item) && id_item->valuedouble >= 1.0 &&
            id_item->valuedouble <= (double)UINT32_MAX &&
            id_item->valuedouble == (double)(uint32_t)id_item->valuedouble;
        if (ok) out->passcode.id = (uint32_t)id_item->valuedouble;
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_ISSUE_OFFLINE_CODE: {
        cJSON *json = cJSON_ParseWithOpts(text, NULL, true);
        const cJSON *payload = school_field(json, "payload");
        const cJSON *day_item = school_field(payload, "day_index");
        const cJSON *min_item = school_field(payload, "minutes");
        const cJSON *count_item = school_field(payload, "count");
        uint16_t count_val = 1u;
        uint16_t minutes = 0u;
        bool ok = cJSON_IsObject(payload) &&
            school_number(day_item, &out->issue_offline_code.day_index) &&
            out->issue_offline_code.day_index >= 1u &&
            school_number(min_item, &minutes) &&
            ((minutes >= 1u && minutes <= 4u) ||
             (minutes >= 5u && minutes <= 120u && (minutes % 5u) == 0u) ||
             minutes == 150u || minutes == 180u || minutes == 210u || minutes == 240u);
        if (ok && count_item) {
            ok = school_number(count_item, &count_val) &&
                 count_val >= 1u && count_val <= PTC_ISSUE_OFFLINE_CODE_MAX_COUNT;
        }
        if (ok) {
            out->issue_offline_code.minutes = minutes;
            out->issue_offline_code.count = (uint8_t)count_val;
        }
        cJSON_Delete(json);
        return ok ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    }
    case PTC_REQUEST_DISABLE_BEDTIME:
        return PTC_ERR_OK;
    case PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS:
        return json_bool_required(text, "official_setting_confirmed", &out->bedtime_official_setting_confirmed) &&
            json_bool_required(text, "overlay_risk_accepted", &out->bedtime_overlay_risk_accepted) &&
            json_u16(text, "confirmation_version", &out->bedtime_confirmation_version) &&
            json_string(text, "environment_fingerprint", out->environment_fingerprint,
                sizeof(out->environment_fingerprint))
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_OVERLAY_READY:
        return json_string(text, "release_id", out->overlay_release_id, sizeof(out->overlay_release_id)) &&
            json_string(text, "boot_id", out->overlay_boot_id, sizeof(out->overlay_boot_id)) &&
            json_string(text, "environment_fingerprint", out->environment_fingerprint,
                sizeof(out->environment_fingerprint))
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_COMPLETE_SETUP:
    case PTC_REQUEST_RETRY_SETUP_RELEASE:
    case PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT:
    case PTC_REQUEST_STATUS:
    case PTC_REQUEST_DISABLE_TODAY_LIMIT:
    case PTC_REQUEST_RESTORE_TODAY_POLICY:
    case PTC_REQUEST_CLEAR_REDEMPTION_HISTORY:
    case PTC_REQUEST_CLAIM_DAILY_BUFFER:
    case PTC_REQUEST_CLEAR_ACTIVITY_HISTORY:
        return PTC_ERR_OK;
#ifdef PLAYWISE_DEVICE_LAB
    case PTC_REQUEST_LAB_SESSION_START:
        snprintf(out->lab_mode, sizeof(out->lab_mode), "full");
        if (find_key(text, "mode") &&
            (!json_string(text, "mode", out->lab_mode, sizeof(out->lab_mode)) ||
             !lab_mode_is_valid(out->lab_mode))) return PTC_ERR_BAD_REQUEST;
        if (find_key(text, "campaign_id")) {
            if (!json_string(text, "campaign_id", out->campaign_id, sizeof(out->campaign_id)) ||
                !ptc_request_id_is_valid(out->campaign_id) ||
                !json_string(text, "campaign_slot", out->campaign_slot, sizeof(out->campaign_slot)) ||
                !lab_campaign_slot_is_valid(out->campaign_slot) ||
                !json_string(text, "game_slot", out->game_slot, sizeof(out->game_slot)) ||
                !lab_game_slot_is_valid(out->game_slot) ||
                !json_string(text, "official_pause_expected", out->official_pause_expected,
                    sizeof(out->official_pause_expected)) ||
                !lab_pause_expectation_is_valid(out->official_pause_expected) ||
                !json_bool_optional(text, "context_confirmed", false, &out->context_confirmed) ||
                !out->context_confirmed) return PTC_ERR_BAD_REQUEST;
        }
        return PTC_ERR_OK;
    case PTC_REQUEST_LAB_SESSION_STATUS:
    case PTC_REQUEST_LAB_SESSION_RESTORE:
    case PTC_REQUEST_LAB_CAMPAIGN_STATUS:
    case PTC_REQUEST_LAB_CAMPAIGN_ABANDON:
        return PTC_ERR_OK;
    case PTC_REQUEST_LAB_CAMPAIGN_START:
        return json_string(text, "original_pause_state", out->original_pause_state,
            sizeof(out->original_pause_state)) && lab_pause_state_is_valid(out->original_pause_state)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_LAB_PHASE_START:
        return json_string(text, "phase", out->phase, sizeof(out->phase)) && lab_phase_is_valid(out->phase)
            ? PTC_ERR_OK : PTC_ERR_BAD_REQUEST;
    case PTC_REQUEST_LAB_OBSERVATION:
        if (!json_string(text, "observation", out->observation, sizeof(out->observation)) ||
            !lab_observation_is_valid(out->observation)) return PTC_ERR_BAD_REQUEST;
        snprintf(out->runtime_effect, sizeof(out->runtime_effect), "unsure");
        if (find_key(text, "runtime_effect") &&
            (!json_string(text, "runtime_effect", out->runtime_effect, sizeof(out->runtime_effect)) ||
             !lab_runtime_effect_is_valid(out->runtime_effect))) return PTC_ERR_BAD_REQUEST;
        return PTC_ERR_OK;
    case PTC_REQUEST_LAB_SELFDRIVE_START:
        /* The self-driver only covers machine-decidable scenarios; default to
           the fully autonomous timer-activation A/B mode. A campaign context is
           never accepted here -- authoritative campaigns stay human-attested. */
        snprintf(out->lab_mode, sizeof(out->lab_mode), "timer_activation_ab");
        if (find_key(text, "mode") &&
            (!json_string(text, "mode", out->lab_mode, sizeof(out->lab_mode)) ||
             !lab_mode_is_valid(out->lab_mode))) return PTC_ERR_BAD_REQUEST;
        return PTC_ERR_OK;
#endif
    case PTC_REQUEST_UNKNOWN:
    default:
        return PTC_ERR_UNKNOWN_REQUEST_TYPE;
    }
}
