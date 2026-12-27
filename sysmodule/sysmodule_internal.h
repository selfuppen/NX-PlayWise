#ifndef PTC_SYSMODULE_INTERNAL_H
#define PTC_SYSMODULE_INTERNAL_H

#include "sysmodule_core.h"
#include "lab_session.h"
#include "lab_selfdrive.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/crypto/sha256.h"
#include "../common/protocol/activity_history.h"
#include "../common/protocol/request_schema.h"
#include "../common/protocol/redemption_history.h"
#include "../common/protocol/result_builder.h"
#include "../common/rules/rules.h"
#include "../common/rules/holiday_calendar.h"
#include "../common/time/ptc_time.h"
#include "../common/usage/daily_summary.h"
#include "../common/usage/usage_counter.h"
#include "../common/token/token_v1.h"
#include "../common/token/token_v2.h"
#include "../common/token/passcode.h"
#include "../common/version.h"

typedef struct {
    char device_id[80];
    char grant_secret[128];
    uint16_t max_add_minutes;
} PtcRuntimeConfig;

/* Stack-local to one Enforce pass; never survives a control write. */
typedef struct {
    bool sampled;
    PtcClockSnapshot clock;
    PtcErrorCode error;
    PtcPctlStatus status;
} PtcControlObservation;

PtcErrorCode read_control_observation(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    PtcControlObservation *observation, PtcPctlStatus *out);
PtcOperationModeStatus ptc_read_operation_mode(PtcSysmodule *sysmodule);
bool dock_policy_enabled(const PtcRules *rules);
int bootstrap_setup_for_tick(PtcSysmodule *sysmodule, bool *active);
uint32_t sampled_state_interval(const PtcSysmodule *sysmodule, const PtcRuntimeState *state);
bool dock_policy_blocks(PtcSysmodule *sysmodule, const PtcRules *rules,
    const PtcRuntimeState *state, PtcClockSnapshot now);
bool dock_policy_blocks_with_mode(const PtcRules *rules,
    const PtcRuntimeState *state, PtcClockSnapshot now, PtcOperationModeStatus mode);
bool dock_blocks_grants(PtcSysmodule *sysmodule, PtcClockSnapshot now);
void dock_sample_usage(PtcSysmodule *sysmodule, const PtcRules *rules,
    PtcRuntimeState *state, PtcClockSnapshot now);
void dock_sample_usage_observed(PtcSysmodule *sysmodule, const PtcRules *rules,
    PtcRuntimeState *state, PtcClockSnapshot now, PtcControlObservation *observation);
void dock_sample_usage_observed_mode(PtcSysmodule *sysmodule, const PtcRules *rules,
    PtcRuntimeState *state, PtcClockSnapshot now, PtcControlObservation *observation,
    PtcOperationModeStatus *mode_out);
void dock_rebaseline(PtcSysmodule *sysmodule, PtcRuntimeState *state, uint8_t weekday);
bool direct_usage_sample(const PtcPctlStatus *status, PtcClockSnapshot now, PtcUsageCounter *out);
PtcClockSnapshot usage_sample_clock(PtcSysmodule *sysmodule, PtcClockSnapshot request_now);
PtcClockSnapshot result_completed_clock(PtcSysmodule *sysmodule, PtcClockSnapshot request_now);
void reset_eye_care_cycle(PtcRuntimeState *state, uint16_t day_index);
bool eye_care_sample_direct(const PtcRules *rules, PtcRuntimeState *state,
    const PtcPctlStatus *status, PtcClockSnapshot now, bool dock_blocked);
void dock_sample_direct(PtcRuntimeState *state, const PtcPctlStatus *status,
    PtcClockSnapshot now, PtcOperationMode mode, bool boot_gap);
bool process_dock_request(PtcSysmodule *sysmodule, const PtcRequest *request,
    bool disabled, PtcClockSnapshot now);

typedef struct {
    char phase[32];
    char compatibility_status[24];
    bool restriction_cleared;
    bool snapshot_available;
    int64_t activate_after;
    bool handover_today_pending;
    uint16_t handover_day_index;
    bool handover_unlimited;
    uint16_t handover_minutes;
    bool handover_remaining_available;
    uint16_t handover_remaining_minutes;
    char last_error[64];
} PtcSetupState;

#define PTC_V2_FAILURE_LIMIT 5u
#define PTC_V2_COOLDOWN_SECONDS 600

