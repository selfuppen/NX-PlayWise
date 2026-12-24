#include "sysmodule_internal.h"

#ifndef PLAYWISE_DEVICE_LAB
static bool pending_eye_rest_deadline(PtcSysmodule *sysmodule, const PtcRules *rules, int64_t *deadline);
#endif
/* 轮末刷新唤醒提示；规则/日历由调用者每个轮次只加载一次后传入。 */
static void refresh_wait_hints(PtcSysmodule *sysmodule, const PtcRules *rules, bool rules_ok);

void reset_eye_care_cycle(PtcRuntimeState *state, uint16_t day_index)
{
    state->eye_care_day_index = day_index;
    state->eye_care_accumulated_minutes = 0;
    state->eye_care_last_used_minutes = 0;
    state->eye_care_usage_known = false;
    state->eye_care_resting = false;
    state->eye_care_rest_deadline = 0;
    state->eye_care_break_id = 0;
    state->eye_care_idle_since = 0;
    state->eye_cycle_used_ns = 0;
    state->eye_usage_counter.known = false;
    state->eye_usage_migrated = false;
    state->eye_usage_boundary_gap = false;
}

PtcClockSnapshot usage_sample_clock(PtcSysmodule *sysmodule, PtcClockSnapshot request_now)
{
    PtcClockSnapshot after = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (after.day_index != request_now.day_index || after.unix_seconds < request_now.unix_seconds)
        after.unix_seconds = 0;
    return after;
}

PtcClockSnapshot result_completed_clock(PtcSysmodule *sysmodule, PtcClockSnapshot request_now)
{
    PtcClockSnapshot after = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (after.day_index != request_now.day_index || after.unix_seconds < request_now.unix_seconds)
        return request_now;
    return after;
}

bool direct_usage_sample(const PtcPctlStatus *status, PtcClockSnapshot now, PtcUsageCounter *out)
{
    memset(out, 0, sizeof(*out));
    out->source = PTC_USAGE_SOURCE_PCTL_1952;
    if (!status->usage_supported || !status->usage_available || status->usage_result != 0 ||
        status->usage_ns > INT64_MAX || status->usage_day_index != now.day_index ||
        status->usage_captured_at <= 0 || now.unix_seconds < status->usage_captured_at ||
        now.unix_seconds - status->usage_captured_at > 10) return false;
    out->known = true;
    out->day_index = status->usage_day_index;
    out->total_ns = status->usage_ns;
    out->captured_at = status->usage_captured_at;
    return true;
}

bool eye_care_sample_direct(const PtcRules *rules, PtcRuntimeState *state,
    const PtcPctlStatus *status, PtcClockSnapshot now, bool dock_blocked)
{
    PtcUsageCounter sample;
    PtcUsageStep step;
    uint64_t delta, total;
    const uint64_t max_cycle = UINT64_C(240) * PTC_USAGE_MINUTE_NS;
    PtcDayRule day_rule = ptc_rules_today_rule(rules, now.day_index,
        ptc_weekday_from_day_index(now.day_index));
    if (!direct_usage_sample(status, now, &sample)) {
        state->eye_care_usage_known = false;
        state->eye_care_idle_since = 0;
        return false;
    }
    if (day_rule.mode == PTC_RULE_MODE_LIMIT &&
        sample.total_ns >= (uint64_t)day_rule.minutes * PTC_USAGE_MINUTE_NS) {
        reset_eye_care_cycle(state, now.day_index);
        state->eye_usage_counter.source = sample.source;
        return true;
    }
    /* Unlimited allowance does not need an enabled allowance timer: 1952 is
       independent. Require its actual unblocked native state before accepting
       that path; a stopped limited timer or temporary PIN remains untrusted. */
    bool true_unlimited = day_rule.mode == PTC_RULE_MODE_UNLIMITED && status->unrestricted_today &&
        status->restricted_now_available && !status->restricted_now;
    if (dock_blocked || status->blocked_today ||
        (status->restricted_now_available && status->restricted_now) ||
        (status->limited_today && ptc_pctl_remaining_exhausted(status)) ||
        (status->temporary_unlocked_available && status->temporary_unlocked) ||
        (!true_unlimited && (!status->play_timer_enabled_available || !status->play_timer_enabled))) {
        state->eye_care_usage_known = false;
        state->eye_care_idle_since = 0;
        return false;
    }
    if (state->eye_usage_counter.source != sample.source) {
        state->eye_cycle_used_ns = (uint64_t)state->eye_care_accumulated_minutes * PTC_USAGE_MINUTE_NS;
        if (state->eye_cycle_used_ns > max_cycle) state->eye_cycle_used_ns = max_cycle;
        state->eye_usage_migrated = state->eye_cycle_used_ns != 0;
    }
    step = ptc_usage_counter_step(&state->eye_usage_counter, &sample, &delta);
    if (step == PTC_USAGE_UNKNOWN) {
        state->eye_care_usage_known = false;
        state->eye_care_idle_since = 0;
        return false;
    }
    if (step == PTC_USAGE_NEXT_DAY) state->eye_usage_boundary_gap = true;
    total = delta > max_cycle - state->eye_cycle_used_ns ? max_cycle : state->eye_cycle_used_ns + delta;
    state->eye_cycle_used_ns = total;
    if (step == PTC_USAGE_BASELINE || step == PTC_USAGE_NEXT_DAY || delta != 0 || state->eye_care_idle_since == 0 ||
        state->eye_care_idle_since > sample.captured_at) state->eye_care_idle_since = sample.captured_at;
    else if (sample.captured_at - state->eye_care_idle_since >= (int64_t)rules->eye_care.rest_minutes * 60) {
        state->eye_cycle_used_ns = 0;
        state->eye_usage_migrated = state->eye_usage_boundary_gap = false;
    }
    state->eye_care_accumulated_minutes = (uint16_t)(state->eye_cycle_used_ns / PTC_USAGE_MINUTE_NS);
    uint64_t minutes = sample.total_ns / PTC_USAGE_MINUTE_NS;
    state->eye_care_last_used_minutes = minutes > UINT16_MAX ? UINT16_MAX : (uint16_t)minutes;
    state->eye_care_day_index = now.day_index;
    state->eye_care_usage_known = true;
    return true;
}

static void schedule_dock_probe(PtcSysmodule *sysmodule, const PtcRules *rules,
    const PtcRuntimeState *state, const PtcPctlStatus *status, PtcClockSnapshot now)
{
    /* A direct usage observation already has a five-second sampling period.
       Only bridge the first three seconds of an unrestricted, stable pass. */
    const uint64_t margin = UINT64_C(15000000000);
    const uint64_t limit = (uint64_t)rules->dock_policy.undocked_daily_minutes * PTC_USAGE_MINUTE_NS;
    if (!dock_policy_enabled(rules) || !sysmodule->reason_observation.reliable ||
        sysmodule->reason_observation.restricted || status->temporary_unlocked ||
        !status->play_timer_enabled_available || !status->play_timer_enabled ||
        rules->eye_care.enabled || state->eye_care_resting || state->bedtime_enforced || state->dock_enforced ||
        !state->dock_usage_known || state->dock_interval_unknown || !state->dock_usage_counter.known ||
        state->dock_usage_counter.source != PTC_USAGE_SOURCE_PCTL_1952 ||
        state->dock_usage_counter.captured_at != now.unix_seconds || state->dock_last_mode == PTC_OPERATION_MODE_UNKNOWN ||
        (status->limited_today && (!status->remaining_ns_available || status->remaining_ns <= (int64_t)margin)) ||
        (rules->dock_policy.undocked_limit_enabled &&
            (state->undocked_used_ns >= limit || limit - state->undocked_used_ns <= margin)) ||
        now.unix_seconds <= 0 || now.unix_seconds > INT64_MAX - 3) return;
    sysmodule->dock_probe_mode = state->dock_last_mode;
    sysmodule->dock_probe_at = now.unix_seconds;
    sysmodule->dock_recheck_at = now.unix_seconds + 3;
}

