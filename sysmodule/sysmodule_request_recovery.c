#include "sysmodule_internal.h"

static bool process_disable_today_limit(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    bool disable_flag,
    PtcClockSnapshot now)
{
    PtcPctlSettingsSnapshot original_snapshot;
    PtcPctlSettingsSnapshot restored_snapshot;
    PtcPctlStatus before_status;
    PtcPctlStatus observed_status;
    PtcPctlStatus restored_status;
    PtcRules original_rules;
    PtcRules updated_rules;
    PtcRuntimeState runtime_state;
    PtcErrorCode err;
    PtcErrorCode restore_error = PTC_ERR_OK;
    bool rules_existed;
    bool rules_persisted = false;
    bool pctl_changed = false;
    bool raw_restored = false;
    bool timer_restored = false;
    char rules_path[320];

    memset(&original_snapshot, 0, sizeof(original_snapshot));
    memset(&restored_snapshot, 0, sizeof(restored_snapshot));
    memset(&before_status, 0, sizeof(before_status));
    memset(&observed_status, 0, sizeof(observed_status));
    memset(&restored_status, 0, sizeof(restored_status));
    if (disable_flag) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
    }
    err = check_expected_rules_sha256(sysmodule, request);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    PtcErrorCode schedule_error = schedule_grant_error(sysmodule, now);
    if (schedule_error != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true,
            schedule_error, now.day_index);
    }
    if (dock_blocks_grants(sysmodule, now)) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DOCK_ACTIVE, now.day_index);
    }
    if (eye_care_blocks_grants(sysmodule)) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_EYE_CARE_ACTIVE, now.day_index);
    }
    if (!load_rules(sysmodule, &original_rules)) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_RULES_INVALID, now.day_index);
    }
    if (!load_state(sysmodule, &runtime_state)) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_BAD_REQUEST, now.day_index);
    }
    err = sysmodule->pctl->vtable->read_status(sysmodule->pctl, ptc_weekday_from_day_index(now.day_index), &before_status);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    }
    if (!sysmodule->pctl->vtable->snapshot_settings ||
        sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &original_snapshot) != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_PCTL_BACKUP_FAILED, now.day_index);
    }

    updated_rules = original_rules;
    updated_rules.today_override.present = true;
    updated_rules.today_override.day_index = now.day_index;
    updated_rules.today_override.rule.mode = PTC_RULE_MODE_UNLIMITED;
    updated_rules.today_override.rule.minutes = 0;
    join_path(rules_path, sizeof(rules_path), sysmodule->app_root, "rules.json");
    rules_existed = sysmodule->storage->vtable->exists(sysmodule->storage, rules_path);

    pctl_changed = true;
    uint16_t disable_minutes;
    PtcPctlTargetMode disable_mode = ptc_compose_base_target(updated_rules.today_override.rule, &disable_minutes);
    err = apply_target(sysmodule, request, now, "release", disable_mode, disable_minutes);
    if (err == PTC_ERR_OK) {
        err = observe_target_with_optional_activation(sysmodule, request, now,
            "release", disable_mode, disable_minutes,
            "disable_today_limit", &observed_status);
    }
    if (err != PTC_ERR_OK) {
        goto disable_today_rollback;
    }
    if (!save_rules(sysmodule, &updated_rules)) {
        err = PTC_ERR_STORAGE_WRITE_FAILED;
        goto disable_today_rollback;
    }
    rules_persisted = true;
    append_event(sysmodule, request, "state_persisted", PTC_ERR_OK, "disable_today_limit");
    if (write_current_status_result(sysmodule, request, "release", false, now, true)) {
        (void)record_activity(sysmodule, request, now, 0, 0);
        recovery_clear(sysmodule);
        return true;
    }
    err = PTC_ERR_STORAGE_WRITE_FAILED;
    append_event(sysmodule, request, "result_write_failed", err, "disable_today_limit");

