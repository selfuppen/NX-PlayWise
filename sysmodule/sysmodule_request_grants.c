#include "sysmodule_internal.h"
#include "../third_party/cjson/cJSON.h"
#ifdef __SWITCH__
#include <switch.h>
#endif

static bool process_claim_daily_buffer(PtcSysmodule *sysmodule, const PtcRequest *request,
    bool disable_flag, PtcClockSnapshot now)
{
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcPctlStatus pctl_status;
    PtcPctlStatus observed_status;
    PtcErrorCode err;
    uint16_t grant;
    uint16_t target;
    uint16_t effective;
    PtcGrantPlan plan;
    if (disable_flag) return finish_with_error(sysmodule, request, "release",
        true, PTC_ERR_DISABLED, now.day_index);
    PtcErrorCode schedule_error = schedule_grant_error(sysmodule, now);
    if (schedule_error != PTC_ERR_OK) return finish_with_error(
        sysmodule, request, "release", true, schedule_error, now.day_index);
    if (dock_blocks_grants(sysmodule, now)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_DOCK_ACTIVE, now.day_index);
    if (eye_care_blocks_grants(sysmodule)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_EYE_CARE_ACTIVE, now.day_index);
    if (!load_rules(sysmodule, &rules) || !load_state(sysmodule, &runtime_state)) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_RULES_INVALID, now.day_index);
    }
    if (ptc_rules_today_rule(&rules, now.day_index,
            ptc_weekday_from_day_index(now.day_index)).mode == PTC_RULE_MODE_UNLIMITED)
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_DAILY_BUFFER_LIMITED_ONLY, now.day_index);
    grant = rules.autonomy_policy.daily_buffer_minutes;
    if (grant == 0u) return finish_with_error(sysmodule, request, "release",
        true, PTC_ERR_AUTONOMY_DISABLED, now.day_index);
    if (runtime_state.buffer_claimed && runtime_state.buffer_claim_day_index == now.day_index) {
        return finish_with_error(sysmodule, request, "release",
            true, PTC_ERR_DAILY_BUFFER_ALREADY_CLAIMED, now.day_index);
    }
    err = read_grant_status(sysmodule, now, &pctl_status);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
        "release", true, err, now.day_index);
    if (!pctl_status.limited_today || pctl_status.unrestricted_today) {
        return finish_with_error(sysmodule, request, "release",
            true, PTC_ERR_DAILY_BUFFER_LIMITED_ONLY, now.day_index);
    }
    err = plan_grant(&rules, now, &pctl_status, grant, &plan);
    if (err == PTC_ERR_OK && plan.effective_minutes == 0) err = PTC_ERR_MINUTES_EXCEED_LIMIT;
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
        "release", true, err, now.day_index);
    if (!recovery_begin(sysmodule, request, now)) return finish_with_error(sysmodule, request,
        "release", false, PTC_ERR_PCTL_BACKUP_FAILED, now.day_index);
    target = accumulate_today_limit(&rules, now.day_index,
        ptc_weekday_from_day_index(now.day_index), grant, plan.played_ceiling_minutes);
    effective = plan.effective_minutes;
    err = apply_target(sysmodule, request, now, "release",
        PTC_PCTL_TARGET_LIMIT, target);
    if (err == PTC_ERR_OK) err = observe_target_with_optional_activation(sysmodule, request, now,
        "release", PTC_PCTL_TARGET_LIMIT, target,
        "daily_buffer", &observed_status);
    if (err != PTC_ERR_OK || !save_rules(sysmodule, &rules)) {
        if (err == PTC_ERR_OK) err = PTC_ERR_STORAGE_WRITE_FAILED;
        if (!recovery_rollback(sysmodule)) {
            write_disable_flag(sysmodule, "transaction_restore_failed\n");
            err = PTC_ERR_RECOVERY_FAILED;
        }
        return finish_with_error(sysmodule, request, "release", false,
            err, now.day_index);
    }
    runtime_state.buffer_claimed = true;
    runtime_state.buffer_claim_day_index = now.day_index;
    runtime_state.buffer_claimed_minutes = effective;
    if (runtime_state.summary_day_index != now.day_index) {
        runtime_state.summary_day_index = now.day_index;
        runtime_state.summary_grant_minutes = 0u;
    }
    runtime_state.summary_grant_minutes = (uint16_t)(
        runtime_state.summary_grant_minutes + effective > 1440u ? 1440u :
        runtime_state.summary_grant_minutes + effective);
    if (!save_state(sysmodule, &runtime_state, now.unix_seconds) ||
        !record_activity(sysmodule, request, now, grant, effective)) {
        err = PTC_ERR_STORAGE_WRITE_FAILED;
        if (!recovery_rollback(sysmodule)) {
            write_disable_flag(sysmodule, "transaction_restore_failed\n");
            err = PTC_ERR_RECOVERY_FAILED;
        }
        return finish_with_error(sysmodule, request, "release", false,
            err, now.day_index);
    }
    append_event(sysmodule, request, "state_persisted", PTC_ERR_OK, "daily_buffer");
    if (write_current_status_result(sysmodule, request, "release",
            false, now, true)) {
        recovery_clear(sysmodule);
        return true;
    }
    if (!recovery_rollback(sysmodule)) write_disable_flag(sysmodule, "transaction_restore_failed\n");
    return false;
}