static void flush_pending_activity(PtcSysmodule *sysmodule, PtcClockSnapshot now)
{
    uint8_t mask = sysmodule->pending_activity_mask;
    uint16_t eye_minutes = sysmodule->pending_eye_minutes;
    uint16_t dock_minutes = sysmodule->pending_dock_minutes;
    sysmodule->pending_activity_mask = 0;
    sysmodule->pending_eye_minutes = 0;
    sysmodule->pending_dock_minutes = 0;
    if (mask & 0x01u) (void)record_activity_action(sysmodule, now, "eye_care_rest_start", eye_minutes, eye_minutes);
    if (mask & 0x02u) (void)record_activity_action(sysmodule, now, "eye_care_rest_end", 0, 0);
    if (mask & 0x04u) (void)record_activity_action(sysmodule, now, "bedtime_start", 0, 0);
    if (mask & 0x08u) (void)record_activity_action(sysmodule, now, "school_start", 0, 0);
    if (mask & 0x10u) (void)record_activity_action(sysmodule, now, "dock_limit_start", dock_minutes, dock_minutes);
    if (mask & 0x20u) (void)record_activity_action(sysmodule, now, "dock_limit_end", 0, 0);
}

static void note_daily_limit_transition(PtcSysmodule *sysmodule, PtcDayRule active_rule,
    PtcPctlTargetMode target_mode, const PtcPctlStatus *observed_status,
    PtcRuntimeState *runtime_state, PtcClockSnapshot now)
{
    if (!observed_status || !runtime_state) return;
    if (runtime_state->daily_limit_enforced && runtime_state->daily_limit_day_index != now.day_index) {
        runtime_state->daily_limit_enforced = false;
        runtime_state->daily_limit_day_index = 0;
        (void)save_state(sysmodule, runtime_state, now.unix_seconds);
    }
    bool temp_unlocked = observed_status->temporary_unlocked_available && observed_status->temporary_unlocked;
    bool exhausted = target_mode != PTC_PCTL_TARGET_BLOCKED && !temp_unlocked &&
        active_rule.mode == PTC_RULE_MODE_LIMIT && observed_status->limited_today &&
        !observed_status->blocked_today && observed_status->remaining_available &&
        ptc_pctl_remaining_exhausted(observed_status);
    if (exhausted && !runtime_state->daily_limit_enforced) {
        runtime_state->daily_limit_enforced = true;
        runtime_state->daily_limit_day_index = now.day_index;
        if (save_state(sysmodule, runtime_state, now.unix_seconds)) {
            (void)record_activity_action(sysmodule, now, "daily_limit_reached",
                active_rule.minutes, active_rule.minutes);
        }
        return;
    }
    bool cleared = runtime_state->daily_limit_enforced &&
        runtime_state->daily_limit_day_index == now.day_index &&
        (target_mode == PTC_PCTL_TARGET_UNLIMITED ||
         (target_mode == PTC_PCTL_TARGET_LIMIT && observed_status->limited_today &&
          observed_status->remaining_available && !ptc_pctl_remaining_exhausted(observed_status)));
    if (cleared) {
        runtime_state->daily_limit_enforced = false;
        if (save_state(sysmodule, runtime_state, now.unix_seconds)) {
            (void)record_activity_action(sysmodule, now, "daily_limit_cleared", 0, 0);
        }
    }
}