/* Retention streams directory entries and deletes expired items in bounded
   batches of 64 names (~8 KiB on stack), preventing 256-entry starvation while
   keeping main-thread stack usage well below the 128 KiB limit. */
#define PTC_CLEANUP_BATCH_LIMIT 64u
#define PTC_LOG_RETENTION_DAYS 90u
#define PTC_QUEUE_RETENTION_DAYS 30u

void join_path(char *out, size_t out_size, const char *a, const char *b);
bool daily_log_path(PtcSysmodule *sysmodule, PtcClockSnapshot now, const char *name,
    char *out, size_t out_size);
void invalidate_all_caches(PtcSysmodule *sysmodule);
bool json_string(const char *text, const char *key, char *out, size_t out_size);
bool json_bool_value(const char *text, const char *key, bool *out);
bool load_setup_state(PtcSysmodule *sysmodule, PtcSetupState *setup);
bool save_setup_state(PtcSysmodule *sysmodule, const PtcSetupState *setup);
bool save_install_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot, int64_t captured_at);
bool load_install_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot);
bool save_bedtime_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot,
    const PtcBedtimeEvaluation *evaluation, int64_t captured_at);
bool load_bedtime_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot,
    uint64_t *window_instance_id, uint16_t *start_day_index);
void clear_bedtime_snapshot(PtcSysmodule *sysmodule);
bool save_eye_care_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot,
    int64_t captured_at);
bool load_eye_care_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot);
void clear_eye_care_snapshot(PtcSysmodule *sysmodule);
bool save_dock_snapshot(PtcSysmodule *sysmodule, const PtcPctlSettingsSnapshot *snapshot, int64_t captured_at);
bool load_dock_snapshot(PtcSysmodule *sysmodule, PtcPctlSettingsSnapshot *snapshot);
void clear_dock_snapshot(PtcSysmodule *sysmodule);
bool recovery_path_exists(PtcSysmodule *sysmodule);
bool recovery_owned_by(PtcSysmodule *sysmodule, const PtcRequest *request);
int ptc_sysmodule_enforce_request(PtcSysmodule *sysmodule, const PtcRequest *request);
void ptc_sysmodule_note_reason(PtcSysmodule *sysmodule, const PtcRules *rules,
    const PtcRuntimeState *state, const PtcPctlStatus *status, PtcClockSnapshot now);
bool recovery_begin(PtcSysmodule *sysmodule, const PtcRequest *request, PtcClockSnapshot now);
void recovery_clear(PtcSysmodule *sysmodule);
bool recovery_rollback(PtcSysmodule *sysmodule);
const char *pctl_target_mode_name(PtcPctlTargetMode mode);
bool sysmodule_environment_fingerprint(PtcSysmodule *sysmodule, char out[65]);
bool load_config(PtcSysmodule *sysmodule, PtcRuntimeConfig *config);
bool load_rules(PtcSysmodule *sysmodule, PtcRules *rules);
bool load_rules_for_day(PtcSysmodule *sysmodule, uint16_t day_index, PtcRules *rules);
bool save_rules(PtcSysmodule *sysmodule, const PtcRules *rules);
PtcErrorCode check_expected_rules_sha256(PtcSysmodule *sysmodule, const PtcRequest *request);
bool restore_rules(PtcSysmodule *sysmodule, const PtcRules *rules, bool existed);
bool load_state(PtcSysmodule *sysmodule, PtcRuntimeState *state);
bool save_state(PtcSysmodule *sysmodule, const PtcRuntimeState *state, int64_t updated_at);
/* Enforce 的用量采样提交点专用：只有采样字段单调前进时允许按
   state_persist_interval_s 合并落盘，其余变化与 save_state 完全相同。 */
bool save_state_sampled(PtcSysmodule *sysmodule, const PtcRuntimeState *state, int64_t updated_at);
void append_event(PtcSysmodule *sysmodule, const PtcRequest *request, const char *event, PtcErrorCode error, const char *detail);
void take_pctl_debug_snapshot(PtcSysmodule *sysmodule, PtcPctlDebugSnapshot *out);
uint32_t last_pctl_ipc_result(PtcSysmodule *sysmodule);
void append_pctl_debug(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const char *stage,
    const char *mode,
    const PtcPctlTarget *target,
    PtcErrorCode error,
    uint32_t ipc_result,
    const PtcPctlDebugSnapshot *before,
    const PtcPctlDebugSnapshot *after);