static bool code_is_v2_candidate(const char *code)
{
    size_t length;
    size_t index;
    bool all_digits = true;
    if (!code) return false;
    length = strlen(code);
    if (strchr(code, '-') != NULL) return false;
    for (index = 0; index < length; ++index) {
        if (code[index] < '0' || code[index] > '9') all_digits = false;
    }
    /* Exactly eight characters is an intended short-code entry even when a
       non-digit typo makes it malformed. Other all-digit lengths are also
       treated as malformed v2, except 16 symbols which is a valid v1 shape. */
    return length == PTC_TOKEN_V2_TEXT_LEN || (length != 0u && length != PTC_TOKEN_SYMBOLS && all_digits);
}

typedef struct {
    uint16_t day_index;
    uint32_t nonce;
    uint16_t minutes;
    unsigned int version;
    bool is_v2;
    bool is_passcode;
    uint32_t passcode_id;
    char passcode_label[PTC_PASSCODE_LABEL_SIZE];
    uint8_t passcode_used_count;
    uint8_t passcode_max_uses;
} PtcVerifiedOfflineCode;

static PtcErrorCode verify_offline_code(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcRuntimeConfig *config,
    PtcClockSnapshot now,
    PtcRuntimeState *runtime_state,
    PtcVerifiedOfflineCode *verified)
{
    PtcTokenPayload token_v1;
    PtcTokenV2Payload token_v2;
    PtcErrorCode err;
    bool is_v2;
    bool used;
    if (!sysmodule || !request || !config || !runtime_state || !verified) return PTC_ERR_BAD_REQUEST;
    memset(verified, 0, sizeof(*verified));
    verified->day_index = now.day_index;
    verified->version = 1u;
    is_v2 = code_is_v2_candidate(request->code);
    verified->is_v2 = is_v2;
    if (is_v2) {
        if (!load_state(sysmodule, runtime_state)) return PTC_ERR_STORAGE_READ_FAILED;
        if (runtime_state->v2_cooldown_until > now.unix_seconds) return PTC_ERR_CODE_COOLDOWN;
        if (runtime_state->v2_cooldown_until != 0) {
            runtime_state->v2_failed_attempts = 0;
            runtime_state->v2_cooldown_until = 0;
        }
        if (ptc_passcode_code_valid(request->code)) {
            PtcDailyPasscodeStore passcodes;
            int found_idx;
            err = load_passcode_store(sysmodule, &passcodes);
            if (err != PTC_ERR_OK) return err;
            found_idx = ptc_passcode_store_find_by_code(&passcodes, request->code);
            if (found_idx >= 0) {
                const PtcDailyPasscode *item = &passcodes.items[found_idx];
                uint8_t used_count = 0u;
                uint8_t limit = item->max_uses == 0u ? 1u : item->max_uses;
                if (!item->enabled) return PTC_ERR_PASSCODE_DISABLED;
                if (!ptc_passcode_is_effective_on_day(item, now.day_index)) {
                    return PTC_ERR_PASSCODE_EXPIRED;
                }
                if (!ptc_passcode_matches_day_filter(item, now.day_index)) {
                    return PTC_ERR_PASSCODE_DAY_NOT_ALLOWED;
                }
                err = count_passcode_uses_in_period(sysmodule, now.day_index, item, &used_count);
                if (err != PTC_ERR_OK) return err;
                if (used_count >= limit) return PTC_ERR_PASSCODE_USED_TODAY;
                if (item->minutes > config->max_add_minutes) {
                    return PTC_ERR_MINUTES_EXCEED_LIMIT;
                }
                verified->is_passcode = true;
                verified->passcode_id = item->id;
                memcpy(verified->passcode_label, item->label, sizeof(verified->passcode_label));
                verified->passcode_used_count = used_count;
                verified->passcode_max_uses = limit;
                verified->minutes = item->minutes;
                verified->version = 3u;
                return PTC_ERR_OK;
            }
        }
        err = ptc_token_v2_verify(request->code, config->device_id, config->grant_secret, now.day_index,
            config->max_add_minutes, NULL, NULL, &token_v2);
        if (err == PTC_ERR_BAD_SIGNATURE) {
            sysmodule->config_cache_valid = false;
            if (load_config(sysmodule, config)) {
                err = ptc_token_v2_verify(request->code, config->device_id, config->grant_secret, now.day_index,
                    config->max_add_minutes, NULL, NULL, &token_v2);
            }
        }
        if (err == PTC_ERR_BAD_CODE || err == PTC_ERR_BAD_SIGNATURE) {
            if (runtime_state->v2_failed_attempts < PTC_V2_FAILURE_LIMIT) ++runtime_state->v2_failed_attempts;
            if (runtime_state->v2_failed_attempts >= PTC_V2_FAILURE_LIMIT) {
                runtime_state->v2_cooldown_until = now.unix_seconds + PTC_V2_COOLDOWN_SECONDS;
            }
            if (!save_state(sysmodule, runtime_state, now.unix_seconds)) return PTC_ERR_STORAGE_WRITE_FAILED;
        }
        if (err == PTC_ERR_OK) {
            err = check_nonce_used(sysmodule, now.day_index, token_v2.nonce, 2u, &used);
            if (err != PTC_ERR_OK) return err;
            if (used) return PTC_ERR_USED_TOKEN;
            verified->minutes = token_v2.minutes;
            verified->nonce = token_v2.nonce;
            verified->version = 2u;
        }
        return err;
    }
    err = ptc_token_verify(request->code, config->device_id, config->grant_secret, now.day_index,
        config->max_add_minutes, NULL, NULL, &token_v1);
    if (err == PTC_ERR_BAD_SIGNATURE) {
        sysmodule->config_cache_valid = false;
        if (load_config(sysmodule, config)) {
            err = ptc_token_verify(request->code, config->device_id, config->grant_secret, now.day_index,
                config->max_add_minutes, NULL, NULL, &token_v1);
        }
    }
    if (err == PTC_ERR_OK) {
        err = check_nonce_used(sysmodule, token_v1.day_index_since_2020, token_v1.nonce, 1u, &used);
        if (err != PTC_ERR_OK) return err;
        if (used) return PTC_ERR_USED_TOKEN;
        verified->day_index = token_v1.day_index_since_2020;
        verified->minutes = token_v1.minutes;
        verified->nonce = token_v1.nonce;
    }
    return err;
}