static int enforce_request(PtcSysmodule *sysmodule, const PtcRequest *request,
    const PtcRules *tick_rules, uint16_t rules_day_index, PtcControlObservation *summary_observation,
    bool active_setup)
{
    sysmodule->dock_recheck_at = 0;
    ++sysmodule->reason_observation.revision;
    sysmodule->reason_observation.reliable = false;
    PtcRuntimeConfig config;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcClockSnapshot now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    PtcDayRule active_rule;
    PtcBedtimeEvaluation bedtime;
    PtcPctlStatus observed_status;
    PtcPctlStatus eye_usage_status;
    PtcControlObservation observation = {0};
    bool eye_direct;
    PtcErrorCode eye_usage_error = PTC_ERR_PCTL_READ_FAILED;
    PtcPctlTargetMode target_mode;
    uint16_t target_minutes;
    char disable_path[320];
    PtcSetupState setup;
    PtcErrorCode err;
    bool bedtime_should_enforce;
    bool dock_should_enforce;
    bool eye_state_changed = false;
    bool eye_enter = false;
    bool eye_exit = false;
    bool bedtime_snapshot_transferred = false;
    PtcRuntimeState previous_eye_state;
    uint16_t base_minutes = 0;
    PtcPctlTargetMode base_mode;

    if (!load_config(sysmodule, &config)) {
        return 0;
    }
    if (!active_setup && (!load_setup_state(sysmodule, &setup) || strcmp(setup.phase, "active") != 0)) {
        return 0;
    }
    join_path(disable_path, sizeof(disable_path), sysmodule->app_root, "flags/disable.flag");
    if (sysmodule->storage->vtable->exists(sysmodule->storage, disable_path)) {
        return 0;
    }
    /* Reuse the validated rules on the same day. Preserve a fresh attempt if
       the scheduler's load failed or enforcement crosses a date boundary. */
    bool reuse_rules = tick_rules && rules_day_index == now.day_index;
    if (reuse_rules) rules = *tick_rules;
    if ((!reuse_rules && !load_rules_for_day(sysmodule, now.day_index, &rules)) ||
        !load_state(sysmodule, &runtime_state)) {
        append_event(sysmodule, NULL, "result_error", PTC_ERR_RULES_INVALID, "enforce");
        return 0;
    }
    if (runtime_state.apply_pending_confirmation) {
        if (!recovery_path_exists(sysmodule) || !recovery_owned_by(sysmodule, request)) {
            write_disable_flag(sysmodule, "pending_confirmation_transaction_missing\n");
            return 0;
        }
        PtcPctlStatus pending_status;
        PtcErrorCode pending_err = sysmodule->pctl->vtable->read_status(
            sysmodule->pctl, ptc_weekday_from_day_index(now.day_index), &pending_status);
        if (pending_err == PTC_ERR_OK && target_settings_observed(
                runtime_state.pending_mode, runtime_state.pending_minutes, &pending_status)) {
            runtime_state.apply_pending_confirmation = false;
            runtime_state.apply_confirmation_deadline = 0;
            runtime_state.pending_mode = 0;
            runtime_state.pending_minutes = 0;
            if (!save_state(sysmodule, &runtime_state, now.unix_seconds)) {
                write_disable_flag(sysmodule, "pending_confirmation_state_failed\n");
                return 0;
            }
            append_event(sysmodule, NULL, "effect_observed", PTC_ERR_OK, "enforce_pending_confirmation");
            recovery_clear(sysmodule);
            flush_pending_activity(sysmodule, now);
        } else if (now.unix_seconds < runtime_state.apply_confirmation_deadline) {
            return 0;
        } else {
            sysmodule->pending_activity_mask = 0;
            sysmodule->pending_eye_minutes = 0;
            sysmodule->pending_dock_minutes = 0;
            append_event(sysmodule, NULL, "pctl_apply_failed", PTC_ERR_PCTL_EFFECT_NOT_OBSERVED,
                "enforce_pending_confirmation_timeout");
            if (!recovery_rollback(sysmodule)) {
                write_disable_flag(sysmodule, "pending_confirmation_restore_failed\n");
            }
            return 0;
        }
    }
    bool prev_bedtime_enforced = runtime_state.bedtime_enforced;
    bool prev_was_school = prev_bedtime_enforced &&
        ptc_schedule_id_is_school(runtime_state.bedtime_window_instance_id);
    bool prev_dock_enforced = runtime_state.dock_enforced;
    active_rule = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
    PtcScheduleEvaluation schedule = schedule_at(&rules, &runtime_state, now);
    bedtime = schedule.bedtime.active ? schedule.bedtime : schedule.school;
    bedtime_should_enforce = bedtime.active;
    bool next_is_school = !schedule.bedtime.active && schedule.school.active;
    bool schedule_handover = prev_bedtime_enforced && bedtime_should_enforce &&
        (prev_was_school != next_is_school);
    bool schedule_mode_changed = (schedule.school.active && !runtime_state.schedule_recompose) || schedule_handover;
    PtcOperationModeStatus dock_mode = { PTC_OPERATION_MODE_UNKNOWN, false, false };
    previous_eye_state = runtime_state;
    dock_sample_usage_observed_mode(sysmodule, &rules, &runtime_state, now, &observation, &dock_mode);
    /* Commit observed usage before taking a control transaction preimage: a
       failed restriction write must never roll back consumption already seen.
       Sampling-only progress may be coalesced; recovery_begin flushes it. */
    if (memcmp(&previous_eye_state, &runtime_state, sizeof(runtime_state)) != 0 &&
        !save_state_sampled(sysmodule, &runtime_state, now.unix_seconds)) {
        write_disable_flag(sysmodule, "dock_usage_save_failed\n");
        return 0;
    }
    dock_should_enforce = dock_policy_blocks_with_mode(&rules, &runtime_state, now, dock_mode);
    base_mode = ptc_compose_base_target(active_rule, &base_minutes);
    memset(&eye_usage_status, 0, sizeof(eye_usage_status));
    if (rules.eye_care.enabled && !runtime_state.eye_care_resting && !bedtime_should_enforce)
        eye_usage_error = read_control_observation(sysmodule, now, &observation, &eye_usage_status);
    eye_direct = eye_usage_status.usage_supported ||
        runtime_state.eye_usage_counter.source == PTC_USAGE_SOURCE_PCTL_1952;
    /* Daily usage rolls over; the eye-care cycle and rest deadline do not. */
    if (!eye_direct && runtime_state.eye_care_day_index != now.day_index) {
        runtime_state.eye_care_day_index = now.day_index;
        runtime_state.eye_care_last_used_minutes = 0;
    }
    if (!rules.eye_care.enabled ||
        bedtime_should_enforce ||
        (eye_direct && active_rule.mode == PTC_RULE_MODE_LIMIT && runtime_state.eye_usage_counter.known &&
         runtime_state.eye_usage_counter.day_index == now.day_index &&
         runtime_state.eye_usage_counter.total_ns >= (uint64_t)active_rule.minutes * PTC_USAGE_MINUTE_NS) ||
        (!eye_direct && active_rule.mode == PTC_RULE_MODE_LIMIT && runtime_state.eye_care_usage_known &&
         runtime_state.eye_care_last_used_minutes >= active_rule.minutes)) {
        eye_exit = runtime_state.eye_care_resting;
        reset_eye_care_cycle(&runtime_state, now.day_index);
        eye_state_changed = memcmp(&previous_eye_state, &runtime_state, sizeof(runtime_state)) != 0;
    } else if (runtime_state.eye_care_resting) {
        /* A backward clock step must not strand the child in a forced rest:
           cap the remaining rest at the configured window so a wall-clock that
           moved back cannot push the deadline arbitrarily far ahead. Mirrors the
           eye_care_idle_since backward-jump guard below; a no-op in forward time
           because now never trails the moment the rest began. */
        int64_t max_deadline = now.unix_seconds + (int64_t)rules.eye_care.rest_minutes * 60;
        if (runtime_state.eye_care_rest_deadline > max_deadline) {
            runtime_state.eye_care_rest_deadline = max_deadline;
        }
        if (now.unix_seconds >= runtime_state.eye_care_rest_deadline) {
            eye_exit = true;
            reset_eye_care_cycle(&runtime_state, now.day_index);
            eye_state_changed = true;
        }
    } else if (eye_direct) {
        bool known = eye_care_sample_direct(&rules, &runtime_state, &eye_usage_status,
            usage_sample_clock(sysmodule, now), dock_should_enforce);
        /* Commit consumption before the control transaction preimage. A failed
           rest write may undo the rest, never the observed consumption. */
        if (memcmp(&previous_eye_state, &runtime_state, sizeof(runtime_state)) != 0 &&
            !save_state_sampled(sysmodule, &runtime_state, now.unix_seconds)) {
            write_disable_flag(sysmodule, "eye_care_usage_save_failed\n");
            return 0;
        }
        if (known && runtime_state.eye_cycle_used_ns >=
                (uint64_t)rules.eye_care.play_minutes * PTC_USAGE_MINUTE_NS) {
            eye_enter = true;
            runtime_state.eye_care_resting = true;
            runtime_state.eye_care_rest_deadline = now.unix_seconds + (int64_t)rules.eye_care.rest_minutes * 60;
            runtime_state.eye_care_break_id = ((uint64_t)now.day_index << 32) |
                ((uint64_t)now.unix_seconds & UINT64_C(0xffffffff));
            if (!runtime_state.eye_care_break_id) runtime_state.eye_care_break_id = 1;
        }
    } else if (dock_should_enforce) {
        runtime_state.eye_care_idle_since = 0;
    } else {
        PtcPctlStatus usage = eye_usage_status;
        if (eye_usage_error == PTC_ERR_OK &&
            usage.limited_today && usage.configured_minutes_available &&
            usage.configured_minutes == base_minutes && usage.remaining_available &&
            usage.remaining_minutes <= base_minutes &&
            usage.play_timer_enabled_available &&
            (usage.play_timer_enabled || runtime_state.eye_care_usage_known)) {
            uint16_t used = (uint16_t)(base_minutes - usage.remaining_minutes);
            if (runtime_state.eye_care_usage_known && used >= runtime_state.eye_care_last_used_minutes) {
                if (used == runtime_state.eye_care_last_used_minutes) {
                    if (runtime_state.eye_care_idle_since == 0 || runtime_state.eye_care_idle_since > now.unix_seconds)
                        runtime_state.eye_care_idle_since = now.unix_seconds;
                    if (now.unix_seconds - runtime_state.eye_care_idle_since >= (int64_t)rules.eye_care.rest_minutes * 60)
                        runtime_state.eye_care_accumulated_minutes = 0;
                } else {
                    uint32_t total = (uint32_t)runtime_state.eye_care_accumulated_minutes +
                        used - runtime_state.eye_care_last_used_minutes;
                    runtime_state.eye_care_accumulated_minutes = total > 240u ? 240u : (uint16_t)total;
                    /* Equal readings after wake can prove the intervening rest
                       even when the scheduler was suspended during sleep. */
                    runtime_state.eye_care_idle_since = now.unix_seconds;
                }
            } else {
                runtime_state.eye_care_idle_since = now.unix_seconds;
            }
            runtime_state.eye_care_last_used_minutes = used;
            runtime_state.eye_care_usage_known = true;
            if (active_rule.mode == PTC_RULE_MODE_LIMIT && used >= active_rule.minutes) {
                reset_eye_care_cycle(&runtime_state, now.day_index);
            } else if (runtime_state.eye_care_accumulated_minutes >= rules.eye_care.play_minutes) {
                eye_enter = true;
                runtime_state.eye_care_resting = true;
                runtime_state.eye_care_rest_deadline = now.unix_seconds +
                    (int64_t)rules.eye_care.rest_minutes * 60;
                runtime_state.eye_care_break_id =
                    ((uint64_t)now.day_index << 32) | ((uint64_t)now.unix_seconds & 0xffffffffu);
                if (!runtime_state.eye_care_break_id) runtime_state.eye_care_break_id = 1;
            }
        } else {
            /* Retain the reliable baseline; unknown intervals cannot prove rest. */
            runtime_state.eye_care_idle_since = 0;
        }
        eye_state_changed = memcmp(&previous_eye_state, &runtime_state, sizeof(runtime_state)) != 0;
    }
    eye_state_changed = memcmp(&previous_eye_state, &runtime_state, sizeof(runtime_state)) != 0;
    if (eye_enter) {
        PtcPctlSettingsSnapshot eye_snapshot;
        if (!sysmodule->pctl->vtable->snapshot_settings ||
            sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &eye_snapshot) != PTC_ERR_OK ||
            !save_eye_care_snapshot(sysmodule, &eye_snapshot, now.unix_seconds)) {
            append_event(sysmodule, NULL, "pctl_backup_failed", PTC_ERR_PCTL_BACKUP_FAILED, "eye_care_entry");
            runtime_state = previous_eye_state;
            return 0;
        }
    }
    if (dock_should_enforce && !runtime_state.dock_enforced) {
        PtcPctlSettingsSnapshot snapshot;
        uint64_t instance;
        uint16_t start_day;
        bool snapshot_ok = runtime_state.bedtime_enforced
            ? load_bedtime_snapshot(sysmodule, &snapshot, &instance, &start_day)
            : runtime_state.eye_care_resting && !eye_enter
                ? load_eye_care_snapshot(sysmodule, &snapshot)
                : sysmodule->pctl->vtable->snapshot_settings &&
                    sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &snapshot) == PTC_ERR_OK;
        if (!snapshot_ok || !recovery_begin(sysmodule, request, now) ||
            !save_dock_snapshot(sysmodule, &snapshot, now.unix_seconds)) {
            append_event(sysmodule, request, "pctl_backup_failed", PTC_ERR_PCTL_BACKUP_FAILED, "dock_entry");
            if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "dock_snapshot_restore_failed\n");
            return 0;
        }
    }
    if (eye_exit && bedtime_should_enforce && !runtime_state.bedtime_enforced) {
        PtcPctlSettingsSnapshot eye_snapshot;
        if (!load_eye_care_snapshot(sysmodule, &eye_snapshot) || !recovery_begin(sysmodule, request, now) ||
            !save_bedtime_snapshot(sysmodule, &eye_snapshot, &bedtime, now.unix_seconds)) {
            append_event(sysmodule, NULL, "pctl_backup_failed", PTC_ERR_PCTL_BACKUP_FAILED,
                "eye_care_bedtime_handover");
            if (recovery_owned_by(sysmodule, request) && !recovery_rollback(sysmodule))
                write_disable_flag(sysmodule, "schedule_snapshot_restore_failed\n");
            return 0;
        }
        bedtime_snapshot_transferred = true;
    }
    /* The snapshot belongs to the continuous block, not its displayed window. */
    bool restore_bedtime = runtime_state.bedtime_enforced && !bedtime_should_enforce;
    if (restore_bedtime) {
        bool rolled_back = false;
        observation.sampled = false;
        err = restore_bedtime_base(sysmodule, request, &rules, &runtime_state, now, &rolled_back);
        if (err != PTC_ERR_OK) {
            if (!request || !rolled_back) write_disable_flag(sysmodule, "bedtime_restore_failed\n");
            append_event(sysmodule, NULL, "pctl_apply_failed", PTC_ERR_BEDTIME_RECOVERY_FAILED,
                "bedtime_exit");
            return 0;
        }
        if (!request) recovery_clear(sysmodule);
        (void)record_activity_action(sysmodule, now, prev_was_school ? "school_end" : "bedtime_end", 0, 0);
    }
    target_mode = bedtime_should_enforce || runtime_state.eye_care_resting || dock_should_enforce
        ? PTC_PCTL_TARGET_BLOCKED : base_mode;
    target_minutes = target_mode == PTC_PCTL_TARGET_BLOCKED ? 0u : base_minutes;
    if (runtime_state.last_enforced_day_index == now.day_index &&
        runtime_state.last_enforced_mode == target_mode &&
        runtime_state.last_enforced_minutes == target_minutes &&
        runtime_state.bedtime_enforced == bedtime_should_enforce &&
        runtime_state.dock_enforced == dock_should_enforce &&
        !schedule_mode_changed) {
        /* Fast path: the composed target is unchanged from the last tick. A
           transient read_status failure is treated as "assume still in effect"
           (do not act on unknown state); if PCTL had actually lost the setting
           while reads keep failing, the next successful read re-asserts it
           through the full path below. */
        if (read_control_observation(sysmodule, now, &observation, &observed_status) != PTC_ERR_OK ||
            target_settings_observed(target_mode, target_minutes, &observed_status)) {
            if (eye_state_changed && !save_state_sampled(sysmodule, &runtime_state, now.unix_seconds)) {
                write_disable_flag(sysmodule, "eye_care_state_failed\n");
                return 0;
            }
            if (eye_exit) {
                clear_eye_care_snapshot(sysmodule);
                (void)record_activity_action(sysmodule, now, "eye_care_rest_end", 0, 0);
            }
            if (observation.sampled && observation.error == PTC_ERR_OK) {
                note_daily_limit_transition(sysmodule, active_rule, target_mode,
                    &observed_status, &runtime_state, now);
                ptc_sysmodule_note_reason(sysmodule, &rules, &runtime_state, &observed_status, now);
                if (tick_rules && !request && !restore_bedtime)
                    schedule_dock_probe(sysmodule, &rules, &runtime_state, &observed_status, now);
                if (summary_observation && !restore_bedtime) *summary_observation = observation;
            }
            return 0;
        }
    }
    if (bedtime_should_enforce && !runtime_state.bedtime_enforced && !bedtime_snapshot_transferred) {
        PtcPctlSettingsSnapshot bedtime_snapshot;
        bool snapshot_ok = runtime_state.dock_enforced
            ? load_dock_snapshot(sysmodule, &bedtime_snapshot)
            : sysmodule->pctl->vtable->snapshot_settings &&
                sysmodule->pctl->vtable->snapshot_settings(sysmodule->pctl, &bedtime_snapshot) == PTC_ERR_OK;
        if (!snapshot_ok || !recovery_begin(sysmodule, request, now) ||
            !save_bedtime_snapshot(sysmodule, &bedtime_snapshot, &bedtime, now.unix_seconds)) {
            append_event(sysmodule, NULL, "pctl_backup_failed", PTC_ERR_PCTL_BACKUP_FAILED,
                "bedtime_entry");
            if (recovery_owned_by(sysmodule, request) && !recovery_rollback(sysmodule))
                write_disable_flag(sysmodule, "schedule_snapshot_restore_failed\n");
            return 0;
        }
    }
    /* Reasons can change while the composed target stays BLOCKED. Persist the
       metadata transaction without rewriting identical PCTL settings. */
    if (read_control_observation(sysmodule, now, &observation, &observed_status) == PTC_ERR_OK &&
        target_settings_observed(target_mode, target_minutes, &observed_status)) {
        err = recovery_begin(sysmodule, request, now) ? PTC_ERR_OK : PTC_ERR_PCTL_BACKUP_FAILED;
    } else {
        err = apply_target(sysmodule, request, now, "release", target_mode, target_minutes);
    }
    if (err != PTC_ERR_OK) {
        if (bedtime_should_enforce && !runtime_state.bedtime_enforced) clear_bedtime_snapshot(sysmodule);
        if (eye_enter) clear_eye_care_snapshot(sysmodule);
        return 0;
    }
    {
        unsigned int i;
        for (i = 0; i < 20U; ++i) {
            err = sysmodule->pctl->vtable->read_status(
                sysmodule->pctl, ptc_weekday_from_day_index(now.day_index), &observed_status);
            if (err == PTC_ERR_OK && target_settings_observed(target_mode, target_minutes, &observed_status)) {
                append_event(sysmodule, NULL, "effect_observed", PTC_ERR_OK, "enforce_settings");
                break;
            }
            if (i + 1U < 20U) {
                effect_wait(sysmodule, 250U);
            }
        }
        if (err == PTC_ERR_OK && !target_settings_observed(target_mode, target_minutes, &observed_status)) {
            err = PTC_ERR_PCTL_EFFECT_NOT_OBSERVED;
            append_event(sysmodule, NULL, "pctl_apply_failed", err, "enforce_settings");
        }
    }
    if (err != PTC_ERR_OK) {
        if (err != PTC_ERR_PCTL_EFFECT_NOT_OBSERVED) {
            if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "enforce_restore_failed\n");
            return 0;
        }
        runtime_state.apply_pending_confirmation = true;
        runtime_state.apply_confirmation_deadline = now.unix_seconds + 30;
        runtime_state.pending_mode = target_mode;
        runtime_state.pending_minutes = target_minutes;
        append_event(sysmodule, NULL, "enforce_effect_pending", PTC_ERR_OK, "applied_pending_confirmation");
    } else {
        runtime_state.apply_pending_confirmation = false;
        runtime_state.apply_confirmation_deadline = 0;
        runtime_state.pending_mode = 0;
        runtime_state.pending_minutes = 0;
    }
    if (target_mode != PTC_PCTL_TARGET_BLOCKED && dock_policy_enabled(&rules))
        dock_rebaseline(sysmodule, &runtime_state, ptc_weekday_from_day_index(now.day_index));
    runtime_state.dock_enforced = dock_should_enforce;
    runtime_state.last_enforced_day_index = now.day_index;
    runtime_state.last_enforced_mode = target_mode;
    runtime_state.last_enforced_minutes = target_minutes;
    if (bedtime_should_enforce && (!runtime_state.bedtime_enforced || schedule_handover)) {
        runtime_state.bedtime_window_instance_id = bedtime.window_instance_id;
        runtime_state.bedtime_start_day_index = bedtime.start_day_index;
    }
    runtime_state.bedtime_enforced = bedtime_should_enforce;
    runtime_state.schedule_recompose = bedtime_should_enforce &&
        (runtime_state.schedule_recompose || schedule.school.active);
    if (!eye_direct && eye_exit && !bedtime_should_enforce && !dock_should_enforce && err == PTC_ERR_OK &&
        observed_status.configured_minutes_available && observed_status.remaining_available &&
        observed_status.configured_minutes == base_minutes && observed_status.remaining_minutes <= base_minutes) {
        runtime_state.eye_care_usage_known = true;
        runtime_state.eye_care_last_used_minutes = (uint16_t)(base_minutes - observed_status.remaining_minutes);
    }
    if (!save_state(sysmodule, &runtime_state, now.unix_seconds)) {
        append_event(sysmodule, NULL, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED, "enforce_state");
        if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "enforce_restore_failed\n");
        return 0;
    }
    if (eye_exit) clear_eye_care_snapshot(sysmodule);
    if (!dock_should_enforce) clear_dock_snapshot(sysmodule);
    append_event(sysmodule, NULL, "state_persisted", PTC_ERR_OK, "enforce");
    if (!runtime_state.apply_pending_confirmation && !request) recovery_clear(sysmodule);
    {
        uint8_t activity_mask = 0;
        uint16_t eye_minutes = rules.eye_care.rest_minutes;
        uint16_t dock_minutes = (rules.dock_policy.undocked_limit_enabled && !rules.dock_policy.force_docked)
            ? rules.dock_policy.undocked_daily_minutes : 0u;
        if (eye_enter) activity_mask |= 0x01u;
        if (eye_exit) activity_mask |= 0x02u;
        if ((!prev_bedtime_enforced && bedtime_should_enforce) || schedule_handover) {
            activity_mask |= next_is_school ? 0x08u : 0x04u;
        }
        if (!prev_dock_enforced && dock_should_enforce) activity_mask |= 0x10u;
        if (prev_dock_enforced && !dock_should_enforce &&
            (!request || request->type != PTC_REQUEST_WAIVE_DOCK_POLICY_TODAY)) {
            activity_mask |= 0x20u;
        }
        if (runtime_state.apply_pending_confirmation) {
            sysmodule->pending_activity_mask = activity_mask;
            sysmodule->pending_eye_minutes = eye_minutes;
            sysmodule->pending_dock_minutes = dock_minutes;
        } else if (err == PTC_ERR_OK) {
            if (schedule_handover) {
                (void)record_activity_action(sysmodule, now, prev_was_school ? "school_end" : "bedtime_end", 0, 0);
            }
            sysmodule->pending_activity_mask = activity_mask;
            sysmodule->pending_eye_minutes = eye_minutes;
            sysmodule->pending_dock_minutes = dock_minutes;
            flush_pending_activity(sysmodule, now);
            note_daily_limit_transition(sysmodule, active_rule, target_mode,
                &observed_status, &runtime_state, now);
        }
    }
    if (err == PTC_ERR_OK && !request)
        ptc_sysmodule_note_reason(sysmodule, &rules, &runtime_state, &observed_status, now);
    return 1;
}