PtcErrorCode check_nonce_used(PtcSysmodule *sysmodule, uint16_t day_index, uint32_t nonce,
                            unsigned int version, bool *used);
PtcErrorCode collect_consumed_v2_nonces(PtcSysmodule *sysmodule, uint16_t day_index,
                                        bool consumed[PTC_TOKEN_V2_MAX_NONCE + 1u]);
PtcErrorCode compact_nonce_ledger(PtcSysmodule *sysmodule, uint16_t day_index);
bool consume_nonce(PtcSysmodule *sysmodule, const PtcRequest *request, uint16_t day_index, uint32_t nonce, unsigned int token_version);
PtcErrorCode load_passcode_store(PtcSysmodule *sysmodule, PtcDailyPasscodeStore *out);
bool save_passcode_store(PtcSysmodule *sysmodule, const PtcDailyPasscodeStore *store);
PtcErrorCode count_passcode_uses_in_period(PtcSysmodule *sysmodule, uint16_t day_index,
                                           const PtcDailyPasscode *item, uint8_t *used_count);
PtcErrorCode compact_passcode_ledger(PtcSysmodule *sysmodule, uint16_t day_index,
                                     const PtcDailyPasscodeStore *store);
bool consume_passcode_today(PtcSysmodule *sysmodule, const PtcRequest *request,
                            uint16_t day_index, uint32_t passcode_id,
                            int64_t used_at, uint16_t effective_minutes);
bool passcode_conflicts_pin_auth_json(const char *auth_text, const char *code);
bool process_passcode_management_request(PtcSysmodule *sysmodule, const PtcRequest *request,
                                         const PtcRuntimeConfig *config, bool disable_flag,
                                         PtcClockSnapshot now);
bool save_redemption_history(
    PtcSysmodule *sysmodule,
    const PtcRedemptionHistoryRecord *record);
bool clear_redemption_history(PtcSysmodule *sysmodule);
bool save_activity_history(PtcSysmodule *sysmodule, const PtcActivityHistoryRecord *record);
bool clear_activity_history(PtcSysmodule *sysmodule);
int64_t result_played_minutes(const PtcPctlStatus *status);
void result_state_from_pctl(
    PtcResultState *state,
    uint16_t day_index,
    const PtcPctlStatus *status);
bool write_result(PtcSysmodule *sysmodule, const char *request_id, const char *json);
bool record_activity_action_with_label(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const char *action, uint16_t minutes, uint16_t effective_minutes, const char *label);
bool record_activity_action(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const char *action, uint16_t minutes, uint16_t effective_minutes);
bool record_activity(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now, uint16_t minutes, uint16_t effective_minutes);
bool bedtime_overlay_verified(PtcSysmodule *sysmodule);
void fill_extended_result_state(PtcSysmodule *sysmodule, PtcResultState *state,
    const PtcRules *rules, const PtcRuntimeState *runtime_state,
    const PtcPctlStatus *pctl_status, PtcClockSnapshot now);
bool write_current_status_result(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const char *mode,
    bool dry_run,
    PtcClockSnapshot now,
    bool commits_recovery);
bool process_status(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now);
int usage_summary_tick(PtcSysmodule *sysmodule, PtcClockSnapshot now, const PtcControlObservation *observation);
int usage_summary_for_tick(PtcSysmodule *sysmodule, PtcClockSnapshot now,
    const PtcControlObservation *observation, const PtcRules *validated_rules, bool active_setup);
bool request_file_path(char *out, size_t out_size, const PtcSysmodule *sysmodule, const char *queue, const char *name);
PtcErrorCode ptc_backup_before_write(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const char *mode);
bool ptc_pctl_settings_snapshot_equal(
    const PtcPctlSettingsSnapshot *a,
    const PtcPctlSettingsSnapshot *b);
PtcErrorCode apply_target(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now,
    const char *mode_name,
    PtcPctlTargetMode mode,
    uint16_t minutes);
bool request_file_stem(const char *name, char *out, size_t out_size);
bool finish_with_error(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const char *mode,
    bool dry_run,
    PtcErrorCode error,
    uint16_t day_index);
PtcPctlTargetMode target_from_day_rule(PtcDayRule rule);

/* 1952 consumption is independent of the allowance. Health policies must not
   replace an unlimited rule with a synthetic LIMIT, including after recovery.
   Callers compose restriction reasons as BLOCKED/0 over this unchanged base. */
