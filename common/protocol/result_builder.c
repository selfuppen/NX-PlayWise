#include "result_builder.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
        if (*after == ':') {
            return match;
        }
        match += strlen(pattern);
    }
    return NULL;
}

static bool has_key(const char *text, const char *key)
{
    return find_key(text, key) != NULL;
}

static bool json_string_equals(const char *text, const char *key, const char *expected)
{
    const char *pos = find_key(text, key);
    const char *start;
    const char *end;
    size_t expected_len = strlen(expected);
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
    return end && (size_t)(end - start) == expected_len && strncmp(start, expected, expected_len) == 0;
}

static bool json_i64_present(const char *text, const char *key)
{
    const char *pos = find_key(text, key);
    char *endptr;
    if (!pos) {
        return false;
    }
    pos = strchr(pos + strlen(key) + 2, ':');
    if (!pos) {
        return false;
    }
    pos = skip_ws(pos + 1);
    (void)strtoll(pos, &endptr, 10);
    return endptr != pos;
}

static bool json_bool_present(const char *text, const char *key)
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
    return strncmp(pos, "true", 4) == 0 || strncmp(pos, "false", 5) == 0;
}

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}

static size_t append_fmt(char *out, size_t size, size_t used, const char *fmt, ...)
{
    va_list args;
    int written;
    if (used >= size) return size;
    va_start(args, fmt);
    written = vsnprintf(out + used, size - used, fmt, args);
    va_end(args);
    if (written < 0) return size;
    return (size_t)written >= size - used ? size : used + (size_t)written;
}

static size_t append_school_window(char *out, size_t size, size_t used, const char *key, PtcScheduleWindow window)
{
    if (!window.active) return append_fmt(out, size, used, ",\"%s\":null", key);
    return append_fmt(out, size, used, ",\"%s\":{\"id\":%llu,\"day\":%u,\"start\":%u,\"end\":%u}",
        key, (unsigned long long)window.window_instance_id, window.start_day_index,
        window.start_minute, window.end_minute);
}

static void append_school(char *out, size_t size, const PtcSchoolStatus *school)
{
    size_t used = strlen(out);
    used = append_fmt(out, size, used, "\"school\":{\"enabled\":%s,\"forecast\":[%u,%u,%u,%u,%u,%u,%u]",
        json_bool(school->enabled), school->forecast_count[0], school->forecast_count[1], school->forecast_count[2],
        school->forecast_count[3], school->forecast_count[4], school->forecast_count[5], school->forecast_count[6]);
    used = append_school_window(out, size, used, "current", school->current);
    used = append_school_window(out, size, used, "next", school->next);
    used = append_school_window(out, size, used, "skipped", school->skipped);
    (void)append_fmt(out, size, used, "},");
}