disable_today_rollback:
    if (pctl_changed) {
        restore_error = restore_snapshot_exact(sysmodule, &original_snapshot, &restored_snapshot, &restored_status,
            ptc_weekday_from_day_index(now.day_index), &raw_restored, &timer_restored);
        append_event(sysmodule, request,
            restore_error == PTC_ERR_OK ? "effect_restore" : "effect_restore_failed",
            restore_error, "disable_today_limit");
    }
    if (rules_persisted) {
        if (!restore_rules(sysmodule, &original_rules, rules_existed)) {
            restore_error = PTC_ERR_STORAGE_WRITE_FAILED;
        }
    }
    if (restore_error != PTC_ERR_OK) {
        err = PTC_ERR_PCTL_RESTORE_FAILED;
        write_disable_flag(sysmodule, "transaction_restore_failed\n");
    } else {
        recovery_clear(sysmodule);
    }
    return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
}

/* A bedtime snapshot can contain an enabled timer captured hours ago. An
   autonomous exit restores only settings; replaying that historical timer state
   would issue 1451 while the console may be asleep. Exact transaction rollback
   and explicit parent recovery keep their separate timer-restoration contract. */
static PtcErrorCode restore_bedtime_settings_only(PtcSysmodule *sysmodule,
    const PtcPctlSettingsSnapshot *snapshot)
{
    PtcPctlSettingsSnapshot restored;
    PtcPctlDebugSnapshot before;
    PtcPctlDebugSnapshot after;
    PtcErrorCode err;
    if (!sysmodule->pctl->vtable->restore_settings || !sysmodule->pctl->vtable->snapshot_settings)
        return PTC_ERR_PCTL_RESTORE_FAILED;
    take_pctl_debug_snapshot(sysmodule, &before);
    err = sysmodule->pctl->vtable->restore_settings(sysmodule->pctl, snapshot);
    if (err == PTC_ERR_OK) {
        err = sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &restored);
        if (err == PTC_ERR_OK && !ptc_pctl_settings_snapshot_equal(snapshot, &restored))
            err = PTC_ERR_PCTL_RESTORE_FAILED;
    }
    take_pctl_debug_snapshot(sysmodule, &after);
    append_pctl_debug(sysmodule, NULL, "bedtime_restore_settings", "release", NULL, err,
        last_pctl_ipc_result(sysmodule), &before, &after);
    return err;
}