static bool process_preview_offline_code(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const PtcRuntimeConfig *config,
    bool disable_flag,
    PtcClockSnapshot now)
{
    PtcRuntimeConfig active_config = *config;
    PtcRuntimeState runtime_state;
    PtcVerifiedOfflineCode verified;
    PtcPctlStatus pctl_status;
    PtcRules rules;
    PtcResultState state;
    PtcOfflineCodePreview preview;
    PtcErrorCode err;
    PtcGrantPlan plan;
    char json[6144];

    PtcErrorCode schedule_error = schedule_grant_error(sysmodule, now);
    if (schedule_error != PTC_ERR_OK) return finish_with_error(
        sysmodule, request, "release", true, schedule_error, now.day_index);
    if (dock_blocks_grants(sysmodule, now)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_DOCK_ACTIVE, now.day_index);
    if (eye_care_blocks_grants(sysmodule)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_EYE_CARE_ACTIVE, now.day_index);

    if (disable_flag) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_DISABLED, now.day_index);
    }
    err = verify_offline_code(sysmodule, request, &active_config, now, &runtime_state, &verified);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true,
            err, now.day_index);
    }
    err = read_grant_status(sysmodule, now, &pctl_status);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true,
            err, now.day_index);
    }
    if (pctl_status.unrestricted_today) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_UNLIMITED_NOT_ALLOWED, now.day_index);
    }
    if (!load_rules(sysmodule, &rules)) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_RULES_INVALID, now.day_index);
    }
    if (ptc_rules_today_rule(&rules, now.day_index,
            ptc_weekday_from_day_index(now.day_index)).mode == PTC_RULE_MODE_UNLIMITED)
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_UNLIMITED_NOT_ALLOWED, now.day_index);
    err = plan_grant(&rules, now, &pctl_status, verified.minutes, &plan);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
        "release", true, err, now.day_index);
    memset(&preview, 0, sizeof(preview));
    preview.grant_minutes = verified.minutes;
    preview.effective_add_minutes = plan.effective_minutes;
    preview.capped = preview.effective_add_minutes < verified.minutes;
    preview.converts_unlimited_to_limited = pctl_status.unrestricted_today;
    preview.remaining_after_available = true;
    preview.remaining_after_minutes = plan.remaining_after_minutes;
    preview.is_passcode = verified.is_passcode;
    if (verified.is_passcode) {
        memcpy(preview.passcode_label, verified.passcode_label, sizeof(preview.passcode_label));
        preview.passcode_used_count = verified.passcode_used_count;
        preview.passcode_max_uses = verified.passcode_max_uses;
    }
    result_state_from_pctl(&state, now.day_index, &pctl_status);
    fill_extended_result_state(sysmodule, &state, &rules, &runtime_state, &pctl_status, now);
    err = grant_clock_error(sysmodule, request, now);
    if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
        "release", true, err, now.day_index);
    if (ptc_result_preview_ok_json(json, sizeof(json), request->request_id, request->type_text,
            &state, &preview, now.unix_seconds) != 0) {
        append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED, "preview_json");
        return false;
    }
    if (!write_result(sysmodule, request->request_id, json)) {
        append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED, "preview");
        return false;
    }
    append_event(sysmodule, request, "result_ok", PTC_ERR_OK, "preview_offline_code");
    return true;
}