static void append_state(char *out, size_t out_size, const PtcResultState *state)
{
    size_t used = 0;
    unsigned int i;
    char eye_usage[256] = "";
    char dock_usage[224] = "";
    char history[400] = "";
    char clock[160] = "";
    if (state->local_clock_available)
        (void)snprintf(clock, sizeof(clock),
            "\"clock\":{\"day_index\":%u,\"second_of_day\":%lu,\"captured_at\":%lld},",
            state->day_index, (unsigned long)state->local_second_of_day,
            (long long)state->local_clock_captured_at);
    if (state->usage_direct_present)
        (void)snprintf(history, sizeof(history),
            ",\"direct\":{\"source\":\"pctl_1952\",\"scope\":\"console_usable_time\",\"coverage\":\"partial\","
            "\"known_days_7\":%u,\"consumed_minutes_7\":%lu,\"known_days_30\":%u,\"consumed_minutes_30\":%lu,"
            "\"last_captured_at\":%lld,\"last_observed_at\":%lld,\"latest_available\":%s}",
            state->usage_direct_days_7, (unsigned long)state->usage_direct_minutes_7,
            state->usage_direct_days_30, (unsigned long)state->usage_direct_minutes_30,
            (long long)state->usage_last_captured_at, (long long)state->usage_last_observed_at,
            json_bool(state->usage_latest_available));
    if (state->eye_care_usage_source && strcmp(state->eye_care_usage_source, "pctl_1952") == 0)
        (void)snprintf(eye_usage, sizeof(eye_usage),
            ",\"usage_source\":\"pctl_1952\",\"usage_quality\":\"%s\","
            "\"used_ns\":\"%llu\",\"usage_captured_at\":%lld",
            state->eye_care_usage_quality ? state->eye_care_usage_quality : "unknown",
            (unsigned long long)state->eye_care_used_ns, (long long)state->eye_care_usage_captured_at);
    if (state->dock_usage_source && strcmp(state->dock_usage_source, "pctl_1952") == 0)
        (void)snprintf(dock_usage, sizeof(dock_usage),
            ",\"usage_source\":\"pctl_1952\",\"usage_quality\":\"%s\",\"usage_captured_at\":%lld",
            state->dock_usage_quality ? state->dock_usage_quality : "unknown",
            (long long)state->dock_usage_captured_at);
    while (out[used] != '\0' && used < out_size) {
        ++used;
    }
    (void)snprintf(
        out + used,
        out_size > used ? out_size - used : 0,
        "\"state\":{\"day_index\":%u,%s\"restriction_enabled_available\":%s,\"restriction_enabled\":%s,"
        "\"temporary_unlocked_available\":%s,\"temporary_unlocked\":%s,"
        "\"limited_today\":%d,\"blocked_today\":%d,"
        "\"unrestricted_today\":%d,\"remaining_available\":%s,\"remaining_minutes\":%lld,"
        "\"played_minutes_available\":%s,\"played_minutes\":%lld,"
        "\"play_timer_enabled\":%d,\"restricted_now\":%d,"
        "\"rule_source\":\"%s\",\"calendar_covered\":%s,\"calendar_day_type\":\"%s\",\"calendar_update_warning\":%s,"
        "\"calendar_option_id\":\"%s\",\"calendar_source\":\"%s\",",
        state->day_index,
        clock,
        json_bool(state->restriction_enabled_available),
        json_bool(state->restriction_enabled),
        json_bool(state->temporary_unlocked_available),
        json_bool(state->temporary_unlocked),
        state->limited_today,
        state->blocked_today,
        state->unrestricted_today,
        json_bool(state->remaining_available),
        (long long)state->remaining_minutes,
        json_bool(state->played_minutes_available),
        (long long)state->played_minutes,
        state->play_timer_enabled,
        state->restricted_now,
        state->rule_source ? state->rule_source : "weekly",
        json_bool(state->calendar_covered),
        state->calendar_day_type ? state->calendar_day_type : "ordinary",
        json_bool(state->calendar_update_warning),
        state->calendar_option_id ? state->calendar_option_id : "builtin-cn",
        state->calendar_source ? state->calendar_source : "builtin");
    used = strlen(out);
    if (state->usage_supported) {
        (void)snprintf(out + used, out_size > used ? out_size - used : 0,
            "\"usage\":{\"source\":\"pctl_1952\",\"scope\":\"console_usable_time\","
            "\"available\":%s,\"total_ns\":\"%llu\",\"captured_at\":%lld,\"ipc_result\":%lu},"
            "\"signed_remaining_ns_available\":%s,\"signed_remaining_ns\":\"%lld\",",
            json_bool(state->usage_available), (unsigned long long)state->usage_ns,
            (long long)state->usage_captured_at, (unsigned long)state->usage_result,
            json_bool(state->signed_remaining_ns_available), (long long)state->signed_remaining_ns);
        used = strlen(out);
    }
    if (state->school.available) append_school(out, out_size, &state->school);
    used = strlen(out);
    (void)snprintf(out + used, out_size > used ? out_size - used : 0, "\"forecast\":[");
    for (i = 0; i < PTC_RESULT_FORECAST_DAYS; ++i) {
        used = strlen(out);
        (void)snprintf(out + used, out_size > used ? out_size - used : 0,
            "%s{\"day_index\":%u,\"mode\":%d,\"minutes\":%u,\"rule_source\":\"%s\",\"calendar_covered\":%s}",
            i == 0 ? "" : ",",
            state->forecast[i].day_index,
            state->forecast[i].mode,
            state->forecast[i].minutes,
            state->forecast[i].rule_source ? state->forecast[i].rule_source : "weekly",
            json_bool(state->forecast[i].calendar_covered));
    }
    used = strlen(out);
    (void)snprintf(out + used, out_size > used ? out_size - used : 0,
        "],\"autonomy\":{\"daily_buffer_minutes\":%u,\"claimed_today\":%s,"
        "\"available\":%s,\"reason\":\"%s\"},"
        "\"usage_summary\":{\"available\":%s,\"known_days_7\":%u,"
        "\"consumed_minutes_7\":%lu,\"known_days_30\":%u,\"consumed_minutes_30\":%lu%s},"
        "\"bedtime\":{\"enabled\":%s,\"active\":%s,\"skipped\":%s,"
        "\"window_instance_id\":%llu,\"start_day_index\":%u,\"start_minute\":%u,"
        "\"end_minute\":%u,\"source\":\"%s\",\"next_available\":%s,"
        "\"next_start_day_index\":%u,\"next_start_minute\":%u,\"next_end_minute\":%u,"
        "\"next_window_instance_id\":%llu,"
        "\"skipped_window\":{\"available\":%s,\"window_instance_id\":%llu,"
        "\"start_day_index\":%u,\"start_minute\":%u,\"end_minute\":%u,\"source\":\"%s\"},"
        "\"official_setting_confirmed\":%s,"
        "\"overlay_verified\":%s,\"recovery_phase\":\"%s\"},"
        "\"eye_care\":{\"enabled\":%s,\"play_minutes\":%u,\"rest_minutes\":%u,"
        "\"phase\":\"%s\",\"used_minutes\":%u,\"rest_remaining_seconds\":%lld,"
        "\"break_id\":%llu,\"unlimited_capped\":%s%s},"
        "\"dock\":{\"available\":%s,\"force_docked\":%s,\"undocked_limit_enabled\":%s,"
        "\"undocked_daily_minutes\":%u,\"operation_mode\":\"%s\","
        "\"dock_supported_available\":%s,\"dock_supported\":%s,\"usage_available\":%s,"
        "\"used_minutes\":%u,\"remaining_minutes\":%u,\"waived_today\":%s,\"unlimited_capped\":%s%s},"
        "\"restriction_reasons\":{\"bedtime\":%s,\"daily_allowance\":%s,\"eye_care\":%s,\"dock\":%s,\"school\":%s}}",
        state->daily_buffer_minutes,
        json_bool(state->daily_buffer_claimed),
        json_bool(state->daily_buffer_available),
        state->daily_buffer_reason ? state->daily_buffer_reason : "disabled",
        json_bool(state->usage_summary_available),
        state->usage_known_days_7,
        (unsigned long)state->usage_consumed_minutes_7,
        state->usage_known_days_30,
        (unsigned long)state->usage_consumed_minutes_30,
        history,
        json_bool(state->bedtime_enabled), json_bool(state->bedtime_active),
        json_bool(state->bedtime_skipped), (unsigned long long)state->bedtime_window_instance_id,
        state->bedtime_start_day_index, state->bedtime_start_minute, state->bedtime_end_minute,
        state->bedtime_source ? state->bedtime_source : "weekly",
        json_bool(state->bedtime_next_available), state->bedtime_next_start_day_index,
        state->bedtime_next_start_minute, state->bedtime_next_end_minute,
        (unsigned long long)state->bedtime_next_window_instance_id,
        json_bool(state->bedtime_skipped_window_available),
        (unsigned long long)state->bedtime_skipped_window_instance_id,
        state->bedtime_skipped_start_day_index, state->bedtime_skipped_start_minute,
        state->bedtime_skipped_end_minute,
        state->bedtime_skipped_source ? state->bedtime_skipped_source : "weekly",
        json_bool(state->bedtime_official_setting_confirmed),
        json_bool(state->bedtime_overlay_verified),
        state->bedtime_recovery_phase ? state->bedtime_recovery_phase : "idle",
        json_bool(state->eye_care_enabled), state->eye_care_play_minutes,
        state->eye_care_rest_minutes, state->eye_care_phase ? state->eye_care_phase : "off",
        state->eye_care_used_minutes, (long long)state->eye_care_rest_remaining_seconds,
        (unsigned long long)state->eye_care_break_id,
        json_bool(state->eye_care_unlimited_capped),
        eye_usage,
        json_bool(state->dock_available), json_bool(state->force_docked),
        json_bool(state->undocked_limit_enabled), state->undocked_daily_minutes,
        state->operation_mode ? state->operation_mode : "unknown",
        json_bool(state->dock_supported_available), json_bool(state->dock_supported),
        json_bool(state->undocked_usage_available), state->undocked_used_minutes,
        state->undocked_remaining_minutes, json_bool(state->dock_waived_today),
        json_bool(state->dock_unlimited_capped),
        dock_usage,
        json_bool(state->bedtime_active && !state->bedtime_skipped),
        json_bool(state->daily_restriction_active),
        json_bool(state->eye_care_enabled && state->eye_care_phase && strcmp(state->eye_care_phase, "resting") == 0),
        json_bool(state->dock_restriction_active), json_bool(state->school.current.active));
}