PtcErrorCode restore_bedtime_base(PtcSysmodule *sysmodule, const PtcRequest *request,
    const PtcRules *rules,
    PtcRuntimeState *runtime_state, PtcClockSnapshot now, bool *rolled_back_out)
{
    PtcPctlSettingsSnapshot snapshot;
    PtcPctlSettingsSnapshot restored;
    PtcPctlStatus status;
    PtcPctlStatus observed;
    uint64_t snapshot_instance = 0;
    uint16_t snapshot_start_day = 0;
    bool raw_restored = false;
    bool timer_restored = false;
    bool rolled_back = false;
    PtcErrorCode err;
    if (rolled_back_out) *rolled_back_out = false;
    if (!runtime_state->bedtime_enforced) return PTC_ERR_OK;
    if (!recovery_begin(sysmodule, request, now)) return PTC_ERR_PCTL_BACKUP_FAILED;
    if (dock_policy_blocks(sysmodule, rules, runtime_state, now) || runtime_state->eye_care_resting) {
        /* Removing bedtime must not transiently reopen another restriction. */
        err = sysmodule->pctl->vtable->read_status(sysmodule->pctl,
            ptc_weekday_from_day_index(now.day_index), &observed);
        if (err != PTC_ERR_OK || !target_settings_observed(PTC_PCTL_TARGET_BLOCKED, 0, &observed))
            err = apply_target(sysmodule, request, now, "release", PTC_PCTL_TARGET_BLOCKED, 0);
        if (err != PTC_ERR_OK) {
            rolled_back = request != NULL && err != PTC_ERR_RECOVERY_FAILED && !recovery_path_exists(sysmodule);
            if (rolled_back_out) *rolled_back_out = rolled_back;
            return PTC_ERR_BEDTIME_RECOVERY_FAILED;
        }
        err = observe_target_with_optional_activation(sysmodule, request, now, "release",
            PTC_PCTL_TARGET_BLOCKED, 0, "bedtime_other_restriction", &observed);
        if (err != PTC_ERR_OK) {
            if (request && recovery_owned_by(sysmodule, request)) rolled_back = recovery_rollback(sysmodule);
            if (rolled_back_out) *rolled_back_out = rolled_back;
            return PTC_ERR_BEDTIME_RECOVERY_FAILED;
        }
    } else if (!runtime_state->schedule_recompose && now.day_index == runtime_state->bedtime_start_day_index &&
        load_bedtime_snapshot(sysmodule, &snapshot, &snapshot_instance, &snapshot_start_day) &&
        snapshot_instance == runtime_state->bedtime_window_instance_id &&
        snapshot_start_day == runtime_state->bedtime_start_day_index) {
        if (!request) {
            err = restore_bedtime_settings_only(sysmodule, &snapshot);
            if (err != PTC_ERR_OK) return PTC_ERR_BEDTIME_RECOVERY_FAILED;
        } else {
            err = restore_snapshot_exact(sysmodule, &snapshot, &restored, &status,
                ptc_weekday_from_day_index(now.day_index), &raw_restored, &timer_restored);
            if (err != PTC_ERR_OK || !raw_restored || !timer_restored) {
                if (recovery_owned_by(sysmodule, request)) rolled_back = recovery_rollback(sysmodule);
                if (rolled_back_out) *rolled_back_out = rolled_back;
                return PTC_ERR_BEDTIME_RECOVERY_FAILED;
            }
        }
    } else {
        PtcDayRule base = ptc_rules_today_rule(
            rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
        uint16_t base_minutes;
        PtcPctlTargetMode base_mode = ptc_compose_base_target(base, &base_minutes);
        err = apply_target(sysmodule, request, now, "release",
            base_mode, base_minutes);
        if (err != PTC_ERR_OK) {
            rolled_back = request != NULL && err != PTC_ERR_RECOVERY_FAILED && !recovery_path_exists(sysmodule);
            if (rolled_back_out) *rolled_back_out = rolled_back;
            return PTC_ERR_BEDTIME_RECOVERY_FAILED;
        }
        err = observe_target_with_optional_activation(sysmodule,
            runtime_state->schedule_recompose ? NULL : request, now,
            "release", base_mode, base_minutes,
            "bedtime_restore_base", &observed);
        if (err != PTC_ERR_OK) {
            if (request && recovery_owned_by(sysmodule, request)) rolled_back = recovery_rollback(sysmodule);
            if (rolled_back_out) *rolled_back_out = rolled_back;
            return PTC_ERR_BEDTIME_RECOVERY_FAILED;
        }
    }
    runtime_state->bedtime_enforced = false;
    runtime_state->bedtime_window_instance_id = 0;
    runtime_state->bedtime_start_day_index = 0;
    runtime_state->schedule_recompose = false;
    runtime_state->last_enforced_day_index = 0;
    runtime_state->last_enforced_mode = 0;
    runtime_state->last_enforced_minutes = 0;
    if (!save_state(sysmodule, runtime_state, now.unix_seconds)) {
        if (request && recovery_owned_by(sysmodule, request)) rolled_back = recovery_rollback(sysmodule);
        if (rolled_back_out) *rolled_back_out = rolled_back;
        return PTC_ERR_STORAGE_WRITE_FAILED;
    }
    clear_bedtime_snapshot(sysmodule);
    append_event(sysmodule, request, "bedtime_recovered", PTC_ERR_OK,
        now.day_index == snapshot_start_day ? "same_day_snapshot" : "current_day_rule");
    return PTC_ERR_OK;
}

static bool bedtime_instance_is_upcoming(const PtcRules *rules, PtcClockSnapshot now, uint64_t instance_id)
{
    unsigned int offset;
    PtcBedtimeEvaluation current = ptc_bedtime_evaluate(
        rules, now.day_index, ptc_weekday_from_day_index(now.day_index), now.minute_of_day);
    if (current.active && current.window_instance_id == instance_id) return true;
    for (offset = 0; offset < 8u; ++offset) {
        uint16_t day = (uint16_t)(now.day_index + offset);
        PtcEffectiveBedtime next = ptc_bedtime_resolve_start_day(
            rules, day, ptc_weekday_from_day_index(day));
        if (!next.window.enabled || (offset == 0u && now.minute_of_day >= next.window.start_minute)) continue;
        if (ptc_bedtime_window_instance_id(day, next.window.start_minute) == instance_id)
            return true;
    }
    return false;
}

static bool process_bedtime_recovery_request(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now)
{
    PtcRules rules;
    PtcRuntimeState state;
    PtcBedtimeEvaluation current;
    PtcErrorCode err;
    if (!load_rules(sysmodule, &rules) || !load_state(sysmodule, &state)) {
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_RULES_INVALID, now.day_index);
    }
    current = ptc_bedtime_evaluate(
        &rules, now.day_index, ptc_weekday_from_day_index(now.day_index), now.minute_of_day);
    if (request->type == PTC_REQUEST_CLEAR_BEDTIME_SKIP) {
        PtcRuntimeState before = state;
        bool active_window = current.active &&
            current.window_instance_id == request->bedtime_window_instance_id;
        PtcRuntimeState enforced;
        if (state.bedtime_skipped_instance_id != request->bedtime_window_instance_id ||
            !bedtime_instance_is_upcoming(&rules, now, request->bedtime_window_instance_id)) {
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_BEDTIME_INSTANCE_NOT_ACTIVE, now.day_index);
        }
        if (active_window && !recovery_begin(sysmodule, request, now)) {
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_PCTL_BACKUP_FAILED, now.day_index);
        }
        state.bedtime_skipped_instance_id = 0;
        if (active_window) state.last_enforced_mode = 0;
        if (!save_state(sysmodule, &state, now.unix_seconds)) {
            if (active_window) recovery_clear(sysmodule);
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
        }
        if (active_window) {
            int applied = ptc_sysmodule_enforce_request(sysmodule, request);
            bool confirmed = applied > 0 && load_state(sysmodule, &enforced) &&
                enforced.bedtime_enforced && !enforced.apply_pending_confirmation;
            if (!confirmed) {
                /* Enforce may already have rolled back and cleared the transaction. */
                bool rolled_back = !recovery_path_exists(sysmodule) || recovery_rollback(sysmodule);
                if (!rolled_back || !save_state(sysmodule, &before, now.unix_seconds))
                    write_disable_flag(sysmodule, "bedtime_skip_restore_failed\n");
                return finish_with_error(sysmodule, request, "release", false,
                    PTC_ERR_BEDTIME_RECOVERY_FAILED, now.day_index);
            }
        }
        (void)record_activity(sysmodule, request, now, 0, 0);
        {
            bool committed = write_current_status_result(sysmodule, request, "release",
                false, now, recovery_path_exists(sysmodule));
            if (committed) recovery_clear(sysmodule);
            else if (recovery_path_exists(sysmodule) && !recovery_rollback(sysmodule))
                write_disable_flag(sysmodule, "bedtime_skip_restore_failed\n");
            return committed;
        }
    }
    if (request->type == PTC_REQUEST_SKIP_BEDTIME) {
        if (!bedtime_instance_is_upcoming(&rules, now, request->bedtime_window_instance_id)) {
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_BEDTIME_INSTANCE_NOT_ACTIVE, now.day_index);
        }
        state.bedtime_skipped_instance_id = request->bedtime_window_instance_id;
    } else {
        rules.bedtime.enabled = false;
    }
    PtcScheduleEvaluation remaining = schedule_at(&rules, &state, now);
    if (remaining.school.active && state.bedtime_enforced) state.schedule_recompose = true;
    if (!remaining.school.active && current.active && state.bedtime_enforced &&
        (request->type == PTC_REQUEST_DISABLE_BEDTIME ||
         request->bedtime_window_instance_id == current.window_instance_id)) {
        bool rolled_back = false;
        err = restore_bedtime_base(sysmodule, request, &rules, &state, now, &rolled_back);
        if (err != PTC_ERR_OK) {
            if (!rolled_back) write_disable_flag(sysmodule, "bedtime_restore_failed\n");
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_BEDTIME_RECOVERY_FAILED, now.day_index);
        }
    }
    if (!save_rules(sysmodule, &rules) || !save_state(sysmodule, &state, now.unix_seconds)) {
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    }
    (void)record_activity(sysmodule, request, now, 0, 0);
    {
        bool committed = write_current_status_result(sysmodule, request, "release",
            false, now, recovery_path_exists(sysmodule));
        if (committed) recovery_clear(sysmodule);
        else if (recovery_path_exists(sysmodule) && !recovery_rollback(sysmodule))
            write_disable_flag(sysmodule, "bedtime_restore_failed\n");
        return committed;
    }
}

