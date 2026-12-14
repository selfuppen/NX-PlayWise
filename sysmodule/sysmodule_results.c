#include "sysmodule_internal.h"
#include "../common/protocol/ipc_protocol.h"

static int64_t result_remaining_minutes(const PtcPctlStatus *status)
{
    return status->remaining_available ? (int64_t)status->remaining_minutes : -1;
}

int64_t result_played_minutes(const PtcPctlStatus *status)
{
    if (status->played_minutes_available) {
        return (int64_t)status->played_minutes;
    }
    if (!status->limited_today || !status->configured_minutes_available || !status->remaining_available) {
        return -1;
    }
    return status->configured_minutes > status->remaining_minutes
        ? (int64_t)(status->configured_minutes - status->remaining_minutes)
        : 0;
}

static int result_observed_bool(bool available, bool value)
{
    return available ? (value ? 1 : 0) : -1;
}

void result_state_from_pctl(
    PtcResultState *state,
    uint16_t day_index,
    const PtcPctlStatus *status)
{
    ptc_result_state_default(state, day_index);
    state->restriction_enabled_available = status->restriction_enabled_available;
    state->restriction_enabled = status->restriction_enabled;
    state->temporary_unlocked_available = status->temporary_unlocked_available;
    state->temporary_unlocked = status->temporary_unlocked;
    state->limited_today = status->limited_today ? 1 : 0;
    state->blocked_today = status->blocked_today ? 1 : 0;
    state->unrestricted_today = status->unrestricted_today ? 1 : 0;
    state->remaining_available = status->remaining_available;
    state->remaining_minutes = result_remaining_minutes(status);
    state->played_minutes = result_played_minutes(status);
    state->played_minutes_available = state->played_minutes >= 0;
    state->usage_supported = status->usage_supported;
    state->usage_available = status->usage_available && status->usage_day_index == day_index;
    state->usage_ns = state->usage_available ? status->usage_ns : 0;
    state->usage_captured_at = state->usage_available ? status->usage_captured_at : 0;
    state->usage_result = status->usage_result;
    state->signed_remaining_ns_available = status->signed_remaining_ns_available;
    state->signed_remaining_ns = status->signed_remaining_ns;
    if (status->usage_supported) {
        /* Display uses the independent counter; grants, health policies and
           history validate their own precision, freshness and epoch contracts. */
        state->played_minutes_available = state->usage_available;
        state->played_minutes = state->usage_available
            ? (int64_t)(state->usage_ns / UINT64_C(60000000000)) : -1;
    }
    state->play_timer_enabled = result_observed_bool(
        status->play_timer_enabled_available, status->play_timer_enabled);
    state->restricted_now = result_observed_bool(
        status->restricted_now_available, status->restricted_now);
}

bool write_result(PtcSysmodule *sysmodule, const char *request_id, const char *json)
{
    char path[320];
    if (!ptc_request_id_is_valid(request_id)) return false;
    snprintf(path, sizeof(path), "%s/results/%s.json", sysmodule->app_root, request_id);
    return sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, json);
}