static bool process_offline_code(PtcSysmodule *sysmodule, const PtcRequest *request, const PtcRuntimeConfig *config, bool disable_flag, PtcClockSnapshot now)
{
    PtcPctlStatus pctl_status;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcResultState state;
    char json[6144];
    PtcErrorCode err;
    PtcRuntimeConfig active_config;
    PtcVerifiedOfflineCode verified;
    uint16_t effective_add_minutes = 0;
    PtcGrantPlan plan;

    if (config) {
        active_config = *config;
    } else {
        memset(&active_config, 0, sizeof(active_config));
    }

    PtcErrorCode schedule_error = schedule_grant_error(sysmodule, now);
    if (schedule_error != PTC_ERR_OK) return finish_with_error(
        sysmodule, request, "release", true, schedule_error, now.day_index);
    if (dock_blocks_grants(sysmodule, now)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_DOCK_ACTIVE, now.day_index);
    if (eye_care_blocks_grants(sysmodule)) return finish_with_error(
        sysmodule, request, "release", true, PTC_ERR_EYE_CARE_ACTIVE, now.day_index);

    if (disable_flag) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
    }
    err = verify_offline_code(sysmodule, request, &active_config, now, &runtime_state, &verified);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    }
    err = read_grant_status(sysmodule, now, &pctl_status);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    }
    if (pctl_status.unrestricted_today) {
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_UNLIMITED_NOT_ALLOWED, now.day_index);
    }
    {
        uint16_t new_minutes;
        PtcDayRule active_rule;
        if (!load_rules(sysmodule, &rules)) return finish_with_error(sysmodule, request,
            "release", true, PTC_ERR_RULES_INVALID, now.day_index);
        active_rule = ptc_rules_today_rule(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index));
        if (active_rule.mode == PTC_RULE_MODE_UNLIMITED) return finish_with_error(
            sysmodule, request, "release", true, PTC_ERR_UNLIMITED_NOT_ALLOWED, now.day_index);
        err = plan_grant(&rules, now, &pctl_status, verified.minutes, &plan);
        if (err == PTC_ERR_OK && plan.effective_minutes == 0) err = PTC_ERR_MINUTES_EXCEED_LIMIT;
        if (err != PTC_ERR_OK) return finish_with_error(sysmodule, request,
            "release", true, err, now.day_index);
        /* Stack the granted minutes onto today's existing limit or played time rather than
           overwriting it, matching the add_today_minutes token action. */
        new_minutes = accumulate_today_limit(&rules, now.day_index, ptc_weekday_from_day_index(now.day_index), verified.minutes, plan.played_ceiling_minutes);
        effective_add_minutes = plan.effective_minutes;
        /* Apply to PCTL first (idempotent absolute write); persist the override
           only after it succeeds. On failure the nonce is not consumed and the
           same code may be re-entered, so persisting first would double-count. */
        err = apply_target(sysmodule, request, now, "release", PTC_PCTL_TARGET_LIMIT, new_minutes);
        if (err != PTC_ERR_OK) {
            return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
        }
        err = observe_target_with_optional_activation(sysmodule, request, now,
            "release", PTC_PCTL_TARGET_LIMIT, new_minutes,
            "offline_code", &pctl_status);
        if (err != PTC_ERR_OK) {
            if (!recovery_rollback(sysmodule)) {
                write_disable_flag(sysmodule, "transaction_restore_failed\n");
                err = PTC_ERR_RECOVERY_FAILED;
            }
            return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
        }
        if (!save_rules(sysmodule, &rules)) {
            append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED, "rules");
            err = PTC_ERR_STORAGE_WRITE_FAILED;
            if (!recovery_rollback(sysmodule)) {
                write_disable_flag(sysmodule, "transaction_restore_failed\n");
                err = PTC_ERR_RECOVERY_FAILED;
            }
            return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
        }
        append_event(sysmodule, request, "state_persisted", PTC_ERR_OK, "offline_code");
    }
    /* The observed target and rules are already validated. Reloading with
       ignored errors could replace them with an uninitialized result. */
    if (!load_state(sysmodule, &runtime_state)) {
        err = PTC_ERR_STORAGE_READ_FAILED;
        if (!recovery_rollback(sysmodule)) {
            write_disable_flag(sysmodule, "transaction_restore_failed\n");
            err = PTC_ERR_RECOVERY_FAILED;
        }
        return finish_with_error(sysmodule, request, "release", false, err, now.day_index);
    }
    result_state_from_pctl(&state, now.day_index, &pctl_status);
    fill_extended_result_state(sysmodule, &state, &rules, &runtime_state, &pctl_status, now);
    PtcClockSnapshot completed = result_completed_clock(sysmodule, now);
    (void)ptc_result_ok_json(json, sizeof(json), request->request_id, request->type_text, "release", false, &state, completed.unix_seconds);
    if (write_result(sysmodule, request->request_id, json)) {
        if (verified.is_v2 &&
            (runtime_state.v2_failed_attempts != 0 || runtime_state.v2_cooldown_until != 0)) {
            bool cleared;
            runtime_state.v2_failed_attempts = 0;
            runtime_state.v2_cooldown_until = 0;
            cleared = save_state(sysmodule, &runtime_state, completed.unix_seconds);
            append_event(sysmodule, request,
                cleared ? "v2_failures_cleared" : "result_write_failed",
                cleared ? PTC_ERR_OK : PTC_ERR_STORAGE_WRITE_FAILED,
                "v2_cooldown");
        }
        {
            PtcRedemptionHistoryRecord history_record;
            memset(&history_record, 0, sizeof(history_record));
            history_record.redeemed_at = completed.unix_seconds;
            history_record.day_index = verified.day_index;
            history_record.token_version = verified.version;
            history_record.grant_minutes = verified.minutes;
            history_record.effective_add_minutes = effective_add_minutes;
            history_record.remaining_after_available = state.remaining_available;
            history_record.remaining_after_minutes = state.remaining_available ? state.remaining_minutes : -1;
            if (verified.is_passcode) {
                history_record.passcode_id = verified.passcode_id;
                memcpy(history_record.passcode_label, verified.passcode_label,
                    sizeof(history_record.passcode_label));
            }
            if (!save_redemption_history(sysmodule, &history_record)) {
                char result_path[320];
                snprintf(result_path, sizeof(result_path), "%s/results/%s.json", sysmodule->app_root, request->request_id);
                (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, result_path);
                append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED,
                    "redemption_history");
                err = PTC_ERR_STORAGE_WRITE_FAILED;
                if (!recovery_rollback(sysmodule)) {
                    write_disable_flag(sysmodule, "transaction_restore_failed\n");
                    err = PTC_ERR_RECOVERY_FAILED;
                }
                return finish_with_error(sysmodule, request, "release", false,
                    err, now.day_index);
            }
        }
        {
            if (runtime_state.summary_day_index != now.day_index) {
                runtime_state.summary_day_index = now.day_index;
                runtime_state.summary_grant_minutes = 0u;
            }
            runtime_state.summary_grant_minutes = (uint16_t)(
                runtime_state.summary_grant_minutes + effective_add_minutes > 1440u ? 1440u :
                runtime_state.summary_grant_minutes + effective_add_minutes);
            bool activity_ok = verified.is_passcode
                ? record_activity_action_with_label(sysmodule, now, "passcode_redeem",
                    verified.minutes, effective_add_minutes, verified.passcode_label)
                : record_activity(sysmodule, request, now, verified.minutes, effective_add_minutes);
            if (!save_state(sysmodule, &runtime_state, completed.unix_seconds) ||
                !activity_ok) {
                char result_path[320];
                snprintf(result_path, sizeof(result_path), "%s/results/%s.json",
                    sysmodule->app_root, request->request_id);
                (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, result_path);
                err = PTC_ERR_STORAGE_WRITE_FAILED;
                if (!recovery_rollback(sysmodule)) {
                    write_disable_flag(sysmodule, "transaction_restore_failed\n");
                    err = PTC_ERR_RECOVERY_FAILED;
                }
                return finish_with_error(sysmodule, request, "release", false,
                    err, now.day_index);
            }
        }
        err = grant_clock_error(sysmodule, request, now);
        bool consumed = false;
        if (err == PTC_ERR_OK) {
            if (verified.is_passcode) {
                PtcDailyPasscodeStore passcodes;
                err = load_passcode_store(sysmodule, &passcodes);
                if (err == PTC_ERR_OK) {
                    err = compact_passcode_ledger(sysmodule, now.day_index, &passcodes);
                }
                if (err == PTC_ERR_OK) {
                    consumed = consume_passcode_today(sysmodule, request, now.day_index,
                        verified.passcode_id, completed.unix_seconds, effective_add_minutes);
                }
            } else {
                consumed = consume_nonce(sysmodule, request, verified.day_index,
                    verified.nonce, verified.version);
            }
        }
        if (err != PTC_ERR_OK || !consumed) {
            char result_path[320];
            snprintf(result_path, sizeof(result_path), "%s/results/%s.json", sysmodule->app_root, request->request_id);
            (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, result_path);
            if (err == PTC_ERR_OK) err = PTC_ERR_STORAGE_WRITE_FAILED;
            if (!recovery_rollback(sysmodule)) {
                write_disable_flag(sysmodule, "transaction_restore_failed\n");
                err = PTC_ERR_RECOVERY_FAILED;
            }
            return finish_with_error(sysmodule, request, "release", false,
                err, now.day_index);
        }
        append_event(sysmodule, request, "result_ok", PTC_ERR_OK, "");
        recovery_clear(sysmodule);
        return true;
    }
    append_event(sysmodule, request, "result_write_failed", PTC_ERR_STORAGE_WRITE_FAILED, "");
    if (recovery_path_exists(sysmodule)) {
        bool restored = recovery_rollback(sysmodule);
        append_event(sysmodule, request,
            restored ? "state_rollback_ok" : "state_rollback_failed",
            restored ? PTC_ERR_OK : PTC_ERR_RECOVERY_FAILED, "offline_code");
        if (!restored) write_disable_flag(sysmodule, "transaction_restore_failed\n");
    }
    return false;
}