static PtcErrorCode update_school_skip(const PtcRules *rules, PtcRuntimeState *state,
    const PtcRequest *request, PtcClockSnapshot now)
{
    uint8_t weekday = ptc_weekday_from_day_index(now.day_index);
    uint64_t id = request->bedtime_window_instance_id;
    if (!ptc_school_find_window(rules, now.day_index, weekday, now.minute_of_day, id).active)
        return PTC_ERR_SCHOOL_INSTANCE_NOT_ACTIVE;

    uint64_t *empty = NULL;
    for (unsigned i = 0; i < PTC_SCHOOL_SKIP_CAPACITY; ++i) {
        uint64_t *slot = &state->school_skips.ids[i];
        if (*slot == id) {
            if (request->type == PTC_REQUEST_CLEAR_SCHOOL_SKIP) *slot = 0;
            return PTC_ERR_OK;
        }
        if (*slot && !ptc_school_find_window(rules, now.day_index, weekday, now.minute_of_day, *slot).active)
            *slot = 0;
        if (!*slot && !empty) empty = slot;
    }
    if (request->type == PTC_REQUEST_CLEAR_SCHOOL_SKIP) return PTC_ERR_SCHOOL_INSTANCE_NOT_ACTIVE;
    if (!empty) return PTC_ERR_SCHOOL_SKIP_LIMIT;
    *empty = id;
    return PTC_ERR_OK;
}