static bool write_result_with_setup(
    PtcSysmodule *sysmodule,
    const char *request_id,
    const char *base,
    bool commits_recovery)
{
    PtcSetupState setup;
    PtcRuntimeState runtime_state;
    char json[PTC_IPC_MAX_RESULT_SIZE];
    char path[320];
    char text[1024];
    char disable_reason[48] = "";
    char hos[32] = "";
    char atmosphere_version[32] = "";
    char model[32] = "";
    bool atmosphere = false;
    bool environment_available = false;
    bool recovery_active;
    bool disable_present;
    char recent[4096] = "";
    char recent_json[4098] = "";
    const char *completed_at;
    if (!load_setup_state(sysmodule, &setup) || !load_state(sysmodule, &runtime_state)) return false;
    join_path(path, sizeof(path), sysmodule->app_root, "flags/disable.flag");
    disable_present = sysmodule->storage->vtable->exists(sysmodule->storage, path);
    if (sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, sizeof(text))) {
        size_t length = strcspn(text, "\r\n");
        if (length >= sizeof(disable_reason)) length = sizeof(disable_reason) - 1;
        memcpy(disable_reason, text, length);
        disable_reason[length] = '\0';
    }
    join_path(path, sizeof(path), sysmodule->app_root, "environment.json");
    if (sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, sizeof(text))) {
        (void)json_bool_value(text, "read_ok", &environment_available);
        (void)json_string(text, "hos", hos, sizeof(hos));
        (void)json_string(text, "model", model, sizeof(model));
        (void)json_bool_value(text, "atmosphere", &atmosphere);
        (void)json_string(text, "atmosphere_version", atmosphere_version, sizeof(atmosphere_version));
    }
    join_path(path, sizeof(path), sysmodule->app_root, "recovery/active/meta.json");
    recovery_active = sysmodule->storage->vtable->exists(sysmodule->storage, path);
    if (recovery_active && commits_recovery) {
        /* The result is the commit record for this transaction. Keep the
           recovery files until that record is durable, but do not expose the
           about-to-be-cleared transaction as pending work to the client. */
        recovery_active = false;
    }
    join_path(path, sizeof(path), sysmodule->app_root, "support/recent-events.jsonl");
    if (sysmodule->storage->vtable->read_text(sysmodule->storage, path, recent, sizeof(recent))) {
        char *cursor = recent;
        bool first = true;
        snprintf(recent_json, sizeof(recent_json), "[");
        while (*cursor) {
            char *newline = strchr(cursor, '\n');
            /* A cut JSONL tail is not a complete event and cannot enter JSON. */
            if (!newline) break;
            *newline = '\0';
            if (*cursor) {
                strncat(recent_json, first ? "" : ",", sizeof(recent_json) - strlen(recent_json) - 1);
                strncat(recent_json, cursor, sizeof(recent_json) - strlen(recent_json) - 1);
                first = false;
            }
            if (!newline) break;
            cursor = newline + 1;
        }
        strncat(recent_json, "]", sizeof(recent_json) - strlen(recent_json) - 1);
    } else snprintf(recent_json, sizeof(recent_json), "[]");
    completed_at = strstr(base, "\"completed_at\"");
    if (!completed_at) return false;
    int written = snprintf(json, sizeof(json),
        "%.*s\"setup\":{\"phase\":\"%s\",\"compatibility_status\":\"%s\",\"restriction_cleared\":%s,"
        "\"snapshot_available\":%s,\"activate_after\":%lld,\"last_error\":\"%s\","
        "\"apply_status\":\"%s\",\"apply_pending_confirmation\":%s,\"recovery_active\":%s,"
        "\"disable_reason\":\"%s\",\"disable_flag_present\":%s},"
        "\"environment\":{\"available\":%s,\"hos\":\"%s\",\"model\":\"%s\",\"atmosphere\":%s,\"atmosphere_version\":\"%s\"},"
        "\"recent_events\":%s,%s",
        (int)(completed_at - base), base,
        setup.phase,
        setup.compatibility_status,
        setup.restriction_cleared ? "true" : "false",
        setup.snapshot_available ? "true" : "false",
        (long long)setup.activate_after,
        setup.last_error,
        runtime_state.apply_pending_confirmation ? "applied_pending_confirmation" : "idle",
        runtime_state.apply_pending_confirmation ? "true" : "false",
        recovery_active ? "true" : "false",
        disable_reason,
        disable_present ? "true" : "false",
        environment_available ? "true" : "false",
        hos,
        model,
        atmosphere ? "true" : "false",
        atmosphere_version,
        recent_json,
        completed_at);
    /* A truncated receipt must never become the durable commit record. */
    if (written < 0 || (size_t)written >= sizeof(json)) return false;
    return write_result(sysmodule, request_id, json);
}

static bool append_summary_file_records(PtcSysmodule *sysmodule, const char *rel_path,
    size_t max_file_size, PtcDailySummaryRecord *records, size_t capacity, size_t *count, bool *existed)
{
    char path[320];
    char *text;
    char *cursor;
    bool ok = false;
    *existed = false;
    join_path(path, sizeof(path), sysmodule->app_root, rel_path);
    if (!sysmodule->storage->vtable->exists(sysmodule->storage, path)) return true;
    *existed = true;
    text = calloc(1, max_file_size);
    if (!text) return false;
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, max_file_size)) goto done;
    cursor = text;
    while (*cursor) {
        char *newline = strchr(cursor, '\n');
        PtcDailySummaryRecord parsed;
        size_t index;
        if (newline) *newline = '\0';
        if (*cursor) {
            if (!ptc_daily_summary_parse_line(cursor, &parsed)) goto done;
            for (index = 0; index < *count; ++index) {
                if (records[index].day_index == parsed.day_index &&
                    records[index].direct_source == parsed.direct_source) break;
            }
            if (index < *count) ptc_daily_summary_merge(&records[index], &parsed);
            else {
                if (*count == capacity) goto done;
                records[(*count)++] = parsed;
            }
        }
        if (!newline) break;
        cursor = newline + 1;
    }
    ok = true;