void ptc_result_state_default(PtcResultState *state, uint16_t day_index)
{
    unsigned int i;
    state->day_index = day_index;
    state->local_clock_available = false;
    state->local_second_of_day = 0;
    state->local_clock_captured_at = 0;
    state->restriction_enabled_available = false;
    state->restriction_enabled = false;
    state->temporary_unlocked_available = false;
    state->temporary_unlocked = false;
    state->limited_today = -1;
    state->blocked_today = -1;
    state->unrestricted_today = -1;
    state->remaining_available = false;
    state->remaining_minutes = -1;
    state->played_minutes_available = false;
    state->played_minutes = -1;
    state->usage_supported = false;
    state->usage_available = false;
    state->usage_ns = 0;
    state->usage_captured_at = 0;
    state->usage_result = 0;
    state->signed_remaining_ns_available = false;
    state->signed_remaining_ns = 0;
    state->play_timer_enabled = -1;
    state->restricted_now = -1;
    state->rule_source = "weekly";
    state->calendar_covered = false;
    state->calendar_day_type = "ordinary";
    state->calendar_update_warning = false;
    state->calendar_option_id = "builtin-cn";
    state->calendar_source = "builtin";
    for (i = 0; i < PTC_RESULT_FORECAST_DAYS; ++i) {
        state->forecast[i].day_index = (uint16_t)(day_index + i);
        state->forecast[i].mode = 1;
        state->forecast[i].minutes = 0;
        state->forecast[i].rule_source = "weekly";
        state->forecast[i].calendar_covered = false;
    }
    state->daily_buffer_minutes = 0;
    state->daily_buffer_claimed = false;
    state->daily_buffer_available = false;
    state->daily_buffer_reason = "disabled";
    state->usage_summary_available = false;
    state->usage_known_days_7 = 0;
    state->usage_consumed_minutes_7 = 0;
    state->usage_known_days_30 = 0;
    state->usage_consumed_minutes_30 = 0;
    state->usage_direct_present = false;
    state->usage_direct_days_7 = state->usage_direct_days_30 = 0;
    state->usage_direct_minutes_7 = state->usage_direct_minutes_30 = 0;
    state->usage_last_captured_at = state->usage_last_observed_at = 0;
    state->usage_latest_available = false;
    state->bedtime_enabled = false;
    state->bedtime_active = false;
    state->bedtime_skipped = false;
    state->bedtime_window_instance_id = 0;
    state->bedtime_start_day_index = 0;
    state->bedtime_start_minute = 0;
    state->bedtime_end_minute = 0;
    state->bedtime_source = "weekly";
    state->bedtime_next_available = false;
    state->bedtime_next_start_day_index = 0;
    state->bedtime_next_start_minute = 0;
    state->bedtime_next_end_minute = 0;
    state->bedtime_next_window_instance_id = 0;
    state->bedtime_skipped_window_available = false;
    state->bedtime_skipped_window_instance_id = 0;
    state->bedtime_skipped_start_day_index = 0;
    state->bedtime_skipped_start_minute = 0;
    state->bedtime_skipped_end_minute = 0;
    state->bedtime_skipped_source = "weekly";
    state->bedtime_official_setting_confirmed = false;
    state->bedtime_overlay_verified = false;
    state->bedtime_recovery_phase = "idle";
    state->school = (PtcSchoolStatus){0};
    state->daily_restriction_active = false;
    state->eye_care_enabled = false;
    state->eye_care_play_minutes = 40;
    state->eye_care_rest_minutes = 10;
    state->eye_care_phase = "off";
    state->eye_care_used_minutes = 0;
    state->eye_care_rest_remaining_seconds = 0;
    state->eye_care_break_id = 0;
    state->eye_care_unlimited_capped = false;
    state->eye_care_usage_source = "allowance_remaining";
    state->eye_care_usage_quality = "legacy_estimate";
    state->eye_care_used_ns = 0;
    state->eye_care_usage_captured_at = 0;
    state->dock_available = false;
    state->force_docked = false;
    state->undocked_limit_enabled = false;
    state->undocked_daily_minutes = 30;
    state->operation_mode = "unknown";
    state->dock_supported_available = false;
    state->dock_supported = false;
    state->undocked_usage_available = false;
    state->undocked_used_minutes = 0;
    state->undocked_remaining_minutes = 0;
    state->dock_waived_today = false;
    state->dock_restriction_active = false;
    state->dock_unlimited_capped = false;
    state->dock_usage_source = "allowance_remaining";
    state->dock_usage_quality = "legacy_estimate";
    state->dock_usage_captured_at = 0;
}