static bool load_issued_nonces_for_day(
    const char *text,
    bool exists,
    uint16_t target_day,
    uint16_t today,
    bool issued[PTC_TOKEN_V2_MAX_NONCE + 1u],
    cJSON **clean_days_out)
{
    cJSON *root = NULL;
    cJSON *clean = NULL;
    const cJSON *version = NULL;
    const cJSON *days = NULL;
    memset(issued, 0, (PTC_TOKEN_V2_MAX_NONCE + 1u) * sizeof(bool));
    *clean_days_out = NULL;
    clean = cJSON_CreateObject();
    if (!clean) return false;
    if (!exists) {
        *clean_days_out = clean;
        return true;
    }
    root = cJSON_ParseWithOpts(text, NULL, true);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        cJSON_Delete(clean);
        return false;
    }
    version = cJSON_GetObjectItemCaseSensitive(root, "version");
    days = cJSON_GetObjectItemCaseSensitive(root, "days");
    if (cJSON_IsNumber(version) && version->valueint == 2 && cJSON_IsObject(days)) {
        const cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, days) {
            char *endptr = NULL;
            unsigned long d;
            if (!entry->string || !cJSON_IsArray(entry)) continue;
            d = strtoul(entry->string, &endptr, 10);
            if (endptr == entry->string || *endptr != '\0' || d < today || d > UINT16_MAX) continue;
            if (d == target_day) {
                const cJSON *item;
                cJSON_ArrayForEach(item, entry) {
                    if (cJSON_IsNumber(item) && item->valuedouble >= 0.0 &&
                        item->valuedouble <= (double)PTC_TOKEN_V2_MAX_NONCE &&
                        item->valuedouble == (double)(unsigned int)item->valuedouble) {
                        issued[(unsigned int)item->valuedouble] = true;
                    }
                }
            } else if (cJSON_GetArraySize(clean) < 15) {
                cJSON *dup = cJSON_Duplicate(entry, true);
                if (!dup || !cJSON_AddItemToObject(clean, entry->string, dup)) {
                    cJSON_Delete(dup);
                    cJSON_Delete(root);
                    cJSON_Delete(clean);
                    return false;
                }
            }
        }
        cJSON_Delete(root);
        *clean_days_out = clean;
        return true;
    }
    {
        const cJSON *stored_day = cJSON_GetObjectItemCaseSensitive(root, "day_index");
        const cJSON *nonces = cJSON_GetObjectItemCaseSensitive(root, "nonces");
        if (!cJSON_IsNumber(stored_day) || !cJSON_IsArray(nonces) ||
            stored_day->valuedouble < 0.0 || stored_day->valuedouble > (double)UINT16_MAX ||
            stored_day->valuedouble != (double)(uint16_t)stored_day->valuedouble) {
            cJSON_Delete(root);
            cJSON_Delete(clean);
            return false;
        }
        if ((uint16_t)stored_day->valuedouble == target_day) {
            const cJSON *item;
            cJSON_ArrayForEach(item, nonces) {
                if (cJSON_IsNumber(item) && item->valuedouble >= 0.0 &&
                    item->valuedouble <= (double)PTC_TOKEN_V2_MAX_NONCE &&
                    item->valuedouble == (double)(unsigned int)item->valuedouble) {
                    issued[(unsigned int)item->valuedouble] = true;
                }
            }
        } else if ((uint16_t)stored_day->valuedouble >= today) {
            char old_key[16];
            cJSON *dup = cJSON_Duplicate(nonces, true);
            snprintf(old_key, sizeof(old_key), "%u", (unsigned int)(uint16_t)stored_day->valuedouble);
            if (!dup || !cJSON_AddItemToObject(clean, old_key, dup)) {
                cJSON_Delete(dup);
                cJSON_Delete(root);
                cJSON_Delete(clean);
                return false;
            }
        }
        cJSON_Delete(root);
        *clean_days_out = clean;
        return true;
    }
}