done:
    free(text);
    return ok;
}

static bool load_daily_summary_aggregate(PtcSysmodule *sysmodule, uint16_t today,
    PtcDailySummaryAggregate *aggregate)
{
    PtcDailySummaryRecord records[PTC_DAILY_SUMMARY_MAX_RECORDS + 2u];
    size_t count = 0;
    bool history_exists = false;
    bool current_exists = false;
    if (!append_summary_file_records(sysmodule, "stats/daily-summaries.jsonl",
            PTC_DAILY_SUMMARY_FILE_SIZE, records, PTC_DAILY_SUMMARY_MAX_RECORDS + 2u, &count, &history_exists) ||
        !append_summary_file_records(sysmodule, "stats/daily-summaries-current.jsonl",
            2u * PTC_DAILY_SUMMARY_LINE_SIZE + 1u, records, PTC_DAILY_SUMMARY_MAX_RECORDS + 2u, &count, &current_exists)) {
        return false;
    }
    if (!history_exists && !current_exists && !sysmodule->summary_dirty) return false;
    if (sysmodule->summary_dirty) {
        const PtcDailySummaryRecord *pending = &sysmodule->summary_latest;
        size_t i;
        for (i = 0; i < count; ++i) {
            if (records[i].day_index == pending->day_index && records[i].direct_source) {
                ptc_daily_summary_merge(&records[i], pending);
                break;
            }
        }
        if (i == count && count < PTC_DAILY_SUMMARY_MAX_RECORDS + 2u) records[count++] = *pending;
    }
    ptc_daily_summary_aggregate(records, count, today, aggregate);
    return true;
}

bool bedtime_overlay_verified(PtcSysmodule *sysmodule)
{
    char path[320];
    char text[512];
    char build[4096];
    char boot_id[65];
    char ready_release_id[96];
    char build_release_id[96];
    char ready_fingerprint[65];
    char current_fingerprint[65];
    join_path(path, sizeof(path), sysmodule->app_root, "overlay/ready.json");
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, text, sizeof(text)) ||
        !json_string(text, "boot_id", boot_id, sizeof(boot_id)) ||
        strcmp(boot_id, sysmodule->boot_id) != 0 ||
        !json_string(text, "release_id", ready_release_id, sizeof(ready_release_id)) ||
        !json_string(text, "environment_fingerprint", ready_fingerprint, sizeof(ready_fingerprint)) ||
        !sysmodule_environment_fingerprint(sysmodule, current_fingerprint) ||
        strcmp(ready_fingerprint, current_fingerprint) != 0) {
        return false;
    }
    join_path(path, sizeof(path), sysmodule->app_root, "build.json");
    return sysmodule->storage->vtable->read_text(sysmodule->storage, path, build, sizeof(build)) &&
        json_string(build, "release_id", build_release_id, sizeof(build_release_id)) &&
        strcmp(ready_release_id, build_release_id) == 0;
}

