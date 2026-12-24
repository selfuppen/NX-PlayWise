#include "sysmodule_internal.h"
#include "../platform/update_fs.h"

static bool process_clear_history_file(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now,
    const char *relative_path,
    const char *backup_relative_path,
    size_t max_file_size,
    bool (*clear_fn)(PtcSysmodule *),
    const char *persisted_detail,
    const char *rollback_detail,
    PtcErrorCode read_fail_error)
{
    char path[320];
    char backup_path[320];
    char *heap_previous = NULL;
    bool existed;
    bool used_file_backup = false;
    bool restored;

    join_path(path, sizeof(path), sysmodule->app_root, relative_path);
    join_path(backup_path, sizeof(backup_path), sysmodule->app_root, backup_relative_path);
    existed = sysmodule->storage->vtable->exists(sysmodule->storage, path);
    if (existed) {
        if (sysmodule->storage->vtable->copy_file_atomic) {
            if (!sysmodule->storage->vtable->copy_file_atomic(
                    sysmodule->storage, path, backup_path)) {
                if (sysmodule->storage->vtable->exists(sysmodule->storage, backup_path)) {
                    (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, backup_path);
                }
                return finish_with_error(sysmodule, request, "release", false,
                    read_fail_error, now.day_index);
            }
            used_file_backup = true;
        } else {
            heap_previous = (char *)calloc(max_file_size, 1);
            if (!heap_previous || !sysmodule->storage->vtable->read_text(
                    sysmodule->storage, path, heap_previous, max_file_size)) {
                free(heap_previous);
                return finish_with_error(sysmodule, request, "release", false,
                    read_fail_error, now.day_index);
            }
        }
    }
    if (!clear_fn(sysmodule)) {
        if (used_file_backup &&
            sysmodule->storage->vtable->exists(sysmodule->storage, backup_path)) {
            (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, backup_path);
        }
        free(heap_previous);
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    }
    append_event(sysmodule, request, "state_persisted", PTC_ERR_OK, persisted_detail);
    if (write_current_status_result(
            sysmodule, request, "release", false, now, false)) {
        if (used_file_backup &&
            sysmodule->storage->vtable->exists(sysmodule->storage, backup_path)) {
            (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, backup_path);
        }
        free(heap_previous);
        return true;
    }
    if (existed) {
        if (used_file_backup) {
            restored = sysmodule->storage->vtable->copy_file_atomic(
                sysmodule->storage, backup_path, path);
            if (restored &&
                sysmodule->storage->vtable->exists(sysmodule->storage, backup_path)) {
                (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, backup_path);
            }
        } else {
            restored = sysmodule->storage->vtable->write_text_atomic(
                sysmodule->storage, path, heap_previous);
        }
    } else {
        restored = !sysmodule->storage->vtable->exists(sysmodule->storage, path) ||
            sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
    }
    free(heap_previous);
    append_event(sysmodule, request,
        restored ? "state_rollback_ok" : "state_rollback_failed",
        restored ? PTC_ERR_OK : PTC_ERR_STORAGE_WRITE_FAILED,
        rollback_detail);
    return false;
}

static bool process_clear_redemption_history(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now)
{
    return process_clear_history_file(
        sysmodule, request, now,
        "ledger/redemption-history.jsonl",
        "ledger/redemption-history.clear-backup.tmp",
        PTC_REDEMPTION_HISTORY_FILE_SIZE,
        clear_redemption_history,
        "redemption_history_cleared",
        "redemption_history_clear",
        PTC_ERR_STORAGE_WRITE_FAILED);
}

static bool process_clear_activity_history(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now)
{
    return process_clear_history_file(
        sysmodule, request, now,
        "activity/history.jsonl",
        "activity/history.clear-backup.tmp",
        PTC_ACTIVITY_HISTORY_FILE_SIZE,
        clear_activity_history,
        "activity_history_cleared",
        "activity_history_clear",
        PTC_ERR_STORAGE_READ_FAILED);
}