static uint16_t issue_nonce_start(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now,
    uint8_t index)
{
    uint16_t start = 0u;
#ifdef __SWITCH__
    (void)sysmodule;
    (void)request;
    (void)now;
    (void)index;
    randomGet(&start, sizeof(start));
#else
    if (sysmodule->config_random) {
        uint8_t bytes[2] = {0};
        if (sysmodule->config_random(sysmodule->config_random_ctx, bytes, sizeof(bytes))) {
            return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
        }
    }
    {
        char seed_buf[160];
        uint8_t digest[PTC_SHA256_DIGEST_SIZE];
        PtcSha256Ctx sha;
        int n = snprintf(seed_buf, sizeof(seed_buf), "%s:%u:%lld",
            request ? request->request_id : "", (unsigned int)index, (long long)now.unix_seconds);
        ptc_sha256_init(&sha);
        ptc_sha256_update(&sha, (const uint8_t *)seed_buf, n > 0 ? (size_t)n : 0u);
        ptc_sha256_final(&sha, digest);
        start = (uint16_t)(((uint16_t)digest[0] << 8) | digest[1]);
    }
#endif
    return start;
}

static void rollback_issued_nonces(
    PtcSysmodule *sysmodule,
    const char *path,
    bool prev_existed,
    const char *prev_text)
{
    if (!sysmodule || !path) return;
    if (prev_existed && prev_text) {
        (void)sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, path, prev_text);
    } else if (sysmodule->storage->vtable->exists(sysmodule->storage, path)) {
        (void)sysmodule->storage->vtable->remove_path(sysmodule->storage, path);
    }
}