int ptc_sysmodule_enforce_request(PtcSysmodule *sysmodule, const PtcRequest *request)
{
    return enforce_request(sysmodule, request, NULL, 0, NULL, false);
}

int ptc_sysmodule_enforce_tick(PtcSysmodule *sysmodule)
{
    return ptc_sysmodule_enforce_request(sysmodule, NULL);
}

void ptc_sysmodule_init(
    PtcSysmodule *sysmodule,
    const char *app_root,
    PtcStorage *storage,
    PtcPctl *pctl,
    PtcTimeProvider *time_provider)
{
    snprintf(sysmodule->app_root, sizeof(sysmodule->app_root), "%s", app_root);
    sysmodule->storage = storage;
    sysmodule->config_random = NULL;
    sysmodule->config_random_ctx = NULL;
    sysmodule->pctl = pctl;
    sysmodule->operation_mode_provider = NULL;
    sysmodule->dock_last_sample_at = 0;
    sysmodule->dock_probe_at = 0;
    sysmodule->dock_probe_mode = PTC_OPERATION_MODE_UNKNOWN;
    sysmodule->dock_boot_sampled = false;
    sysmodule->time_provider = time_provider;
    sysmodule->scan_backoff_ms = 500;
    sysmodule->minute_initialized = false;
    sysmodule->cleanup_initialized = false;
    sysmodule->last_cleanup_day_index = 0;
    sysmodule->last_cleanup_minute = 0;
    sysmodule->last_overlay_cleanup_day_index = 0;
    sysmodule->last_overlay_cleanup_minute = 0;
    sysmodule->overlay_input_cleanup_pending = false;
    sysmodule->overlay_input_cleanup_ran = false;
    sysmodule->cleanup_pending = false;
    memset(&sysmodule->calendar_runtime, 0, sizeof(sysmodule->calendar_runtime));
    memset(&sysmodule->calendar_validation, 0, sizeof(sysmodule->calendar_validation));
    sysmodule->startup_recovery_checked = false;
    sysmodule->disable_initialized = false;
    sysmodule->disable_present = false;
    sysmodule->quiescing = false;
    sysmodule->wait_hint_dock_policy = false;
    sysmodule->wait_hint_eye_valid = false;
    sysmodule->pending_activity_mask = 0;
    sysmodule->pending_eye_minutes = 0;
    sysmodule->pending_dock_minutes = 0;
    sysmodule->wait_hint_eye_deadline = 0;
    sysmodule->setup_activate_after_hint = 0;
    sysmodule->state_persist_interval_s = 0;
    sysmodule->timestamp_persist_interval_s = 0;
    sysmodule->coalesce_summary = false;
    sysmodule->summary_dirty = sysmodule->summary_retry = false;
    sysmodule->summary_saved_at = 0;
    sysmodule->summary_saved_ns = 0;
    memset(&sysmodule->summary_latest, 0, sizeof(sysmodule->summary_latest));
    memset(&sysmodule->timeline_tracker, 0, sizeof(sysmodule->timeline_tracker));
    memset(&sysmodule->timeline_current, 0, sizeof(sysmodule->timeline_current));
    sysmodule->timeline_loaded = false;
    sysmodule->timeline_dirty = sysmodule->timeline_retry = false;
    sysmodule->timeline_saved_at = 0;
    sysmodule->timeline_saved_total_s = 0;
    sysmodule->state_dirty = false;
    sysmodule->state_persisted_valid = false;
    sysmodule->state_dirty_at = 0;
    sysmodule->state_persisted_at = 0;
    memset(&sysmodule->state_persisted, 0, sizeof(sysmodule->state_persisted));
    snprintf(sysmodule->boot_id, sizeof(sysmodule->boot_id), "host-boot");
    invalidate_all_caches(sysmodule);
    (void)ptc_sysmodule_refresh_caches(sysmodule);
    /* 首轮提示与轮末刷新同源：第一轮 next_wait 不再单独加载规则/日历。 */
    {
        PtcRules rules;
        refresh_wait_hints(sysmodule, &rules, load_rules(sysmodule, &rules));
    }
}