static bool process_rule_request(PtcSysmodule *sysmodule, const PtcRequest *request,
    bool disable_flag, PtcClockSnapshot now)
{
    PtcPctlStatus pctl_status;
    PtcPctlStatus observed_status;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcErrorCode err;
    PtcDayRule active_rule;
    PtcGrantPlan grant_plan = {0};
    bool pctl_request = request->type == PTC_REQUEST_SET_TODAY_LIMIT ||
        request->type == PTC_REQUEST_ADD_TODAY_MINUTES ||
        request->type == PTC_REQUEST_RESTORE_TODAY_POLICY ||
        request->type == PTC_REQUEST_SET_WEEKLY_TEMPLATE ||
        request->type == PTC_REQUEST_SET_HOLIDAY_POLICY ||
        request->type == PTC_REQUEST_SET_SCHEDULED_OVERRIDE ||
        request->type == PTC_REQUEST_SET_AUTONOMY_POLICY ||
        request->type == PTC_REQUEST_SET_BEDTIME_POLICY ||
        request->type == PTC_REQUEST_SET_EYE_CARE_POLICY;
    PtcDayRule before_active_rule;
    if (disable_flag) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
    }
    err = check_expected_rules_sha256(sysmodule, request);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    if (!load_rules_for_day(sysmodule, now.day_index, &rules)) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_RULES_INVALID, now.day_index);
    }
    if (!load_state(sysmodule, &runtime_state)) {
        return finish_with_error(sysmodule, request, "release", true,
            request->type == PTC_REQUEST_ADD_TODAY_MINUTES ? PTC_ERR_RULES_INVALID : PTC_ERR_BAD_REQUEST,
            now.day_index);
    }
    if (request->type == PTC_REQUEST_ADD_TODAY_MINUTES) {
        PtcScheduleEvaluation schedule = schedule_at(&rules, &runtime_state, now);
        if (schedule.bedtime.active)
            return finish_with_error(sysmodule, request, "release", true, PTC_ERR_BEDTIME_ACTIVE, now.day_index);
        if (schedule.school.active)
            return finish_with_error(sysmodule, request, "release", true, PTC_ERR_SCHOOL_ACTIVE, now.day_index);
    }
    if (request->type == PTC_REQUEST_ADD_TODAY_MINUTES && dock_blocks_grants(sysmodule, now))
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DOCK_ACTIVE, now.day_index);
    if (request->type == PTC_REQUEST_ADD_TODAY_MINUTES && eye_care_blocks_grants(sysmodule)) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_EYE_CARE_ACTIVE, now.day_index);
    }
    dock_sample_usage(sysmodule, &rules, &runtime_state, now);
    if (dock_policy_enabled(&rules) && !save_state(sysmodule, &runtime_state, now.unix_seconds))
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    before_active_rule = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
    err = request->type == PTC_REQUEST_ADD_TODAY_MINUTES
        ? read_grant_status(sysmodule, now, &pctl_status)
        : sysmodule->pctl->vtable->read_status(sysmodule->pctl,
            ptc_weekday_from_day_index(now.day_index), &pctl_status);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    }
    if (request->type == PTC_REQUEST_ADD_TODAY_MINUTES) {
        err = plan_grant(&rules, now, &pctl_status, request->minutes, &grant_plan);
        if (err == PTC_ERR_OK && grant_plan.effective_minutes == 0) err = PTC_ERR_MINUTES_EXCEED_LIMIT;
        if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
            "release", true, err, now.day_index);
    }
    {
        if (pctl_request && !recovery_begin(sysmodule, request, now)) {
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_PCTL_BACKUP_FAILED, now.day_index);
        }
        err = update_rules_for_request(sysmodule, request, &rules, &runtime_state, now,
            grant_plan.played_ceiling_minutes);
        if (err != PTC_ERR_OK) {
            if (pctl_request && recovery_path_exists(sysmodule) && !recovery_rollback(sysmodule)) {
                write_disable_flag(sysmodule, "transaction_restore_failed\n");
                err = PTC_ERR_RECOVERY_FAILED;
            }
            return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
        }
        if (request->type == PTC_REQUEST_SET_BEDTIME_POLICY && runtime_state.bedtime_enforced) {
            PtcScheduleEvaluation schedule = schedule_at(&rules, &runtime_state, now);
            if (!schedule.bedtime.active && schedule.school.active && !runtime_state.schedule_recompose) {
                runtime_state.schedule_recompose = true;
                if (!save_state(sysmodule, &runtime_state, now.unix_seconds)) {
                    err = PTC_ERR_STORAGE_WRITE_FAILED;
                    if (recovery_owned_by(sysmodule, request) && !recovery_rollback(sysmodule)) {
                        write_disable_flag(sysmodule, "transaction_restore_failed\n");
                        err = PTC_ERR_RECOVERY_FAILED;
                    }
                    return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
                }
            } else if (!schedule.bedtime.active && !schedule.school.active) {
                bool rolled_back = false;
                err = restore_bedtime_base(sysmodule, request, &rules, &runtime_state, now, &rolled_back);
                if (err != PTC_ERR_OK) {
                    if (!rolled_back) write_disable_flag(sysmodule, "bedtime_restore_failed\n");
                    return finish_with_error(sysmodule, request, "release", false,
                        PTC_ERR_BEDTIME_RECOVERY_FAILED, now.day_index);
                }
            }
        }
        append_event(sysmodule, request, "state_persisted", PTC_ERR_OK, "");
        if (request->type == PTC_REQUEST_SET_TODAY_LIMIT ||
            request->type == PTC_REQUEST_ADD_TODAY_MINUTES ||
            request->type == PTC_REQUEST_DISABLE_TODAY_LIMIT ||
            request->type == PTC_REQUEST_RESTORE_TODAY_POLICY ||
            request->type == PTC_REQUEST_SET_HOLIDAY_POLICY ||
            request->type == PTC_REQUEST_SET_EYE_CARE_POLICY ||
            ((request->type == PTC_REQUEST_SET_SCHEDULED_OVERRIDE ||
              request->type == PTC_REQUEST_SET_WEEKLY_TEMPLATE) &&
             (before_active_rule.mode != ptc_rules_today_rule(&rules, now.day_index,
                 ptc_weekday_from_day_index(now.day_index)).mode ||
              before_active_rule.minutes != ptc_rules_today_rule(&rules, now.day_index,
                 ptc_weekday_from_day_index(now.day_index)).minutes))) {
            active_rule = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
            uint16_t request_minutes;
            PtcPctlTargetMode request_target = ptc_compose_base_target(active_rule, &request_minutes);
            PtcScheduleEvaluation schedule = schedule_at(&rules, &runtime_state, now);
            if (!runtime_state.bedtime_enforced && schedule.school.active) {
                if (!ptc_sysmodule_enforce_request(sysmodule, request) ||
                    !load_state(sysmodule, &runtime_state) || runtime_state.apply_pending_confirmation) {
                    if (recovery_owned_by(sysmodule, request) && !recovery_rollback(sysmodule))
                        write_disable_flag(sysmodule, "schedule_rule_restore_failed\n");
                    return finish_with_error(sysmodule, request, "release", false,
                        PTC_ERR_PCTL_EFFECT_NOT_OBSERVED, now.day_index);
                }
            }
            if (runtime_state.bedtime_enforced || runtime_state.eye_care_resting || dock_policy_blocks(sysmodule, &rules, &runtime_state, now)) {
                request_target = PTC_PCTL_TARGET_BLOCKED;
                request_minutes = 0u;
            }
            err = apply_target(sysmodule, request, now, "release", request_target, request_minutes);
            if (err != PTC_ERR_OK) {
                return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
            }
            err = observe_target_with_optional_activation(sysmodule, request, now,
                "release", request_target,
                request_minutes, "rule_request", &observed_status);
            if (err != PTC_ERR_OK) {
                if (!recovery_rollback(sysmodule)) {
                    write_disable_flag(sysmodule, "transaction_restore_failed\n");
                    err = PTC_ERR_RECOVERY_FAILED;
                }
                return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
            }
        }
        if (dock_policy_enabled(&rules)) {
            dock_rebaseline(sysmodule, &runtime_state, ptc_weekday_from_day_index(now.day_index));
            if (!save_state(sysmodule, &runtime_state, now.unix_seconds))
                return finish_with_error(sysmodule, request, "release", false, PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
        }
        {
            if (request->type == PTC_REQUEST_ADD_TODAY_MINUTES) {
                if (runtime_state.summary_day_index != now.day_index) {
                    runtime_state.summary_day_index = now.day_index;
                    runtime_state.summary_grant_minutes = 0;
                }
                uint32_t sum = (uint32_t)runtime_state.summary_grant_minutes + grant_plan.effective_minutes;
                runtime_state.summary_grant_minutes = sum > 1440 ? 1440 : (uint16_t)sum;
                if (!save_state(sysmodule, &runtime_state, now.unix_seconds)) {
                    err = PTC_ERR_STORAGE_WRITE_FAILED;
                    if (!recovery_rollback(sysmodule)) {
                        write_disable_flag(sysmodule, "transaction_restore_failed\n");
                        err = PTC_ERR_RECOVERY_FAILED;
                    }
                    return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
                }
            }
            uint16_t activity_minutes = request->minutes;
            if (request->type == PTC_REQUEST_SET_SCHEDULED_OVERRIDE) {
                activity_minutes = request->scheduled_override.enabled
                    ? request->scheduled_override.rule.minutes : 0u;
            } else if (request->type == PTC_REQUEST_SET_AUTONOMY_POLICY) {
                activity_minutes = request->autonomy_policy.daily_buffer_minutes;
            } else if (request->type == PTC_REQUEST_SET_WEEKLY_TEMPLATE) {
                PtcDayRule today_r = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
                activity_minutes = today_r.mode == PTC_RULE_MODE_LIMIT ? today_r.minutes : 0u;
            }
            uint16_t effective_minutes = request->type == PTC_REQUEST_ADD_TODAY_MINUTES
                ? grant_plan.effective_minutes : activity_minutes;
            if (!record_activity(sysmodule, request, now, activity_minutes, effective_minutes)) {
                append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED,
                    "activity_history");
                if (recovery_path_exists(sysmodule) && !recovery_rollback(sysmodule)) {
                    write_disable_flag(sysmodule, "transaction_restore_failed\n");
                    err = PTC_ERR_RECOVERY_FAILED;
                } else err = PTC_ERR_STORAGE_WRITE_FAILED;
                return finish_with_error(sysmodule, request, "release", false,
                    err, now.day_index);
            }
        }
    }
    {
        bool ok = write_current_status_result(sysmodule, request, "release",
            false, now, pctl_request && recovery_path_exists(sysmodule));
        if (ok) {
            recovery_clear(sysmodule);
            if (request->type == PTC_REQUEST_SET_EYE_CARE_POLICY && !rules.eye_care.enabled)
                clear_eye_care_snapshot(sysmodule);
        }
        else if (recovery_path_exists(sysmodule) && !recovery_rollback(sysmodule))
            write_disable_flag(sysmodule, "transaction_restore_failed\n");
        return ok;
    }
}