static void fill_bedtime_result_state(PtcSysmodule *sysmodule, PtcResultState *state,
    const PtcRules *rules, const PtcRuntimeState *runtime_state,
    const PtcPctlStatus *pctl_status, PtcClockSnapshot now)
{
    PtcBedtimeEvaluation evaluation = ptc_bedtime_evaluate(
        rules, now.day_index, ptc_weekday_from_day_index(now.day_index), now.minute_of_day);
    char fingerprint[65];
    unsigned int offset;
    state->bedtime_enabled = rules->bedtime.enabled;
    state->bedtime_active = evaluation.active;
    state->bedtime_skipped = evaluation.active &&
        runtime_state->bedtime_skipped_instance_id == evaluation.window_instance_id;
    state->bedtime_window_instance_id = evaluation.window_instance_id;
    state->bedtime_start_day_index = evaluation.start_day_index;
    state->bedtime_start_minute = evaluation.start_minute;
    state->bedtime_end_minute = evaluation.end_minute;
    state->bedtime_source = ptc_bedtime_source_name(evaluation.source);
    state->bedtime_official_setting_confirmed = rules->bedtime.confirmation_version > 0 &&
        rules->bedtime.official_setting_confirmed_at > 0 && rules->bedtime.confirmed_environment[0] != '\0' &&
        sysmodule_environment_fingerprint(sysmodule, fingerprint) &&
        strcmp(fingerprint, rules->bedtime.confirmed_environment) == 0;
    state->bedtime_overlay_verified = bedtime_overlay_verified(sysmodule);
    state->bedtime_recovery_phase = runtime_state->bedtime_enforced ? "restricted" : "idle";
    state->daily_restriction_active = !runtime_state->eye_care_resting &&
        (!evaluation.active || state->bedtime_skipped) &&
        pctl_status->limited_today &&
        ptc_pctl_remaining_exhausted(pctl_status);
    if (!rules->bedtime.enabled) return;
    if (runtime_state->bedtime_skipped_instance_id != 0) {
        if (evaluation.active &&
            evaluation.window_instance_id == runtime_state->bedtime_skipped_instance_id) {
            state->bedtime_skipped_window_available = true;
            state->bedtime_skipped_window_instance_id = evaluation.window_instance_id;
            state->bedtime_skipped_start_day_index = evaluation.start_day_index;
            state->bedtime_skipped_start_minute = evaluation.start_minute;
            state->bedtime_skipped_end_minute = evaluation.end_minute;
            state->bedtime_skipped_source = ptc_bedtime_source_name(evaluation.source);
        } else {
            for (offset = 0; offset < 8u; ++offset) {
                uint16_t start_day = (uint16_t)(now.day_index + offset);
                PtcEffectiveBedtime skipped = ptc_bedtime_resolve_start_day(
                    rules, start_day, ptc_weekday_from_day_index(start_day));
                uint64_t instance_id;
                if (!skipped.window.enabled ||
                    (offset == 0u && now.minute_of_day >= skipped.window.start_minute)) continue;
                instance_id = ptc_bedtime_window_instance_id(start_day, skipped.window.start_minute);
                if (instance_id != runtime_state->bedtime_skipped_instance_id) continue;
                state->bedtime_skipped_window_available = true;
                state->bedtime_skipped_window_instance_id = instance_id;
                state->bedtime_skipped_start_day_index = start_day;
                state->bedtime_skipped_start_minute = skipped.window.start_minute;
                state->bedtime_skipped_end_minute = skipped.window.end_minute;
                state->bedtime_skipped_source = ptc_bedtime_source_name(skipped.source);
                break;
            }
        }
    }
    for (offset = 0; offset < 8u; ++offset) {
        uint16_t start_day = (uint16_t)(now.day_index + offset);
        PtcEffectiveBedtime next = ptc_bedtime_resolve_start_day(
            rules, start_day, ptc_weekday_from_day_index(start_day));
        uint64_t instance_id;
        if (!next.window.enabled) continue;
        if (offset == 0u && now.minute_of_day >= next.window.start_minute) continue;
        instance_id = ptc_bedtime_window_instance_id(start_day, next.window.start_minute);
        if (instance_id == runtime_state->bedtime_skipped_instance_id) continue;
        state->bedtime_next_available = true;
        state->bedtime_next_start_day_index = start_day;
        state->bedtime_next_start_minute = next.window.start_minute;
        state->bedtime_next_end_minute = next.window.end_minute;
        state->bedtime_next_window_instance_id = instance_id;
        break;
    }
}