void ptc_sysmodule_set_boot_id(PtcSysmodule *sysmodule, const char *boot_id)
{
    size_t i;
    if (!sysmodule || !boot_id || !boot_id[0]) return;
    for (i = 0; boot_id[i] && i + 1 < sizeof(sysmodule->boot_id); ++i) {
        char ch = boot_id[i];
        sysmodule->boot_id[i] = ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-') ? ch : '-';
    }
    sysmodule->boot_id[i] = '\0';
}

int ptc_sysmodule_recover_processing(PtcSysmodule *sysmodule)
{
    char dir[320];
    char names[32][128];
    size_t count = 0;
    size_t i;
    int recovered = 0;
    snprintf(dir, sizeof(dir), "%s/inbox/processing", sysmodule->app_root);
    if (!sysmodule->storage->vtable->list_json(sysmodule->storage, dir, names, 32, &count)) {
        return 0;
    }
    for (i = 0; i < count; ++i) {
        char from[320];
        char to[320];
        if (!request_file_path(from, sizeof(from), sysmodule, "processing", names[i]) ||
            !request_file_path(to, sizeof(to), sysmodule, "pending", names[i])) {
            continue;
        }
        if (sysmodule->storage->vtable->rename_path(sysmodule->storage, from, to)) {
            ++recovered;
        }
    }
    return recovered;
}

int ptc_sysmodule_process_all(PtcSysmodule *sysmodule)
{
    char dir[320];
    char names[32][128];
    size_t count = 0;
    size_t i;
    int processed = 0;
    snprintf(dir, sizeof(dir), "%s/inbox/pending", sysmodule->app_root);
    if (!sysmodule->storage->vtable->list_json(sysmodule->storage, dir, names, 32, &count)) {
        return 0;
    }
    for (i = 0; i < count; ++i) {
        char pending[320];
        char processing[320];
        char done[320];
        char text[4096];
        char request_id[80];
        if (!request_file_stem(names[i], request_id, sizeof(request_id))) continue;
        if (!request_file_path(pending, sizeof(pending), sysmodule, "pending", names[i]) ||
            !request_file_path(processing, sizeof(processing), sysmodule, "processing", names[i]) ||
            !request_file_path(done, sizeof(done), sysmodule, "done", names[i])) {
            continue;
        }
        if (!sysmodule->storage->vtable->rename_path(sysmodule->storage, pending, processing)) {
            continue;
        }
        if (sysmodule->storage->vtable->read_text(sysmodule->storage, processing, text, sizeof(text))) {
            process_request_text(sysmodule, text, request_id);
        }
        (void)sysmodule->storage->vtable->rename_path(sysmodule->storage, processing, done);
        ++processed;
    }
    return processed;
}

