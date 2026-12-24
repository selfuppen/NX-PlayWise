#ifndef PTC_COMPANION_REQUEST_CLIENT_H
#define PTC_COMPANION_REQUEST_CLIENT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "../common/rules/rules.h"
#include "../common/token/passcode.h"

int ptc_companion_status_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at);
int ptc_companion_offline_code_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at, const char *code);
int ptc_companion_preview_offline_code_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at, const char *code);
int ptc_companion_parent_minutes_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at, const char *type, uint16_t minutes);
int ptc_companion_empty_payload_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at, const char *type);
int ptc_companion_set_weekly_template_request_json(char *out, size_t out_size, const char *request_id, int64_t created_at, const PtcDayRule week[7]);
int ptc_companion_set_holiday_policy_request_json(char *out, size_t out_size, const char *request_id,
    int64_t created_at, bool enabled, PtcDayRule holiday_rule, PtcDayRule makeup_workday_rule);
int ptc_companion_set_scheduled_override_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcScheduledOverride *scheduled_override);
int ptc_companion_set_autonomy_policy_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcAutonomyPolicy *policy);
int ptc_companion_set_eye_care_policy_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcEyeCarePolicy *policy);
int ptc_companion_skip_eye_care_break_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint64_t break_id);
int ptc_companion_set_bedtime_policy_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcBedtimePolicy *policy, bool apply_immediately);
int ptc_companion_skip_bedtime_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint64_t window_instance_id);
int ptc_companion_clear_bedtime_skip_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint64_t window_instance_id);
int ptc_companion_confirm_bedtime_requirements_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, bool official_setting_confirmed,
    bool overlay_risk_accepted, uint16_t confirmation_version, const char *environment_fingerprint);
int ptc_companion_overlay_ready_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const char *release_id,
    const char *boot_id, const char *environment_fingerprint);

int ptc_companion_set_dock_policy_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcDockPolicy *policy);
int ptc_companion_waive_dock_policy_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint16_t day_index);
int ptc_companion_upsert_daily_passcode_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const PtcDailyPasscode *passcode);
int ptc_companion_set_daily_passcode_enabled_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint32_t id, bool enabled);
int ptc_companion_delete_daily_passcode_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, uint32_t id);
int ptc_companion_log_activity_request_json(char *out, size_t out_size,
    const char *request_id, int64_t created_at, const char *action,
    uint16_t minutes, const char *label);

#endif