static PtcErrorCode school_requirements(PtcSysmodule *sysmodule, const PtcRules *rules)
{
#ifdef PLAYWISE_EDEN
    (void)sysmodule;
    (void)rules;
#else
    char fingerprint[65];
    if (!rules->bedtime.confirmation_version || rules->bedtime.official_setting_confirmed_at <= 0 ||
        !sysmodule_environment_fingerprint(sysmodule, fingerprint) ||
        strcmp(rules->bedtime.confirmed_environment, fingerprint) != 0)
        return PTC_ERR_BEDTIME_CONFIRMATION_REQUIRED;
    if (!rules->school.enabled && !bedtime_overlay_verified(sysmodule) &&
        !rules->bedtime.unverified_overlay_risk_accepted) return PTC_ERR_OVERLAY_UNVERIFIED;
#endif
    return PTC_ERR_OK;
}

static bool process_school_request(PtcSysmodule *sysmodule, const PtcRequest *request,
    bool disabled, PtcClockSnapshot now)
{
    bool save_policy = request->type == PTC_REQUEST_SET_SCHOOL_POLICY;
    PtcErrorCode err = PTC_ERR_OK;
    PtcRules rules;
    PtcRuntimeState state;
    if (disabled && request->type != PTC_REQUEST_SKIP_SCHOOL)
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
    err = check_expected_rules_sha256(sysmodule, request);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    if (!load_rules_for_day(sysmodule, now.day_index, &rules) || !load_state(sysmodule, &state))
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_RULES_INVALID, now.day_index);
    PtcScheduleEvaluation before = schedule_at(&rules, &state, now);
    if (save_policy) {
        if (request->school_policy.enabled) err = school_requirements(sysmodule, &rules);
        rules.school = request->school_policy;
        uint8_t weekday = ptc_weekday_from_day_index(now.day_index);
        for (unsigned i = 0; i < PTC_SCHOOL_SKIP_CAPACITY; ++i) {
            uint64_t id = state.school_skips.ids[i];
            if (id && !ptc_school_find_window(&rules, now.day_index, weekday, now.minute_of_day, id).active)
                state.school_skips.ids[i] = 0;
        }
    } else {
        err = update_school_skip(&rules, &state, request, now);
    }
    if (err != PTC_ERR_OK)
        return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
    PtcScheduleEvaluation after = schedule_at(&rules, &state, now);
    bool changed_now = before.school.active != after.school.active ||
        (before.school.active && before.school.window_instance_id != after.school.window_instance_id);
    if (!recovery_begin(sysmodule, request, now))
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_PCTL_BACKUP_FAILED, now.day_index);
    if (changed_now && !disabled) state.last_enforced_mode = 0;
    if (state.bedtime_enforced && (before.school.active || after.school.active))
        state.schedule_recompose = true;
    if ((save_policy && !save_rules(sysmodule, &rules)) || !save_state(sysmodule, &state, now.unix_seconds)) {
        err = PTC_ERR_STORAGE_WRITE_FAILED;
    } else if (changed_now && disabled && state.bedtime_enforced && !after.bedtime.active && !after.school.active) {
        bool rolled_back = false;
        err = restore_bedtime_base(sysmodule, request, &rules, &state, now, &rolled_back);
        if (err != PTC_ERR_OK && !rolled_back && !recovery_owned_by(sysmodule, request)) {
            write_disable_flag(sysmodule, "school_transaction_restore_failed\n");
            err = PTC_ERR_RECOVERY_FAILED;
        }
    } else if (changed_now && !disabled &&
        (!ptc_sysmodule_enforce_request(sysmodule, request) || !load_state(sysmodule, &state) ||
         state.apply_pending_confirmation)) {
        err = PTC_ERR_PCTL_EFFECT_NOT_OBSERVED;
    }
    if (err == PTC_ERR_OK && !record_activity(sysmodule, request, now, 0, 0))
        err = PTC_ERR_STORAGE_WRITE_FAILED;
    if (err == PTC_ERR_OK && write_current_status_result(sysmodule, request, "release", false, now, true)) {
        recovery_clear(sysmodule);
        return true;
    }
    if (recovery_owned_by(sysmodule, request) && !recovery_rollback(sysmodule)) {
        write_disable_flag(sysmodule, "school_transaction_restore_failed\n");
        err = PTC_ERR_RECOVERY_FAILED;
    }
    return finish_with_error(sysmodule, request, "release", false,
        err == PTC_ERR_OK ? PTC_ERR_STORAGE_WRITE_FAILED : err, now.day_index);
}