PtcErrorCode ptc_result_validate(const char *text)
{
    bool ok_status;
    bool error_status;
    if (!text || strchr(text, '{') == NULL || strchr(text, '}') == NULL) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (!json_i64_present(text, "version") ||
        !has_key(text, "request_id") ||
        !has_key(text, "type") ||
        !has_key(text, "status") ||
        !json_i64_present(text, "completed_at")) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (!has_key(text, "state") ||
        !json_i64_present(text, "day_index") ||
        !json_i64_present(text, "limited_today") ||
        !json_i64_present(text, "blocked_today") ||
        !json_i64_present(text, "unrestricted_today") ||
        !json_bool_present(text, "remaining_available") ||
        !json_i64_present(text, "remaining_minutes") ||
        !json_i64_present(text, "play_timer_enabled") ||
        !json_i64_present(text, "restricted_now")) {
        return PTC_ERR_BAD_REQUEST;
    }
    ok_status = json_string_equals(text, "status", "ok");
    error_status = json_string_equals(text, "status", "error");
    if (!ok_status && !error_status) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (error_status &&
        (!has_key(text, "error") ||
            !json_i64_present(text, "code") ||
            !has_key(text, "reason") ||
            !has_key(text, "message"))) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (ok_status && json_string_equals(text, "type", "preview_offline_code") &&
        (!has_key(text, "preview") ||
            !json_i64_present(text, "grant_minutes") ||
            !json_bool_present(text, "remaining_after_available") ||
            !json_i64_present(text, "remaining_after_minutes") ||
            !json_i64_present(text, "effective_add_minutes") ||
            !json_bool_present(text, "capped") ||
            !json_bool_present(text, "converts_unlimited_to_limited"))) {
        return PTC_ERR_BAD_REQUEST;
    }
    if (ok_status && json_string_equals(text, "type", "issue_offline_code") &&
        (!has_key(text, "issued") ||
            !json_i64_present(text, "day_index") ||
            !json_i64_present(text, "minutes") ||
            !has_key(text, "codes") ||
            !json_i64_present(text, "issued_count") ||
            !json_i64_present(text, "remaining_nonces"))) {
        return PTC_ERR_BAD_REQUEST;
    }
    return PTC_ERR_OK;
}