uint32_t ptc_sysmodule_note_scan_result(PtcSysmodule *sysmodule, bool found_work)
{
    if (!sysmodule) return 5000;
    if (found_work) {
        sysmodule->scan_backoff_ms = 500;
    } else if (sysmodule->scan_backoff_ms < 1000) {
        sysmodule->scan_backoff_ms = 1000;
    } else if (sysmodule->scan_backoff_ms < 2000) {
        sysmodule->scan_backoff_ms = 2000;
    } else {
        sysmodule->scan_backoff_ms = 5000;
    }
    return sysmodule->scan_backoff_ms;
}

uint32_t ptc_sysmodule_current_scan_interval(const PtcSysmodule *sysmodule)
{
    return sysmodule && sysmodule->scan_backoff_ms ? sysmodule->scan_backoff_ms : 500;
}

#ifndef PLAYWISE_DEVICE_LAB
static bool pending_eye_rest_deadline(PtcSysmodule *sysmodule, const PtcRules *rules, int64_t *deadline)
{
    PtcRuntimeState state;
    /* 规则已由调用者在本轮次加载并校验；这里只补状态读取。 */
    if (!rules->eye_care.enabled || !load_state(sysmodule, &state) || !state.eye_care_resting) return false;
    *deadline = state.eye_care_rest_deadline;
    return true;
}
#endif

static void store_wait_hints(PtcSysmodule *sysmodule, bool dock_policy, bool eye_pending, int64_t eye_deadline)
{
    sysmodule->wait_hint_dock_policy = dock_policy;
    sysmodule->wait_hint_eye_valid = eye_pending;
    sysmodule->wait_hint_eye_deadline = eye_pending ? eye_deadline : 0;
}

static void refresh_wait_hints(PtcSysmodule *sysmodule, const PtcRules *rules, bool rules_ok)
{
    bool eye_pending = false;
    int64_t eye_deadline = 0;
#ifndef PLAYWISE_DEVICE_LAB
    eye_pending = rules_ok && pending_eye_rest_deadline(sysmodule, rules, &eye_deadline);
#endif
    store_wait_hints(sysmodule, rules_ok && dock_policy_enabled(rules), eye_pending, eye_deadline);
}

uint32_t ptc_sysmodule_next_wait_ms(PtcSysmodule *sysmodule)
{
    PtcClockSnapshot now;
    int64_t second_of_day;
    uint32_t minute_ms;
    uint64_t date_ms;
    uint32_t wait_ms;
    if (!sysmodule) return 500;
    /* 唤醒提示由每个调度轮次末尾刷新，主循环另按旁路租约限制等待上限，
       因此这里不再重复加载规则/日历与状态。 */
    if (sysmodule->wait_hint_dock_policy) return 1000u;
    now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    second_of_day = (int64_t)now.minute_of_day * 60 + now.unix_seconds % 60;
    if (second_of_day < 0) second_of_day += 60;
    minute_ms = (uint32_t)(60 - (second_of_day % 60)) * 1000u;
    date_ms = (uint64_t)(PTC_SECONDS_PER_DAY - second_of_day) * 1000u;
    wait_ms = ptc_sysmodule_current_scan_interval(sysmodule);
    if (minute_ms < wait_ms) wait_ms = minute_ms;
    if (date_ms < wait_ms) wait_ms = date_ms;
#ifndef PLAYWISE_DEVICE_LAB
    /* Overdue recovery retains normal scan backoff if Enforce was blocked or
       failed; a past deadline must not turn recovery into a busy loop. */
    if (!sysmodule->quiescing && sysmodule->wait_hint_eye_valid &&
        sysmodule->wait_hint_eye_deadline > now.unix_seconds) {
        uint64_t seconds = (uint64_t)sysmodule->wait_hint_eye_deadline - (uint64_t)now.unix_seconds;
        if (seconds <= wait_ms / 1000U) wait_ms = (uint32_t)seconds * 1000U;
    }
#endif
#ifdef PLAYWISE_DEVICE_LAB
    wait_ms = ptc_lab_next_wait_ms(sysmodule, wait_ms);
    wait_ms = ptc_lab_selfdrive_next_wait_ms(sysmodule, wait_ms);
#endif
    return wait_ms ? wait_ms : 1u;
}

static bool date_directory_day_index(const char *name, uint16_t *out)
{
    unsigned int year;
    unsigned int month;
    unsigned int day;
    char tail;
    if (!name || strlen(name) != 10 || sscanf(name, "%4u-%2u-%2u%c", &year, &month, &day, &tail) != 3) return false;
    return ptc_day_index_from_date((uint16_t)year, (uint8_t)month, (uint8_t)day, out);
}

typedef struct {
    bool directories_only;
    uint16_t today;
    uint16_t retention_days;
    const char *active_overlay_boot;
    char (*names)[128];
    size_t capacity;
    size_t count;
    bool has_more;
} PtcCleanupCollect;

static bool collect_expired_cleanup_entry(const PtcStorageEntry *entry, void *ctx)
{
    PtcCleanupCollect *collect = (PtcCleanupCollect *)ctx;
    if (collect->active_overlay_boot) {
        static const char prefix[] = "overlay-input-";
        const char *boot = entry->name + sizeof(prefix) - 1;
        if (entry->type != PTC_STORAGE_ENTRY_FILE ||
            strncmp(entry->name, prefix, sizeof(prefix) - 1) != 0 ||
            strspn(boot, "0123456789abcdef") != 16 ||
            (strcmp(boot + 16, "-0.json") != 0 && strcmp(boot + 16, "-1.json") != 0) ||
            strncmp(boot, collect->active_overlay_boot, 16) == 0) {
            return true;
        }
    } else if (collect->directories_only) {
        uint16_t day_index;
        if (entry->type != PTC_STORAGE_ENTRY_DIRECTORY ||
            !date_directory_day_index(entry->name, &day_index) ||
            day_index > collect->today ||
            (uint16_t)(collect->today - day_index) < collect->retention_days) {
            return true;
        }
    } else {
        char stem[80];
        uint16_t file_day;
        if (entry->type != PTC_STORAGE_ENTRY_FILE ||
            !request_file_stem(entry->name, stem, sizeof(stem)) ||
            !entry->modified_time_valid ||
            entry->modified_unix_seconds < PTC_DAY_INDEX_EPOCH_UNIX) {
            return true;
        }
        file_day = ptc_day_index_from_unix(entry->modified_unix_seconds);
        if (file_day > collect->today || (uint16_t)(collect->today - file_day) < collect->retention_days) {
            return true;
        }
    }
    if (collect->count >= collect->capacity) {
        collect->has_more = true;
        return false;
    }
    memcpy(collect->names[collect->count], entry->name, sizeof(collect->names[collect->count]));
    collect->names[collect->count][127] = '\0';
    ++collect->count;
    return true;
}

static bool cleanup_directory_batch(
    PtcSysmodule *sysmodule,
    const char *relative_dir,
    bool directories_only,
    uint16_t today,
    uint16_t retention_days,
    const char *active_overlay_boot,
    char names[][128],
    size_t capacity,
    size_t *removed_total,
    bool *has_more)
{
    char dir[320];
    PtcCleanupCollect collect = {
        directories_only, today, retention_days, active_overlay_boot, names, capacity, 0, false
    };
    size_t i;
    bool ok = true;
    snprintf(dir, sizeof(dir), "%s/%s", sysmodule->app_root, relative_dir);
    if (sysmodule->storage->vtable->visit_entries) {
        if (!sysmodule->storage->vtable->visit_entries(
                sysmodule->storage, dir, collect_expired_cleanup_entry, &collect)) {
            return true;
        }
    } else if (sysmodule->storage->vtable->list_entries) {
        PtcStorageEntry fallback[PTC_CLEANUP_BATCH_LIMIT];
        size_t found = 0;
        if (!sysmodule->storage->vtable->list_entries(
                sysmodule->storage, dir, fallback, PTC_CLEANUP_BATCH_LIMIT, &found)) {
            return true;
        }
        for (i = 0; i < found; ++i) {
            if (!collect_expired_cleanup_entry(&fallback[i], &collect)) break;
        }
    } else {
        return true;
    }
    for (i = 0; i < collect.count; ++i) {
        char path[512];
        size_t dir_len = strlen(dir);
        size_t name_len = strlen(collect.names[i]);
        bool removed;
        if (dir_len + 1u + name_len >= sizeof(path)) continue;
        memcpy(path, dir, dir_len);
        path[dir_len] = '/';
        memcpy(path + dir_len + 1u, collect.names[i], name_len + 1u);
        removed = directories_only
            ? sysmodule->storage->vtable->remove_tree(sysmodule->storage, path)
            : sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
        if (removed) ++(*removed_total);
        else ok = false;
    }
    if (collect.has_more) *has_more = true;
    return ok;
}