void fill_extended_result_state(PtcSysmodule *sysmodule, PtcResultState *state,
    const PtcRules *rules, const PtcRuntimeState *runtime_state,
    const PtcPctlStatus *pctl_status, PtcClockSnapshot now)
{
    unsigned int i;
    PtcDailySummaryAggregate aggregate;
    state->local_clock_available = now.unix_seconds > 0 && now.minute_of_day < 1440 &&
        now.second_of_minute < 60;
    state->local_second_of_day = (uint32_t)now.minute_of_day * 60u + now.second_of_minute;
    state->local_clock_captured_at = now.unix_seconds;
    for (i = 0; i < PTC_RESULT_FORECAST_DAYS; ++i) {
        uint16_t forecast_day = (uint16_t)(now.day_index + i);
        PtcEffectiveRule forecast = ptc_rules_resolve(
            rules, forecast_day, ptc_weekday_from_day_index(forecast_day));
        state->forecast[i].day_index = forecast_day;
        state->forecast[i].mode = forecast.rule.mode == PTC_RULE_MODE_UNLIMITED ? 2 : 1;
        state->forecast[i].minutes = forecast.rule.minutes;
        state->forecast[i].rule_source = ptc_rule_source_name(forecast.source);
        state->forecast[i].calendar_covered = forecast.calendar_covered;
    }
    state->daily_buffer_minutes = rules->autonomy_policy.daily_buffer_minutes;
    state->daily_buffer_claimed = runtime_state->buffer_claimed &&
        runtime_state->buffer_claim_day_index == now.day_index;
    state->daily_buffer_available = false;
    if (state->daily_buffer_minutes == 0) state->daily_buffer_reason = "disabled";
    else if (state->daily_buffer_claimed) state->daily_buffer_reason = "already_claimed";
    else if (!pctl_status->limited_today || pctl_status->unrestricted_today) {
        state->daily_buffer_reason = "today_unlimited";
    } else {
        state->daily_buffer_available = true;
        state->daily_buffer_reason = "available";
    }
    if (load_daily_summary_aggregate(sysmodule, now.day_index, &aggregate)) {
        state->usage_summary_available = aggregate.known_days_30 > 0;
        state->usage_known_days_7 = aggregate.known_days_7;
        state->usage_consumed_minutes_7 = aggregate.consumed_minutes_7;
        state->usage_known_days_30 = aggregate.known_days_30;
        state->usage_consumed_minutes_30 = aggregate.consumed_minutes_30;
        state->usage_direct_present = aggregate.direct_present;
        state->usage_direct_days_7 = aggregate.direct_days_7;
        state->usage_direct_days_30 = aggregate.direct_days_30;
        state->usage_direct_minutes_7 = (uint32_t)(aggregate.direct_ns_7 / PTC_USAGE_MINUTE_NS);
        state->usage_direct_minutes_30 = (uint32_t)(aggregate.direct_ns_30 / PTC_USAGE_MINUTE_NS);
        state->usage_last_captured_at = aggregate.last_captured_at;
        state->usage_last_observed_at = aggregate.last_observed_at;
        state->usage_latest_available = aggregate.latest_available;
    }
    fill_bedtime_result_state(sysmodule, state, rules, runtime_state, pctl_status, now);
    uint8_t weekday = ptc_weekday_from_day_index(now.day_index);
    ptc_school_project_status(rules, now.day_index, weekday, now.minute_of_day,
        &runtime_state->school_skips, &state->school);
    if (state->school.current.active) {
        state->daily_restriction_active = false;
        state->daily_buffer_available = false;
        state->daily_buffer_reason = "school_active";
    }
    {
        PtcOperationModeStatus mode = ptc_read_operation_mode(sysmodule);
        PtcRuntimeState projected = *runtime_state;
        bool direct = pctl_status->usage_supported ||
            runtime_state->dock_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952;
        if (direct && dock_policy_enabled(rules)) dock_sample_direct(&projected,
            pctl_status, usage_sample_clock(sysmodule, now), mode.mode, !sysmodule->dock_boot_sampled);
        const PtcRuntimeState *dock_view = &projected;
        uint64_t limit_ns = (uint64_t)rules->dock_policy.undocked_daily_minutes * 60000000000ULL;
        state->dock_available = true;
        state->force_docked = rules->dock_policy.force_docked;
        state->undocked_limit_enabled = rules->dock_policy.undocked_limit_enabled;
        state->undocked_daily_minutes = rules->dock_policy.undocked_daily_minutes;
        state->operation_mode = mode.mode == PTC_OPERATION_MODE_DOCKED ? "docked" :
            mode.mode == PTC_OPERATION_MODE_UNDOCKED ? "undocked" : "unknown";
        state->dock_supported_available = mode.dock_supported_available;
        state->dock_supported = mode.dock_supported;
        state->undocked_usage_available = dock_view->dock_usage_known && dock_view->dock_day_index == now.day_index;
        state->undocked_used_minutes = (uint16_t)(dock_view->undocked_used_ns / 60000000000ULL);
        state->undocked_remaining_minutes = dock_view->undocked_used_ns < limit_ns
            ? (uint16_t)((limit_ns - dock_view->undocked_used_ns) / 60000000000ULL) : 0;
        if (direct && dock_policy_enabled(rules)) {
            state->dock_usage_source = "pctl_1952";
            state->dock_usage_quality = state->undocked_usage_available ? "conservative_mode_split" : "unknown";
            state->dock_usage_captured_at = dock_view->dock_usage_counter.captured_at;
        }
        state->dock_waived_today = runtime_state->dock_waived && runtime_state->dock_waived_day_index == now.day_index;
        state->dock_restriction_active = dock_policy_blocks(sysmodule, rules, dock_view, now);
        state->dock_unlimited_capped = false;
        if (runtime_state->dock_enforced || runtime_state->eye_care_resting ||
            (state->bedtime_active && !state->bedtime_skipped) || state->school.current.active) {
            PtcDayRule base = ptc_rules_today_rule(rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
            if (direct || runtime_state->eye_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952) {
                PtcUsageCounter total;
                /* Temporary BLOCKED targets erase the native daily balance.
                   Only a fresh independent total can prove concurrent daily
                   exhaustion; missing readings must not reuse old baselines. */
                state->daily_restriction_active = base.mode == PTC_RULE_MODE_LIMIT &&
                    direct_usage_sample(pctl_status, usage_sample_clock(sysmodule, now), &total) &&
                    total.total_ns >= (uint64_t)base.minutes * PTC_USAGE_MINUTE_NS;
            } else if (runtime_state->dock_enforced) {
                state->daily_restriction_active = base.mode == PTC_RULE_MODE_LIMIT && dock_view->dock_baseline_known &&
                    dock_view->dock_day_index == now.day_index &&
                    dock_view->dock_last_used_ns >= (uint64_t)base.minutes * PTC_USAGE_MINUTE_NS;
            }
        }
        if (state->dock_restriction_active) {
            state->daily_buffer_available = false;
            state->daily_buffer_reason = "dock_active";
        }
    }
    state->eye_care_enabled = rules->eye_care.enabled;
    state->eye_care_play_minutes = rules->eye_care.play_minutes;
    state->eye_care_rest_minutes = rules->eye_care.rest_minutes;
    state->eye_care_unlimited_capped = false;
    state->eye_care_used_minutes = runtime_state->eye_care_accumulated_minutes;
    PtcRuntimeState eye_projected = *runtime_state;
    bool eye_direct = pctl_status->usage_supported ||
        runtime_state->eye_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952;
    state->eye_care_break_id = runtime_state->eye_care_resting ? runtime_state->eye_care_break_id : 0;
    state->eye_care_rest_remaining_seconds = runtime_state->eye_care_resting &&
        runtime_state->eye_care_rest_deadline > now.unix_seconds
        ? runtime_state->eye_care_rest_deadline - now.unix_seconds : 0;
    if (!rules->eye_care.enabled) state->eye_care_phase = "off";
    else if (runtime_state->eye_care_resting) state->eye_care_phase = "resting";
    else if ((state->bedtime_active && !state->bedtime_skipped) || state->school.current.active)
        state->eye_care_phase = "paused";
    else {
        PtcDayRule day_rule = ptc_rules_today_rule(rules, now.day_index,
            ptc_weekday_from_day_index(now.day_index));
        uint16_t base_minutes = day_rule.minutes;
        state->eye_care_phase = "unknown";
        if (eye_direct) {
            if (!runtime_state->apply_pending_confirmation)
                (void)eye_care_sample_direct(rules, &eye_projected, pctl_status,
                    usage_sample_clock(sysmodule, now), state->dock_restriction_active);
            state->eye_care_used_minutes = eye_projected.eye_care_accumulated_minutes;
            if (state->dock_restriction_active ||
                (pctl_status->temporary_unlocked_available && pctl_status->temporary_unlocked)) state->eye_care_phase = "paused";
            else if (eye_projected.eye_care_usage_known && !eye_projected.eye_usage_boundary_gap &&
                !runtime_state->apply_pending_confirmation) state->eye_care_phase = "playing";
        } else {
            /* Status precedes the scheduler tick. Project this read without
               persisting a new baseline or triggering any control writes. */
            if (!runtime_state->apply_pending_confirmation && pctl_status->limited_today &&
                pctl_status->configured_minutes_available &&
                pctl_status->configured_minutes == base_minutes &&
                pctl_status->remaining_available && pctl_status->remaining_minutes <= base_minutes &&
                pctl_status->play_timer_enabled_available && pctl_status->play_timer_enabled) {
                uint16_t used = (uint16_t)(base_minutes - pctl_status->remaining_minutes);
                uint32_t accumulated = runtime_state->eye_care_accumulated_minutes;
                if (runtime_state->eye_care_day_index != now.day_index)
                    accumulated += used;
                if (runtime_state->eye_care_day_index == now.day_index &&
                    runtime_state->eye_care_usage_known && used >= runtime_state->eye_care_last_used_minutes)
                    accumulated += used - runtime_state->eye_care_last_used_minutes;
                state->eye_care_used_minutes = accumulated > 240u ? 240u : (uint16_t)accumulated;
                if (day_rule.mode == PTC_RULE_MODE_UNLIMITED || used < day_rule.minutes)
                    state->eye_care_phase = "playing";
            }
        }
    }
    if (eye_direct && rules->eye_care.enabled) {
        state->eye_care_usage_source = "pctl_1952";
        state->eye_care_usage_quality = !eye_projected.eye_care_usage_known ? "unknown" :
            eye_projected.eye_usage_boundary_gap ? "boundary_gap" :
            eye_projected.eye_usage_migrated ? "legacy_migrated" : "observed";
        state->eye_care_used_ns = eye_projected.eye_cycle_used_ns;
        state->eye_care_usage_captured_at = eye_projected.eye_usage_counter.captured_at;
    }
}

bool write_current_status_result(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const char *mode,
    bool dry_run,
    PtcClockSnapshot now,
    bool commits_recovery)
{
    PtcPctlStatus pctl_status;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcResultState state;
    char json[6144];
    PtcErrorCode err;
    PtcEffectiveRule effective;
    uint32_t check_day;
    bool covered = false;
    if (!load_rules(sysmodule, &rules)) {
        (void)finish_with_error(sysmodule, request, mode, dry_run, PTC_ERR_RULES_INVALID, now.day_index);
        return false;
    }
    if (!load_state(sysmodule, &runtime_state)) {
        (void)finish_with_error(sysmodule, request, mode, dry_run, PTC_ERR_BAD_REQUEST, now.day_index);
        return false;
    }
    err = sysmodule->pctl->vtable->read_status(sysmodule->pctl, ptc_weekday_from_day_index(now.day_index), &pctl_status);
    if (err == PTC_ERR_OK) err = grant_clock_error(sysmodule, request, now);
    if (err != PTC_ERR_OK) {
        /* An error result is not a successful commit. In particular, callers
           must retain recovery materials when rollback itself failed. */
        (void)finish_with_error(sysmodule, request, mode, dry_run, err, now.day_index);
        return false;
    }
    result_state_from_pctl(&state, now.day_index, &pctl_status);
    effective = ptc_rules_resolve(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
    state.rule_source = ptc_rule_source_name(effective.source);
    state.calendar_covered = effective.calendar_covered;
    PtcCalendarDayType day_type = ptc_holiday_calendar_classify_in(rules.calendar, now.day_index, &covered);
    if (covered && day_type == PTC_CALENDAR_DAY_STATUTORY_HOLIDAY) state.calendar_day_type = "statutory_holiday";
    if (covered && day_type == PTC_CALENDAR_DAY_MAKEUP_WORKDAY) state.calendar_day_type = "makeup_workday";
    state.calendar_option_id = sysmodule->calendar_runtime.option_id;
    state.calendar_source = sysmodule->calendar_runtime.builtin ? "builtin" : "user_import";
    if (rules.holiday_enabled || (rules.bedtime.enabled && rules.bedtime.calendar_enabled) ||
        (rules.school.enabled && rules.school.pause_on_holidays)) {
        for (check_day = now.day_index; check_day <= (uint32_t)now.day_index + 30u &&
             check_day <= UINT16_MAX; ++check_day) {
            bool covered = false;
            (void)ptc_holiday_calendar_classify_in(rules.calendar, (uint16_t)check_day, &covered);
            if (!covered) { state.calendar_update_warning = true; break; }
        }
    }
    fill_extended_result_state(sysmodule, &state, &rules, &runtime_state, &pctl_status, now);
    {
        PtcClockSnapshot completed = result_completed_clock(sysmodule, now);
        if (ptc_result_ok_json(json, sizeof(json), request->request_id, request->type_text,
                mode, dry_run, &state, completed.unix_seconds) != 0) return false;
    }
    append_event(sysmodule, request, "result_ok", PTC_ERR_OK, "");
    return write_result_with_setup(sysmodule, request->request_id, json, commits_recovery);
}

bool process_status(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now)
{
    return write_current_status_result(sysmodule, request, "release", true, now, false);
}