static bool process_issue_offline_code(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const PtcRuntimeConfig *config,
    bool disable_flag,
    PtcClockSnapshot now)
{
    enum { ISSUED_NONCES_FILE_SIZE = 16384 };
    PtcRuntimeConfig active_config;
    PtcRules rules;
    PtcRuntimeState runtime_state;
    PtcPctlStatus pctl_status;
    PtcResultState state;
    PtcIssuedOfflineCodes issued_out;
    PtcErrorCode err;
    uint16_t target_day;
    uint16_t max_minutes;
    uint16_t minutes;
    uint8_t count;
    uint8_t tier = 0u;
    uint16_t available = 0u;
    uint16_t issued_count_after = 0u;
    bool consumed[PTC_TOKEN_V2_MAX_NONCE + 1u] = {false};
    bool issued[PTC_TOKEN_V2_MAX_NONCE + 1u] = {false};
    bool prev_existed = false;
    char issued_path[320];
    char *prev_text = NULL;
    cJSON *days_map = NULL;
    cJSON *root = NULL;
    cJSON *nonces_arr = NULL;
    char *rendered = NULL;
    char json[6144];
    char date_label[16] = "";
    char audit_label[PTC_PASSCODE_LABEL_SIZE] = "";
    char day_key[16];
    unsigned int n;
    uint8_t i;

    if (disable_flag) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_DISABLED, now.day_index);
    }
    if (now.day_index == 0u || now.unix_seconds <= 0) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_BAD_CLOCK, now.day_index);
    }
    target_day = request->issue_offline_code.day_index;
    minutes = request->issue_offline_code.minutes;
    count = request->issue_offline_code.count;
    if (target_day < now.day_index || (uint32_t)target_day > (uint32_t)now.day_index + 365u) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_WRONG_DATE, now.day_index);
    }
    if (count < 1u || count > PTC_ISSUE_OFFLINE_CODE_MAX_COUNT) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_BAD_REQUEST, now.day_index);
    }
    memset(&active_config, 0, sizeof(active_config));
    if (config) active_config = *config;
    if (active_config.device_id[0] == '\0' || active_config.grant_secret[0] == '\0') {
        sysmodule->config_cache_valid = false;
        if (!load_config(sysmodule, &active_config)) {
            return finish_with_error(sysmodule, request, "release", true, PTC_ERR_CONFIG_INVALID, now.day_index);
        }
    }
    if (active_config.device_id[0] == '\0' || active_config.grant_secret[0] == '\0') {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_CONFIG_INVALID, now.day_index);
    }
    max_minutes = (active_config.max_add_minutes >= 1u && active_config.max_add_minutes <= PTC_TOKEN_V2_MAX_MINUTES)
        ? active_config.max_add_minutes : PTC_TOKEN_V2_MAX_MINUTES;
    if (minutes > max_minutes) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_MINUTES_EXCEED_LIMIT, now.day_index);
    }
    if (ptc_token_v2_tier_for_minutes(minutes, &tier) != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_BAD_REQUEST, now.day_index);
    }
    err = collect_consumed_v2_nonces(sysmodule, target_day, consumed);
    if (err != PTC_ERR_OK) {
        return finish_with_error(sysmodule, request, "release", true, err, now.day_index);
    }

    join_path(issued_path, sizeof(issued_path), sysmodule->app_root, "issued_nonces.json");
    prev_text = (char *)calloc(ISSUED_NONCES_FILE_SIZE, 1u);
    if (!prev_text) {
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_STORAGE_READ_FAILED, now.day_index);
    }
    if (sysmodule->storage->vtable->read_text_status) {
        PtcStorageReadResult res = sysmodule->storage->vtable->read_text_status(
            sysmodule->storage, issued_path, prev_text, ISSUED_NONCES_FILE_SIZE);
        if (res == PTC_STORAGE_READ_MISSING) {
            prev_existed = false;
        } else if (res == PTC_STORAGE_READ_OK) {
            prev_existed = true;
        } else {
            free(prev_text);
            return finish_with_error(sysmodule, request, "release", true, PTC_ERR_STORAGE_READ_FAILED, now.day_index);
        }
    } else if (sysmodule->storage->vtable->exists(sysmodule->storage, issued_path)) {
        prev_existed = true;
        if (!sysmodule->storage->vtable->read_text(sysmodule->storage, issued_path, prev_text, ISSUED_NONCES_FILE_SIZE)) {
            free(prev_text);
            return finish_with_error(sysmodule, request, "release", true, PTC_ERR_STORAGE_READ_FAILED, now.day_index);
        }
    }
    if (!load_issued_nonces_for_day(prev_text, prev_existed, target_day, now.day_index, issued, &days_map)) {
        free(prev_text);
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_STORAGE_READ_FAILED, now.day_index);
    }
    for (n = 0u; n <= PTC_TOKEN_V2_MAX_NONCE; ++n) {
        if (!consumed[n] && !issued[n]) ++available;
    }
    if (available < count) {
        cJSON_Delete(days_map);
        free(prev_text);
        return finish_with_error(sysmodule, request, "release", true,
            PTC_ERR_OFFLINE_CODE_QUOTA_EXHAUSTED, now.day_index);
    }

    memset(&issued_out, 0, sizeof(issued_out));
    issued_out.day_index = target_day;
    issued_out.minutes = minutes;
    issued_out.count = count;
    issued_out.max_add_minutes = max_minutes;
    for (i = 0u; i < count; ++i) {
        uint16_t nonce = 0u;
        uint16_t start = issue_nonce_start(sysmodule, request, now, i);
        if (!ptc_token_v2_find_available_nonce(consumed, issued, start, &nonce) ||
            ptc_token_v2_encode(tier, nonce, active_config.device_id, active_config.grant_secret,
                target_day, issued_out.codes[i]) != PTC_ERR_OK) {
            cJSON_Delete(days_map);
            free(prev_text);
            return finish_with_error(sysmodule, request, "release", true,
                PTC_ERR_OFFLINE_CODE_QUOTA_EXHAUSTED, now.day_index);
        }
        issued[nonce] = true;
    }
    for (n = 0u; n <= PTC_TOKEN_V2_MAX_NONCE; ++n) {
        if (issued[n]) ++issued_count_after;
    }
    issued_out.issued_count = issued_count_after;
    issued_out.remaining_nonces = (uint16_t)(available - count);

    root = cJSON_CreateObject();
    nonces_arr = cJSON_CreateArray();
    if (!root || !nonces_arr) {
        cJSON_Delete(root);
        cJSON_Delete(nonces_arr);
        cJSON_Delete(days_map);
        free(prev_text);
        return finish_with_error(sysmodule, request, "release", true, PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    }
    for (n = 0u; n <= PTC_TOKEN_V2_MAX_NONCE; ++n) {
        if (issued[n]) cJSON_AddItemToArray(nonces_arr, cJSON_CreateNumber((double)n));
    }
    snprintf(day_key, sizeof(day_key), "%u", (unsigned int)target_day);
    cJSON_DeleteItemFromObject(days_map, day_key);
    cJSON_AddItemToObject(days_map, day_key, nonces_arr);
    cJSON_AddNumberToObject(root, "version", 2);
    cJSON_AddItemToObject(root, "days", days_map);
    rendered = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!rendered || strlen(rendered) >= ISSUED_NONCES_FILE_SIZE ||
        !sysmodule->storage->vtable->write_text_atomic(sysmodule->storage, issued_path, rendered)) {
        free(rendered);
        free(prev_text);
        return finish_with_error(sysmodule, request, "release", false, PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
    }
    free(rendered);

    ptc_result_state_default(&state, now.day_index);
    if (load_rules(sysmodule, &rules) && load_state(sysmodule, &runtime_state) &&
        sysmodule->pctl->vtable->read_status(sysmodule->pctl,
            ptc_weekday_from_day_index(now.day_index), &pctl_status) == PTC_ERR_OK) {
        result_state_from_pctl(&state, now.day_index, &pctl_status);
        fill_extended_result_state(sysmodule, &state, &rules, &runtime_state, &pctl_status, now);
    }
    {
        PtcClockSnapshot completed = result_completed_clock(sysmodule, now);
        if (ptc_result_issued_codes_ok_json(json, sizeof(json), request->request_id,
                request->type_text, &state, &issued_out, completed.unix_seconds) != 0 ||
            !write_result(sysmodule, request->request_id, json)) {
            rollback_issued_nonces(sysmodule, issued_path, prev_existed, prev_text);
            free(prev_text);
            return finish_with_error(sysmodule, request, "release", false,
                PTC_ERR_STORAGE_WRITE_FAILED, now.day_index);
        }
    }
    free(prev_text);
    (void)ptc_format_date(target_day, date_label);
    if (count > 1u) {
        snprintf(audit_label, sizeof(audit_label), "%s x%u", date_label, (unsigned int)count);
    } else {
        snprintf(audit_label, sizeof(audit_label), "%s", date_label);
    }
    (void)record_activity_action_with_label(sysmodule, now, "grant_lan_issue",
        minutes, minutes, audit_label);
    append_event(sysmodule, request, "result_ok", PTC_ERR_OK, "issue_offline_code");
    return true;
}

bool process_grant_request_surface(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const PtcRuntimeConfig *config,
    bool disable_flag,
    PtcClockSnapshot now)
{
    switch (request->type) {
    case PTC_REQUEST_CLAIM_DAILY_BUFFER:
        (void)process_claim_daily_buffer(sysmodule, request, disable_flag, now);
        return true;
    case PTC_REQUEST_OFFLINE_CODE:
        (void)process_offline_code(sysmodule, request, config, disable_flag, now);
        return true;
    case PTC_REQUEST_PREVIEW_OFFLINE_CODE:
        (void)process_preview_offline_code(sysmodule, request, config, disable_flag, now);
        return true;
    case PTC_REQUEST_ISSUE_OFFLINE_CODE:
        (void)process_issue_offline_code(sysmodule, request, config, disable_flag, now);
        return true;
    default:
        return false;
    }
}
