#ifndef PTC_RESULT_BUILDER_H
#define PTC_RESULT_BUILDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "error_code.h"
#include "../rules/rules.h"

#define PTC_RESULT_FORECAST_DAYS 7u

typedef struct {
    uint16_t day_index;
    int mode;
    uint16_t minutes;
    const char *rule_source;
    bool calendar_covered;
} PtcResultForecastDay;

typedef struct {
    uint16_t day_index;
    bool restriction_enabled_available;
    bool local_clock_available;
    uint32_t local_second_of_day;
    int64_t local_clock_captured_at;
    bool restriction_enabled;
    bool temporary_unlocked_available;
    bool temporary_unlocked;
    int limited_today;
    int blocked_today;
    int unrestricted_today;
    bool remaining_available;
    int64_t remaining_minutes;
    bool played_minutes_available;
    int64_t played_minutes;
    bool usage_supported;
    bool usage_available;
    uint64_t usage_ns;
    int64_t usage_captured_at;
    uint32_t usage_result;
    bool signed_remaining_ns_available;
    int64_t signed_remaining_ns;
    int play_timer_enabled;
    int restricted_now;
    const char *rule_source;
    bool calendar_covered;
    bool calendar_update_warning;
    const char *calendar_day_type;
    const char *calendar_option_id;
    const char *calendar_source;
    PtcResultForecastDay forecast[PTC_RESULT_FORECAST_DAYS];
    uint16_t daily_buffer_minutes;
    bool daily_buffer_claimed;
    bool daily_buffer_available;
    const char *daily_buffer_reason;
    bool usage_summary_available;
    uint16_t usage_known_days_7;
    uint32_t usage_consumed_minutes_7;
    uint16_t usage_known_days_30;
    uint32_t usage_consumed_minutes_30;
    bool usage_direct_present;
    uint16_t usage_direct_days_7;
    uint16_t usage_direct_days_30;
    uint32_t usage_direct_minutes_7;
    uint32_t usage_direct_minutes_30;
    int64_t usage_last_captured_at;
    int64_t usage_last_observed_at;
    bool usage_latest_available;
    bool bedtime_enabled;
    bool bedtime_active;
    bool bedtime_skipped;
    uint64_t bedtime_window_instance_id;
    uint16_t bedtime_start_day_index;
    uint16_t bedtime_start_minute;
    uint16_t bedtime_end_minute;
    const char *bedtime_source;
    bool bedtime_next_available;
    uint16_t bedtime_next_start_day_index;
    uint16_t bedtime_next_start_minute;
    uint16_t bedtime_next_end_minute;
    uint64_t bedtime_next_window_instance_id;
    bool bedtime_skipped_window_available;
    uint64_t bedtime_skipped_window_instance_id;
    uint16_t bedtime_skipped_start_day_index;
    uint16_t bedtime_skipped_start_minute;
    uint16_t bedtime_skipped_end_minute;
    const char *bedtime_skipped_source;
    bool bedtime_official_setting_confirmed;
    bool bedtime_overlay_verified;
    const char *bedtime_recovery_phase;
    PtcSchoolStatus school;
    bool daily_restriction_active;
    bool eye_care_enabled;
    uint16_t eye_care_play_minutes;
    uint16_t eye_care_rest_minutes;
    const char *eye_care_phase;
    uint16_t eye_care_used_minutes;
    int64_t eye_care_rest_remaining_seconds;
    uint64_t eye_care_break_id;
    bool eye_care_unlimited_capped;
    const char *eye_care_usage_source;
    const char *eye_care_usage_quality;
    uint64_t eye_care_used_ns;
    int64_t eye_care_usage_captured_at;
    bool dock_available;
    bool force_docked;
    bool undocked_limit_enabled;
    uint16_t undocked_daily_minutes;
    const char *operation_mode;
    bool dock_supported_available;
    bool dock_supported;
    bool undocked_usage_available;
    uint16_t undocked_used_minutes;
    uint16_t undocked_remaining_minutes;
    bool dock_waived_today;
    bool dock_restriction_active;
    bool dock_unlimited_capped;
    const char *dock_usage_source;
    const char *dock_usage_quality;
    int64_t dock_usage_captured_at;
} PtcResultState;

typedef struct {
    uint16_t grant_minutes;
    bool remaining_after_available;
    int64_t remaining_after_minutes;
    uint16_t effective_add_minutes;
    bool capped;
    bool converts_unlimited_to_limited;
    bool is_passcode;
    char passcode_label[25];
    uint8_t passcode_used_count;
    uint8_t passcode_max_uses;
} PtcOfflineCodePreview;

#define PTC_RESULT_ISSUED_CODES_MAX 5u
typedef struct {
    uint16_t day_index;
    uint16_t minutes;
    uint8_t count;
    char codes[PTC_RESULT_ISSUED_CODES_MAX][9];
    uint16_t issued_count;
    uint16_t remaining_nonces;
    uint16_t max_add_minutes;
} PtcIssuedOfflineCodes;

void ptc_result_state_default(PtcResultState *state, uint16_t day_index);
PtcErrorCode ptc_result_validate(const char *text);
int ptc_result_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const char *mode,
    bool dry_run,
    const PtcResultState *state,
    int64_t completed_at);
int ptc_result_preview_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const PtcResultState *state,
    const PtcOfflineCodePreview *preview,
    int64_t completed_at);
int ptc_result_issued_codes_ok_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const PtcResultState *state,
    const PtcIssuedOfflineCodes *issued,
    int64_t completed_at);
int ptc_result_error_json(
    char *out,
    size_t out_size,
    const char *request_id,
    const char *request_type,
    const char *mode,
    bool dry_run,
    PtcErrorCode error,
    const PtcResultState *state,
    int64_t completed_at);

#endif