int ptc_result_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const char *mode,
    bool dry_run,
    const PtcResultState *state,
    int64_t completed_at)
{
    int written = snprintf(
        out,
        out_size,
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"status\":\"ok\",",
        request_id,
        request_type);
    (void)mode;
    (void)dry_run;
    if (written < 0 || (size_t)written >= out_size) {
        return -1;
    }
    append_state(out, out_size, state);
    size_t used = strlen(out);
    written = (int)snprintf(out + used, out_size - used, ",\"completed_at\":%lld}\n", (long long)completed_at);
    return written < 0 || (size_t)written >= out_size - used ? -1 : 0;
}

int ptc_result_preview_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const PtcResultState *state,
    const PtcOfflineCodePreview *preview,
    int64_t completed_at)
{
    int written;
    size_t used;
    if (!out || !request_id || !request_type || !state || !preview) return -1;
    written = snprintf(
        out,
        out_size,
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"status\":\"ok\",",
        request_id,
        request_type);
    if (written < 0 || (size_t)written >= out_size) return -1;
    append_state(out, out_size, state);
    used = strlen(out);
    if (preview->is_passcode) {
        char safe_label[sizeof(preview->passcode_label)];
        size_t i = 0;
        size_t o = 0;
        while (preview->passcode_label[i] && o + 1u < sizeof(safe_label)) {
            unsigned char ch = (unsigned char)preview->passcode_label[i++];
            if (ch >= 0x20u && ch != 0x7fu && ch != '"' && ch != '\\') {
                safe_label[o++] = (char)ch;
            }
        }
        safe_label[o] = '\0';
        written = snprintf(
            out + used,
            out_size - used,
            ",\"preview\":{\"grant_minutes\":%u,\"remaining_after_available\":%s,"
            "\"remaining_after_minutes\":%lld,\"effective_add_minutes\":%u,"
            "\"capped\":%s,\"converts_unlimited_to_limited\":%s,"
            "\"source\":\"passcode\",\"passcode_label\":\"%s\","
            "\"passcode_used_count\":%u,\"passcode_max_uses\":%u},\"completed_at\":%lld}\n",
            preview->grant_minutes,
            json_bool(preview->remaining_after_available),
            (long long)preview->remaining_after_minutes,
            preview->effective_add_minutes,
            json_bool(preview->capped),
            json_bool(preview->converts_unlimited_to_limited),
            safe_label,
            (unsigned int)preview->passcode_used_count,
            (unsigned int)preview->passcode_max_uses,
            (long long)completed_at);
    } else {
        written = snprintf(
            out + used,
            out_size - used,
            ",\"preview\":{\"grant_minutes\":%u,\"remaining_after_available\":%s,"
            "\"remaining_after_minutes\":%lld,\"effective_add_minutes\":%u,"
            "\"capped\":%s,\"converts_unlimited_to_limited\":%s,"
            "\"source\":\"offline_token\"},\"completed_at\":%lld}\n",
            preview->grant_minutes,
            json_bool(preview->remaining_after_available),
            (long long)preview->remaining_after_minutes,
            preview->effective_add_minutes,
            json_bool(preview->capped),
            json_bool(preview->converts_unlimited_to_limited),
            (long long)completed_at);
    }
    return written < 0 || (size_t)written >= out_size - used ? -1 : 0;
}