static inline PtcPctlTargetMode ptc_compose_base_target(PtcDayRule day_rule, uint16_t *minutes)
{
    *minutes = day_rule.mode == PTC_RULE_MODE_UNLIMITED ? 0u : day_rule.minutes;
    return target_from_day_rule(day_rule);
}
typedef struct {
    uint16_t played_ceiling_minutes;
    uint16_t target_minutes;
    uint16_t effective_minutes;
    int64_t remaining_after_minutes;
} PtcGrantPlan;
PtcErrorCode read_grant_status(PtcSysmodule *sysmodule, PtcClockSnapshot now, PtcPctlStatus *status);
PtcErrorCode grant_clock_error(PtcSysmodule *sysmodule, const PtcRequest *request, PtcClockSnapshot now);
PtcErrorCode plan_grant(const PtcRules *rules, PtcClockSnapshot now,
    const PtcPctlStatus *status, uint16_t minutes, PtcGrantPlan *plan);
uint16_t accumulate_today_limit(PtcRules *rules, uint16_t day_index, uint8_t weekday, uint16_t add_minutes, uint16_t played_minutes);
PtcErrorCode update_rules_for_request(PtcSysmodule *sysmodule, const PtcRequest *request, PtcRules *rules, PtcRuntimeState *runtime_state, PtcClockSnapshot now, uint16_t played_minutes);
void effect_wait(PtcSysmodule *sysmodule, uint32_t milliseconds);
static inline PtcScheduleEvaluation schedule_at(const PtcRules *rules,
    const PtcRuntimeState *state, PtcClockSnapshot now)
{
    return ptc_schedule_evaluate(rules, now.day_index, ptc_weekday_from_day_index(now.day_index),
        now.minute_of_day, state->bedtime_skipped_instance_id, &state->school_skips);
}
PtcErrorCode schedule_grant_error(PtcSysmodule *sysmodule, PtcClockSnapshot now);
bool eye_care_blocks_grants(PtcSysmodule *sysmodule);
bool target_settings_observed(
    PtcPctlTargetMode mode,
    uint16_t minutes,
    const PtcPctlStatus *status);
PtcErrorCode observe_target_with_optional_activation(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    PtcClockSnapshot now,
    const char *mode_name,
    PtcPctlTargetMode target_mode,
    uint16_t minutes,
    const char *event_detail,
    PtcPctlStatus *observed);
PtcErrorCode restore_snapshot_exact(
    PtcSysmodule *sysmodule,
    const PtcPctlSettingsSnapshot *original,
    PtcPctlSettingsSnapshot *restored_snapshot,
    PtcPctlStatus *restored_status,
    uint8_t weekday,
    bool *raw_restored,
    bool *timer_restored);
bool process_complete_setup(PtcSysmodule *sysmodule, const PtcRequest *request,
    const PtcRuntimeConfig *config, bool disable_flag, PtcClockSnapshot now);
bool process_retry_setup_release(PtcSysmodule *sysmodule, const PtcRequest *request,
    const PtcRuntimeConfig *config, PtcClockSnapshot now);
bool process_restore_install_snapshot(PtcSysmodule *sysmodule, const PtcRequest *request,
    PtcClockSnapshot now);
void write_disable_flag(PtcSysmodule *sysmodule, const char *reason);
void write_disable_flag_with_action(PtcSysmodule *sysmodule, const char *reason, const char *activity_action);
PtcErrorCode restore_bedtime_base(PtcSysmodule *sysmodule, const PtcRequest *request,
    const PtcRules *rules,
    PtcRuntimeState *runtime_state, PtcClockSnapshot now, bool *rolled_back_out);
bool process_grant_request_surface(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    const PtcRuntimeConfig *config,
    bool disable_flag,
    PtcClockSnapshot now);
bool process_recovery_request_surface(
    PtcSysmodule *sysmodule,
    const PtcRequest *request,
    bool disable_flag,
    PtcClockSnapshot now);
void process_request_text(PtcSysmodule *sysmodule, const char *request_text, const char *expected_request_id);
bool process_calendar_request(PtcSysmodule *sysmodule, const PtcRequest *request,
                              bool disable_flag, PtcClockSnapshot now);

bool config_backup_rollback_files(PtcSysmodule *sysmodule);
bool process_config_backup_request(PtcSysmodule *sysmodule, const PtcRequest *request, bool disabled, PtcClockSnapshot now);

#endif