int ptc_sysmodule_cleanup(PtcSysmodule *sysmodule)
{
    /* Stream directory entries and buffer only up to PTC_CLEANUP_BATCH_LIMIT
       expired names (~8 KiB on stack), eliminating both the ~38 KiB array and
       256-entry starvation when hundreds of newer files sit ahead of old ones. */
    char names[PTC_CLEANUP_BATCH_LIMIT][128];
    size_t removed_total = 0;
    bool has_more = false;
    bool ok = true;
    PtcClockSnapshot now;
    if (!sysmodule ||
        (!sysmodule->storage->vtable->visit_entries && !sysmodule->storage->vtable->list_entries) ||
        !sysmodule->storage->vtable->remove_tree || !sysmodule->storage->vtable->remove_path) {
        return 0;
    }
    now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (!cleanup_directory_batch(sysmodule, "logs", true, now.day_index, PTC_LOG_RETENTION_DAYS, NULL,
            names, PTC_CLEANUP_BATCH_LIMIT, &removed_total, &has_more)) ok = false;
    if (!cleanup_directory_batch(sysmodule, "results", false, now.day_index, PTC_QUEUE_RETENTION_DAYS, NULL,
            names, PTC_CLEANUP_BATCH_LIMIT, &removed_total, &has_more)) ok = false;
    if (!cleanup_directory_batch(sysmodule, "inbox/done", false, now.day_index, PTC_QUEUE_RETENTION_DAYS, NULL,
            names, PTC_CLEANUP_BATCH_LIMIT, &removed_total, &has_more)) ok = false;
    if (!ok) append_event(sysmodule, NULL, "cleanup_failed", PTC_ERR_STORAGE_WRITE_FAILED, "retention");
    sysmodule->cleanup_pending = has_more && removed_total > 0;
    sysmodule->last_cleanup_day_index = now.day_index;
    sysmodule->last_cleanup_minute = now.minute_of_day;
    sysmodule->cleanup_initialized = true;
    return ok ? 1 : 0;
}

static void cleanup_old_overlay_input_leases(PtcSysmodule *sysmodule, PtcClockSnapshot now)
{
    char names[PTC_CLEANUP_BATCH_LIMIT][128];
    size_t removed = 0;
    bool has_more = false;

    sysmodule->overlay_input_cleanup_pending = false;
    sysmodule->overlay_input_cleanup_ran = false;
    if (strlen(sysmodule->boot_id) != 16 || strspn(sysmodule->boot_id, "0123456789abcdef") != 16 ||
        !sysmodule->storage->vtable->visit_entries || !sysmodule->storage->vtable->remove_path) return;

    /* Only after publishing this process's runtime identity. Leave a failed
       batch for the next startup so unavailable storage cannot cause a loop. */
    if (!cleanup_directory_batch(sysmodule, "support", false, 0, 0, sysmodule->boot_id,
            names, PTC_CLEANUP_BATCH_LIMIT, &removed, &has_more)) {
        append_event(sysmodule, NULL, "cleanup_failed", PTC_ERR_STORAGE_WRITE_FAILED, "overlay_input");
        return;
    }
    sysmodule->overlay_input_cleanup_pending = has_more && removed > 0;
    sysmodule->overlay_input_cleanup_ran = sysmodule->overlay_input_cleanup_pending;
    sysmodule->last_overlay_cleanup_day_index = now.day_index;
    sysmodule->last_overlay_cleanup_minute = now.minute_of_day;
}

int ptc_sysmodule_rollover_legacy_logs(PtcSysmodule *sysmodule)
{
    static const char *NAMES[] = { "events.jsonl", "pctl_debug.jsonl", "sysmodule.log" };
    char date[11];
    PtcClockSnapshot now;
    size_t i;
    int moved = 0;
    if (!sysmodule) return 0;
    now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    if (now.unix_seconds < PTC_DAY_INDEX_EPOCH_UNIX || !ptc_format_date(now.day_index, date)) return 0;
    for (i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); ++i) {
        char from[320];
        char to[352];
        snprintf(from, sizeof(from), "%s/logs/%s", sysmodule->app_root, NAMES[i]);
        if (!sysmodule->storage->vtable->exists(sysmodule->storage, from)) continue;
        snprintf(to, sizeof(to), "%s/logs/%s/legacy-%lld-%s", sysmodule->app_root, date,
            (long long)now.unix_seconds, NAMES[i]);
        if (sysmodule->storage->vtable->rename_path(sysmodule->storage, from, to)) ++moved;
    }
    return moved;
}

static bool state_flush_due(const PtcSysmodule *sysmodule, int64_t now)
{
    return sysmodule->state_dirty && (now < sysmodule->state_dirty_at || now < sysmodule->state_persisted_at ||
        (uint64_t)(now - sysmodule->state_persisted_at) >= sampled_state_interval(sysmodule, &sysmodule->state_cache));
}

static bool dock_sample_due(const PtcSysmodule *sysmodule, int64_t now)
{
    return sysmodule->dock_last_sample_at != now || (sysmodule->dock_recheck_at && now < sysmodule->dock_probe_at);
}