static bool process_eye_care_skip(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now)
{
    PtcRules rules;
    PtcRuntimeState state;
    PtcDayRule day_rule;
    PtcPctlTargetMode mode;
    PtcPctlStatus observed;
    uint16_t minutes;
    PtcErrorCode err;
    char disable_path[320];
    join_path(disable_path, sizeof(disable_path), sysmodule->app_root, "flags/disable.flag");
    bool disabled = sysmodule->storage->vtable->exists(sysmodule->storage, disable_path);
    if (!load_rules(sysmodule, &rules) || !load_state(sysmodule, &state))
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_RULES_INVALID, now.day_index);
    if (!rules.eye_care.enabled || !state.eye_care_resting ||
        state.eye_care_break_id != request->eye_care_break_id ||
        (!disabled && state.eye_care_rest_deadline <= now.unix_seconds) ||
        schedule_grant_error(sysmodule, now) != PTC_ERR_OK)
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_EYE_CARE_BREAK_NOT_ACTIVE, now.day_index);
    day_rule = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
    if (day_rule.mode == PTC_RULE_MODE_LIMIT && state.eye_care_day_index == now.day_index &&
        state.eye_care_usage_known &&
        state.eye_care_last_used_minutes >= day_rule.minutes)
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_EYE_CARE_BREAK_NOT_ACTIVE, now.day_index);
    mode = ptc_compose_base_target(day_rule, &minutes);
    if (dock_policy_blocks(sysmodule, &rules, &state, now)) { mode = PTC_PCTL_TARGET_BLOCKED; minutes = 0; }
    err = apply_target(sysmodule, request, now, "release", mode, minutes);
    if (err == PTC_ERR_OK)
        err = observe_target_with_optional_activation(sysmodule, request, now, "release",
            mode, minutes, "eye_care_skip", &observed);
    if (err != PTC_ERR_OK) {
        if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "eye_care_skip_restore_failed\n");
        return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
    }
    reset_eye_care_cycle(&state, now.day_index);
    if (!observed.usage_supported && state.eye_usage_counter.source != PTC_USAGE_SOURCE_PCTL_1952 &&
        observed.configured_minutes_available && observed.remaining_available &&
        observed.configured_minutes == minutes && observed.remaining_minutes <= minutes) {
        state.eye_care_last_used_minutes = (uint16_t)(minutes - observed.remaining_minutes);
        state.eye_care_usage_known = true;
    }
    state.last_enforced_mode = mode;
    state.last_enforced_minutes = minutes;
    state.last_enforced_day_index = now.day_index;
    if (!save_state(sysmodule, &state, now.unix_seconds) ||
        !record_activity(sysmodule, request, now, 0, 0) ||
        !write_current_status_result(sysmodule, request, "release", false, now, true)) {
        if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "eye_care_skip_restore_failed\n");
        return false;
    }
    recovery_clear(sysmodule);
    clear_eye_care_snapshot(sysmodule);
    return true;
}