int ptc_result_issued_codes_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const PtcResultState *state,
    const PtcIssuedOfflineCodes *issued,
    int64_t completed_at)
{
    int written;
    size_t used;
    uint8_t i;
    if (!out || !request_id || !request_type || !state || !issued ||
        issued->count < 1u || issued->count > PTC_RESULT_ISSUED_CODES_MAX) return -1;
    written = snprintf(
        out,
        out_size,
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"status\":\"ok\",",
        request_id,
        request_type);
    if (written < 0 || (size_t)written >= out_size) return -1;
    append_state(out, out_size, state);
    used = strlen(out);
    used = append_fmt(out, out_size, used,
        ",\"issued\":{\"day_index\":%u,\"minutes\":%u,\"codes\":[",
        (unsigned int)issued->day_index, (unsigned int)issued->minutes);
    for (i = 0; i < issued->count; ++i) {
        used = append_fmt(out, out_size, used, "%s\"%.8s\"", i == 0u ? "" : ",", issued->codes[i]);
    }
    used = append_fmt(out, out_size, used,
        "],\"issued_count\":%u,\"remaining_nonces\":%u,\"max_add_minutes\":%u},\"completed_at\":%lld}\n",
        (unsigned int)issued->issued_count,
        (unsigned int)issued->remaining_nonces,
        (unsigned int)issued->max_add_minutes,
        (long long)completed_at);
    return used >= out_size ? -1 : 0;
}

int ptc_result_error_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const char *mode,
    bool dry_run,
    PtcErrorCode error,
    const PtcResultState *state,
    int64_t completed_at)
{
    int written = snprintf(
        out,
        out_size,
        "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"status\":\"error\","
        "\"error\":{\"code\":%d,\"reason\":\"%s\","
        "\"message\":\"%s\"},",
        request_id,
        request_type,
        (int)error,
        ptc_error_reason(error),
        ptc_error_message_zh(error));
    (void)mode;
    (void)dry_run;
    if (written < 0 || (size_t)written >= out_size) {
        return -1;
    }
    append_state(out, out_size, state);
    size_t used = strlen(out);
    written = (int)snprintf(out + used, out_size - used, ",\"completed_at\":%lld}\n", (long long)completed_at);
    return written < 0 || (size_t)written >= out_size - used ? -1 : 0;
}