int ptc_sysmodule_scheduler_tick(PtcSysmodule *sysmodule, bool storage_notified)
{
    char disable_path[320];
    char reload_path[320];
    PtcClockSnapshot now;
    bool disable_changed;
    bool disable_present;
    bool minute_changed;
    bool reload;
    int processed;
    bool setup_changed = false;
    bool active_setup = false;
    int actions = 0;
    if (!sysmodule || sysmodule->quiescing) return 0;
    sysmodule->config_read_in_tick = false;
#ifdef PLAYWISE_DEVICE_LAB
    actions += ptc_lab_scheduler_tick(sysmodule);
    actions += ptc_lab_selfdrive_tick(sysmodule);
#endif
    {
        int setup_actions = bootstrap_setup_for_tick(sysmodule, &active_setup);
        setup_changed = setup_actions > 0;
        if (setup_actions > 0) actions += setup_actions;
    }
    now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    snprintf(disable_path, sizeof(disable_path), "%s/flags/disable.flag", sysmodule->app_root);
    snprintf(reload_path, sizeof(reload_path), "%s/flags/reload.flag", sysmodule->app_root);
    disable_present = sysmodule->storage->vtable->exists(sysmodule->storage, disable_path);
    disable_changed = !sysmodule->disable_initialized || sysmodule->disable_present != disable_present;
    if (sysmodule->disable_initialized && sysmodule->disable_present != disable_present) {
        (void)record_activity_action(sysmodule, now,
            disable_present ? "emergency_disabled" : "control_resumed", 0, 0);
    }
    sysmodule->disable_present = disable_present;
    sysmodule->disable_initialized = true;
    reload = sysmodule->storage->vtable->exists(sysmodule->storage, reload_path);
#ifndef PLAYWISE_DEVICE_LAB
    if (reload || (sysmodule->summary_dirty && sysmodule->summary_latest.day_index != now.day_index)) {
        if (ptc_sysmodule_flush_summary(sysmodule)) sysmodule->summary_saved_at = 0;
    }
    if (reload || (sysmodule->timeline_dirty && sysmodule->timeline_current.day_index != now.day_index)) {
        if (ptc_sysmodule_flush_timeline(sysmodule)) sysmodule->timeline_saved_at = 0;
    }
#endif
    if (reload) {
        /* 重载会丢弃缓存：写入失败时保留采样及标记，下一轮重试；不能继续控制
           或确认已重载，否则后续事务前像会退回旧用量。 */
        if (!ptc_sysmodule_flush_state(sysmodule)) return actions;
        sysmodule->timeline_loaded = false;
        invalidate_all_caches(sysmodule);
        (void)ptc_sysmodule_refresh_caches(sysmodule);
    }
#ifdef PLAYWISE_EDEN
    /* Eden's Windows-backed SD implementation can copy pending files to the
       processing directory while failing to remove the source. Requests use
       the synchronous in-process bridge instead, so never rescan those stale
       queue artifacts in the emulator profile. */
    processed = 0;
#else
    processed = ptc_sysmodule_process_all(sysmodule);
#endif
    (void)ptc_sysmodule_note_scan_result(sysmodule, processed > 0 || storage_notified || reload || disable_changed);
    actions += processed;
    minute_changed = !sysmodule->minute_initialized || sysmodule->last_minute_day_index != now.day_index ||
        sysmodule->last_minute_of_day != now.minute_of_day;
    /* 规则/日历每个轮次只加载一次：电视策略采样、护眼到期判断与轮末唤醒提示
       共用这一份。请求已在上面处理完，此后本轮只有 Enforce 可能改写状态。 */
    PtcRules tick_rules;
    uint16_t rules_day_index = sysmodule->time_provider->vtable->now(sysmodule->time_provider).day_index;
    bool rules_ok = load_rules_for_day(sysmodule, rules_day_index, &tick_rules);
    bool dock_tick = rules_ok && dock_policy_enabled(&tick_rules) &&
        dock_sample_due(sysmodule, now.unix_seconds);
    bool eye_pending = false;
    bool eye_deadline_due = false;
    bool enforce_ran = false;
    int64_t eye_deadline = 0;
#ifndef PLAYWISE_DEVICE_LAB
    eye_pending = rules_ok && pending_eye_rest_deadline(sysmodule, &tick_rules, &eye_deadline);
    eye_deadline_due = eye_pending && now.unix_seconds >= eye_deadline;
#endif
    /* A completed setup grace changes whether Enforce may run, even when the
       minute and disable flag stayed unchanged. An expired persisted rest also
       needs Enforce without a request: waking alone must not wait for a minute. */
    if (setup_changed || minute_changed || reload || storage_notified || disable_changed || processed > 0 || dock_tick || eye_deadline_due) {
        enforce_ran = true;
        sysmodule->dock_last_sample_at = now.unix_seconds;
#ifndef PLAYWISE_DEVICE_LAB
        if (sysmodule->minute_initialized) {
            uint32_t previous = (uint32_t)sysmodule->last_minute_day_index * 1440u +
                sysmodule->last_minute_of_day;
            uint32_t current = (uint32_t)now.day_index * 1440u + now.minute_of_day;
            if (current != previous && current != previous + 1u) {
                append_event(sysmodule, NULL, "bedtime_clock_changed", PTC_ERR_OK,
                    current < previous ? "clock_moved_backward" : "clock_jump_forward");
            }
        }
        bool summarize = minute_changed || reload || storage_notified || disable_changed || processed > 0;
        PtcControlObservation summary_observation = {0};
        actions += enforce_request(sysmodule, NULL, rules_ok ? &tick_rules : NULL, rules_day_index,
            summarize ? &summary_observation : NULL, active_setup && !reload && !processed && !storage_notified);
        if (summarize) {
            /* Only the unchanged-target path supplies an observation. Recovery
               or a write may have replaced the underlying calendar runtime. */
            bool reuse = summary_observation.sampled && rules_ok && rules_day_index == now.day_index &&
                sysmodule->time_provider->vtable->now(sysmodule->time_provider).day_index == rules_day_index;
            actions += usage_summary_for_tick(sysmodule, now, &summary_observation,
                reuse ? &tick_rules : NULL, reuse);
        }
#endif
        sysmodule->last_minute_day_index = now.day_index;
        sysmodule->last_minute_of_day = now.minute_of_day;
        sysmodule->minute_initialized = true;
    }
    if (reload) (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, reload_path);
    /* Drain a backlog on normal minute ticks, never once per IPC wake. */
    if (!sysmodule->cleanup_initialized || sysmodule->last_cleanup_day_index != now.day_index ||
        (sysmodule->cleanup_pending && sysmodule->last_cleanup_minute != now.minute_of_day)) {
        actions += ptc_sysmodule_cleanup(sysmodule);
    }
#ifndef PLAYWISE_DEVICE_LAB
    /* 只有 Enforce 可能在上面的判断之后改写护眼状态；未运行时沿用同一次读取。 */
    if (enforce_ran) eye_pending = rules_ok && pending_eye_rest_deadline(sysmodule, &tick_rules, &eye_deadline);
#else
    (void)enforce_ran;
#endif
    store_wait_hints(sysmodule, rules_ok && dock_policy_enabled(&tick_rules), eye_pending, eye_deadline);
    /* 合并落盘的到期补写不依赖下一次采样：采样停止后最迟一个间隔内仍会写入。
       写入失败时保留待写内容，下一个完整轮次重试。 */
    if (state_flush_due(sysmodule, now.unix_seconds))
        (void)ptc_sysmodule_flush_state(sysmodule);
    if (sysmodule->overlay_input_cleanup_pending &&
        (!sysmodule->overlay_input_cleanup_ran ||
         sysmodule->last_overlay_cleanup_day_index != now.day_index ||
         sysmodule->last_overlay_cleanup_minute != now.minute_of_day)) {
        cleanup_old_overlay_input_leases(sysmodule, now);
    }
    return actions;
}

bool ptc_sysmodule_tick_due(PtcSysmodule *sysmodule, uint32_t elapsed_ms)
{
    if (!sysmodule || sysmodule->quiescing) return false;
#ifdef PLAYWISE_DEVICE_LAB
    /* Device Lab 会话有自己的采样节奏，保持每次唤醒都执行完整轮次。 */
    (void)elapsed_ms;
    return true;
#else
    char path[320];
    char names[1][128];
    size_t count = 0;
    PtcClockSnapshot now;
    static const char *const ACTION_FLAGS[] = {
        "flags/reload.flag", "flags/restore_install_snapshot.flag", "flags/retry_setup_release.flag"
    };
    size_t i;
    /* 尚无完整轮次基线，或已到队列扫描退避间隔：执行完整轮次兜底，
       同时重新校验可能被外部改写的 setup 与构建身份文件。 */
    if (!sysmodule->minute_initialized || !sysmodule->disable_initialized || !sysmodule->cleanup_initialized ||
        elapsed_ms >= ptc_sysmodule_current_scan_interval(sysmodule)) return true;
    now = sysmodule->time_provider->vtable->now(sysmodule->time_provider);
    /* 以下条件逐项对应完整轮次中会产生可观察动作的触发器。 */
    if (sysmodule->last_minute_day_index != now.day_index ||
        sysmodule->last_minute_of_day != now.minute_of_day) return true;
    if (state_flush_due(sysmodule, now.unix_seconds)) return true;
    bool dock_due = sysmodule->wait_hint_dock_policy && dock_sample_due(sysmodule, now.unix_seconds);
    if (dock_due && (now.unix_seconds >= sysmodule->dock_recheck_at ||
        now.unix_seconds < sysmodule->dock_probe_at || now.unix_seconds - sysmodule->dock_probe_at > 1)) return true;
    if (sysmodule->wait_hint_eye_valid && now.unix_seconds >= sysmodule->wait_hint_eye_deadline) return true;
    if (sysmodule->setup_activate_after_hint > 0 &&
        now.unix_seconds >= sysmodule->setup_activate_after_hint) return true;
    if (!sysmodule->storage->vtable->exists) return true;
    snprintf(path, sizeof(path), "%s/flags/disable.flag", sysmodule->app_root);
    if (sysmodule->storage->vtable->exists(sysmodule->storage, path) != sysmodule->disable_present) return true;
    for (i = 0; i < sizeof(ACTION_FLAGS) / sizeof(ACTION_FLAGS[0]); ++i) {
        snprintf(path, sizeof(path), "%s/%s", sysmodule->app_root, ACTION_FLAGS[i]);
        if (sysmodule->storage->vtable->exists(sysmodule->storage, path)) return true;
    }
#ifndef PLAYWISE_EDEN
    /* 未经 IPC 通知直接写入 SD 队列的请求仍按每次唤醒的节奏被发现。 */
    if (!sysmodule->storage->vtable->list_json) return true;
    snprintf(path, sizeof(path), "%s/inbox/pending", sysmodule->app_root);
    if (!sysmodule->storage->vtable->list_json(sysmodule->storage, path, names, 1, &count)) return dock_due;
    if (count > 0) return true;
#else
    (void)names;
    (void)count;
#endif
    if (dock_due && now.unix_seconds != sysmodule->dock_probe_at) {
        if (ptc_read_operation_mode(sysmodule).mode != sysmodule->dock_probe_mode) return true;
        sysmodule->dock_probe_at = now.unix_seconds;
    }
    return false;
#endif
}