static bool process_overlay_ready(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now)
{
    char path[320];
    char text[512];
    /* Match release preflight: source/toolchain metadata can exceed 1 KiB. */
    char build[4096];
    char build_release_id[96];
    char fingerprint[65];
    join_path(path, sizeof(path), sysmodule->app_root, "build.json");
    if (!sysmodule->storage->vtable->read_text(sysmodule->storage, path, build, sizeof(build)) ||
        !json_string(build, "release_id", build_release_id, sizeof(build_release_id)) ||
        strcmp(build_release_id, request->overlay_release_id) != 0 ||
        !sysmodule_environment_fingerprint(sysmodule, fingerprint) ||
        strcmp(fingerprint, request->environment_fingerprint) != 0) {
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_OVERLAY_UNVERIFIED, now.day_index);
    }
    join_path(path, sizeof(path), sysmodule->app_root, "overlay/ready.json");
    snprintf(text, sizeof(text),
        "{\"version\":1,\"release_id\":\"%s\",\"boot_id\":\"%s\","
        "\"environment_fingerprint\":\"%s\",\"confirmed_at\":%lld}\n",
        build_release_id, sysmodule->boot_id, request->environment_fingerprint,
        (long long)now.unix_seconds);
    if (!sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, text)) {
        return finish_with_error(sysmodule, request, "release", false,
            PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    }
    return write_current_status_result(sysmodule, request, "release",
        false, now, false);
}

bool process_recovery_request_surface(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    bool disable_flag,
    PtcClockSnapshot now)
{
    switch (request->type) {
    case PTC_REQUEST_DISABLE_TODAY_LIMIT:
        (void)process_disable_today_limit(sysmodule, request, disable_flag, now);
        return true;
    case PTC_REQUEST_SET_SCHOOL_POLICY:
    case PTC_REQUEST_SKIP_SCHOOL:
    case PTC_REQUEST_CLEAR_SCHOOL_SKIP:
        (void)process_school_request(sysmodule, request, disable_flag, now);
        return true;
    case PTC_REQUEST_SKIP_BEDTIME:
    case PTC_REQUEST_CLEAR_BEDTIME_SKIP:
    case PTC_REQUEST_DISABLE_BEDTIME:
        if (request->type == PTC_REQUEST_CLEAR_BEDTIME_SKIP && disable_flag) {
            (void)finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_DISABLED, now.day_index);
            return true;
        }
        (void)process_bedtime_recovery_request(sysmodule, request, now);
        return true;
    case PTC_REQUEST_OVERLAY_READY:
        (void)process_overlay_ready(sysmodule, request, now);
        return true;
    default:
        return false;
    }
}