void process_request_text(PtcSysmodule *sysmodule, const char *request_text, const char *expected_request_id)
{
    PtcRequest request;
    PtcRuntimeConfig config;
    PtcClockSnapshot now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    PtcErrorCode parse_err;
    bool disable_flag;
    char disable_path[320];

    parse_err = ptc_request_parse(request_text, &request);
    if (parse_err == PTC_ERR_OK && expected_request_id && strcmp(request.request_id, expected_request_id) != 0) {
        parse_err = PTC_ERR_BAD_REQUEST;
    }
    if (parse_err != PTC_ERR_OK) {
        memset(&request, 0, sizeof(request));
        snprintf(request.request_id, sizeof(request.request_id), "unknown");
        snprintf(request.type_text, sizeof(request.type_text), "unknown");
        if (expected_request_id && ptc_request_id_is_valid(expected_request_id)) {
            snprintf(request.request_id, sizeof(request.request_id), "%s", expected_request_id);
        } else {
            (void)json_string(request_text, "request_id", request.request_id, sizeof(request.request_id));
            if (!ptc_request_id_is_valid(request.request_id)) snprintf(request.request_id, sizeof(request.request_id), "unknown");
        }
        (void)json_string(request_text, "type", request.type_text, sizeof(request.type_text));
        (void)finish_with_error(sysmodule, &request, "release", true, parse_err, now.day_index);
        return;
    }
    if (ptc_update_fs_busy(sysmodule->storage, sysmodule->app_root, false) &&
        request.type != PTC_REQUEST_STATUS && request.type != PTC_REQUEST_OVERLAY_READY &&
        request.type != PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT && request.type != PTC_REQUEST_SKIP_BEDTIME &&
        request.type != PTC_REQUEST_SKIP_SCHOOL &&
        request.type != PTC_REQUEST_DISABLE_BEDTIME && request.type != PTC_REQUEST_SKIP_EYE_CARE_BREAK &&
        request.type != PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY) {
        (void)finish_with_error(sysmodule, &request, "release", true, PTC_ERR_CONTROL_BUSY, now.day_index);
        return;
    }
    if (recovery_path_exists(sysmodule) && !recovery_owned_by(sysmodule, &request) &&
        request.type != PTC_REQUEST_STATUS && request.type != PTC_REQUEST_OVERLAY_READY) {
        bool recovery_action = request.type == PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT ||
            request.type == PTC_REQUEST_SKIP_BEDTIME || request.type == PTC_REQUEST_SKIP_SCHOOL ||
            request.type == PTC_REQUEST_DISABLE_BEDTIME ||
            request.type == PTC_REQUEST_SKIP_EYE_CARE_BREAK ||
            request.type == PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY;
        if (!recovery_action) {
            (void)finish_with_error(sysmodule, &request, "release", true, PTC_ERR_CONTROL_BUSY, now.day_index);
            return;
        }
        /* Parent recovery first resolves the existing transaction. Ordinary
           requests must never commit or roll back another request's writes. */
        if (!recovery_rollback(sysmodule)) {
            write_disable_flag(sysmodule, "recovery_action_restore_failed\n");
            (void)finish_with_error(sysmodule, &request, "release", false, PTC_ERR_RECOVERY_FAILED, now.day_index);
            return;
        }
    }
    append_event(sysmodule, &request, "request_received", PTC_ERR_OK, "");
    if (!load_config(sysmodule, &config)) {
        (void)finish_with_error(sysmodule, &request, "release", true, PTC_ERR_CONFIG_INVALID, now.day_index);
        return;
    }
    join_path(disable_path, sizeof(disable_path), sysmodule->app_root, "flags/disable.flag");
    disable_flag = sysmodule->storage->vtable->exists(sysmodule->storage, disable_path);

    if (request.type != PTC_REQUEST_STATUS &&
        request.type != PTC_REQUEST_CREATE_CONFIG_BACKUP &&
        request.type != PTC_REQUEST_RESTORE_CONFIG_BACKUP &&
        request.type != PTC_REQUEST_COMPLETE_SETUP &&
        request.type != PTC_REQUEST_RETRY_SETUP_RELEASE &&
        request.type != PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT &&
        request.type != PTC_REQUEST_SKIP_BEDTIME &&
        request.type != PTC_REQUEST_SKIP_SCHOOL &&
        request.type != PTC_REQUEST_DISABLE_BEDTIME &&
        request.type != PTC_REQUEST_SKIP_EYE_CARE_BREAK &&
        request.type != PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY &&
        request.type != PTC_REQUEST_UPSERT_DAILY_PASSCODE &&
        request.type != PTC_REQUEST_SET_DAILY_PASSCODE_ENABLED &&
        request.type != PTC_REQUEST_DELETE_DAILY_PASSCODE &&
        request.type != PTC_REQUEST_LOG_ACTIVITY &&
        request.type != PTC_REQUEST_OVERLAY_READY) {
        PtcSetupState setup;
        if (!load_setup_state(sysmodule, &setup) || strcmp(setup.phase, "active") != 0) {
            (void)finish_with_error(sysmodule, &request, "release", true,
                PTC_ERR_SETUP_PENDING, now.day_index);
            return;
        }
    }

    if (process_config_backup_request(sysmodule, &request, disable_flag, now)) return;

    if (process_dock_request(sysmodule, &request, disable_flag, now)) return;

    if (process_passcode_management_request(sysmodule, &request, &config, disable_flag, now)) return;

    if (process_grant_request_surface(
            sysmodule, &request, &config, disable_flag, now) ||
        process_recovery_request_surface(
            sysmodule, &request, disable_flag, now) ||
        process_calendar_request(sysmodule, &request, disable_flag, now)) {
        return;
    }

    switch (request.type) {
#ifdef PLAYWISE_DEVICE_LAB
    case PTC_REQUEST_LAB_SESSION_START:
    case PTC_REQUEST_LAB_PHASE_START:
    case PTC_REQUEST_LAB_SESSION_STATUS:
    case PTC_REQUEST_LAB_OBSERVATION:
    case PTC_REQUEST_LAB_SESSION_RESTORE:
    case PTC_REQUEST_LAB_CAMPAIGN_START:
    case PTC_REQUEST_LAB_CAMPAIGN_STATUS:
    case PTC_REQUEST_LAB_CAMPAIGN_ABANDON:
    case PTC_REQUEST_LAB_SELFDRIVE_START:
        (void)ptc_lab_process_request(sysmodule, &request);
        break;
#endif
    case PTC_REQUEST_STATUS:
        (void)process_status(sysmodule, &request, now);
        break;
    case PTC_REQUEST_CLEAR_REDEMPTION_HISTORY:
        (void)process_clear_redemption_history(sysmodule, &request, now);
        break;
    case PTC_REQUEST_CLEAR_ACTIVITY_HISTORY:
        (void)process_clear_activity_history(sysmodule, &request, now);
        break;
    case PTC_REQUEST_LOG_ACTIVITY:
        if (!record_activity_action_with_label(sysmodule, now,
                request.activity_log.action, request.activity_log.minutes,
                request.activity_log.minutes, request.activity_log.label)) {
            (void)finish_with_error(sysmodule, &request, "release", true,
                PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
        } else {
            append_event(sysmodule, &request, "activity_logged", PTC_ERR_OK,
                request.activity_log.action);
            (void)write_current_status_result(sysmodule, &request, "release", false, now, false);
        }
        break;
    case PTC_REQUEST_COMPLETE_SETUP:
        (void)process_complete_setup(sysmodule, &request, &config, disable_flag, now);
        break;
    case PTC_REQUEST_RETRY_SETUP_RELEASE:
        (void)process_retry_setup_release(sysmodule, &request, &config, now);
        break;
    case PTC_REQUEST_RESTORE_INSTALL_SNAPSHOT:
        (void)process_restore_install_snapshot(sysmodule, &request, now);
        break;
    case PTC_REQUEST_SKIP_EYE_CARE_BREAK:
        (void)process_eye_care_skip(sysmodule, &request, now);
        break;
    case PTC_REQUEST_SET_TODAY_LIMIT:
    case PTC_REQUEST_ADD_TODAY_MINUTES:
    case PTC_REQUEST_RESTORE_TODAY_POLICY:
    case PTC_REQUEST_SET_WEEKLY_TEMPLATE:
    case PTC_REQUEST_SET_HOLIDAY_POLICY:
    case PTC_REQUEST_SET_SCHEDULED_OVERRIDE:
    case PTC_REQUEST_SET_AUTONOMY_POLICY:
    case PTC_REQUEST_SET_EYE_CARE_POLICY:
    case PTC_REQUEST_SET_BEDTIME_POLICY:
    case PTC_REQUEST_CONFIRM_BEDTIME_REQUIREMENTS:
        (void)process_rule_request(sysmodule, &request, disable_flag, now);
        break;
    case PTC_REQUEST_UNKNOWN:
    default:
        (void)finish_with_error(sysmodule, &request, "release", true, PTC_ERR_UNKNOWN_REQUEST_TYPE, now.day_index);
        break;
    }
}

#ifdef PLAYWISE_EDEN
void ptc_sysmodule_process_request_direct(PtcSysmodule *sysmodule,
    const char *request_text, const char *expected_request_id)
{
    if (!sysmodule || !request_text) return;
    process_request_text(sysmodule, request_text, expected_request_id);
}
#endif
