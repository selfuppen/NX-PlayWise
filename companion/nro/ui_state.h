#ifndef PTC_COMPANION_UI_STATE_H
#define PTC_COMPANION_UI_STATE_H

#include "ui_model.h"
#include "../policy_status.h"

void ptc_ui_project_policy_status(const PtcUiModel *model, int64_t now,
    int local_day_index, int second_of_day, PtcPolicyStatus *out);

typedef struct {
    bool fresh, usage_available;
    int usage_progress_percent;
    char quota[96], usage[128], buffer[160], eye[160];
    PtcUiTextId eye_badge;
    PtcPolicyDisplayState eye_state;
    PtcPolicyStatus policies;
} PtcUiHomeDetailsStatus;

void ptc_ui_project_home_details_status(const PtcUiModel *model, int64_t now,
    uint16_t local_day_index, int second_of_day, PtcUiHomeDetailsStatus *out);

#include "ui_input_state.h"

void ptc_ui_open_support_guide(PtcUiModel *model);
void ptc_ui_support_guide_change_page(PtcUiModel *model, int direction);

int ptc_ui_holiday_calendar_nearest_page(const PtcUiModel *model, int *distance);

typedef enum {
    PTC_UI_PLAN_IMPACT_CURRENT = 0,
    PTC_UI_PLAN_IMPACT_CHANGES_TODAY,
    PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE,
    PTC_UI_PLAN_IMPACT_UNKNOWN,
    PTC_UI_PLAN_IMPACT_EXHAUSTED
} PtcUiPlanImpactState;

typedef struct {
    PtcUiPlanImpactState state;
    PtcEffectiveRule before;
    PtcEffectiveRule after;
    bool quota_changes_today;
    bool source_changes_today;
    bool remaining_available;
    int remaining_minutes;
} PtcUiPlanImpactProjection;

typedef enum {
    PTC_UI_BEDTIME_IMPACT_NONE = 0,
    PTC_UI_BEDTIME_IMPACT_SKIPPED,
    PTC_UI_BEDTIME_IMPACT_RESTRICT,
    PTC_UI_BEDTIME_IMPACT_UNKNOWN
} PtcUiBedtimeImpact;

typedef struct {
    PtcUiOperation operation;
    bool hold_required;
    int remaining_minutes;
    int played_minutes;
    int unrestricted_today;
    bool remaining_available;
    bool played_available;
    uint16_t day_index;
    bool today_override_present;
    PtcDayRule today_override_rule;
    char rule_source[32];
} PtcUiQuotaRecheckSnapshot;

typedef enum {
    PTC_UI_QUOTA_RECHECK_BLOCK = 0,
    PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN,
    PTC_UI_QUOTA_RECHECK_SUBMIT
} PtcUiQuotaRecheckDecision;

int ptc_ui_parent_action_count(PtcUiParentPage page);
bool ptc_ui_eye_care_dirty(const PtcUiModel *model);
const char *ptc_ui_eye_care_plan_badge_label(const PtcUiModel *model);
const char *ptc_ui_settings_status_label(const PtcUiModel *model);
PtcUiActionState ptc_ui_settings_support_state(const PtcUiModel *model);
void ptc_ui_format_custom_shortcut_hint(
    const char *shortcut_label,
    char *out,
    size_t out_size);
PtcUiBedtimeImpact ptc_ui_bedtime_save_impact(const PtcUiModel *model,
    uint16_t minute_of_day, int64_t now);
bool ptc_ui_bedtime_skip_matches_policy(const PtcUiModel *model,
    const PtcBedtimePolicy *policy);
void ptc_ui_format_bedtime_quota_notice(const PtcUiModel *model, int64_t now,
    char *out, size_t out_size);
bool ptc_ui_bedtime_section_dirty(const PtcUiModel *model, PtcUiBedtimeSection section);
PtcBedtimePolicy ptc_ui_bedtime_section_policy(const PtcUiModel *model,
    PtcUiBedtimeSection section);
void ptc_ui_bedtime_discard_section(PtcUiModel *model, PtcUiBedtimeSection section);
int ptc_ui_migrate_setup_step(int step, int wizard_version);
const char *ptc_ui_setup_option_key(int index);
PtcUiTextId ptc_ui_setup_option_title(int index);
unsigned ptc_ui_setup_option_revision(int index);
int ptc_ui_setup_next_option(const PtcUiModel *model);
void ptc_ui_setup_sync(PtcUiModel *model);
void ptc_ui_clear_pairing_qr(PtcUiModel *model);
void ptc_ui_return_from_parent(PtcUiModel *model);
void ptc_ui_setup_record_issue(PtcUiModel *model, PtcUiSetupIssueKind kind, int code);
bool ptc_ui_setup_has_issues(const PtcUiModel *model);
bool ptc_ui_setup_message_visible(const PtcUiModel *model);
bool ptc_ui_setup_reference_matches(const PtcUiModel *model);
bool ptc_ui_parent_read_only_action(const PtcUiModel *model, int index);
bool ptc_ui_setup_diagnostic_json(const PtcUiModel *model, char *out, size_t size);
PtcEffectiveRule ptc_ui_rule_after_today_restore(const PtcUiModel *model);
void ptc_ui_build_day_decision(const PtcUiModel *model, PtcUiPlanKind kind, uint16_t day_index, int64_t now,
                                PtcUiTodayDecision *decision);
void ptc_ui_build_today_decision(const PtcUiModel *model, PtcUiPlanKind kind, int64_t now,
                                 PtcUiTodayDecision *decision);
const char *ptc_ui_decision_state_label(PtcUiDecisionState state);
void ptc_ui_format_today_adjustment_status(const PtcUiModel *model, int64_t now,
                                           char *badge, size_t badge_size,
                                           char *detail, size_t detail_size);
void ptc_ui_format_restore_today_basis(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_weekly_save_result(const PtcUiModel *model, char *message, size_t message_size,
                                      char *detail, size_t detail_size);
void ptc_ui_format_holiday_save_result(const PtcUiModel *model, char *message, size_t message_size,
                                       char *detail, size_t detail_size);
int ptc_ui_weekday_for_display_slot(int slot);
void ptc_ui_change_parent_page(PtcUiModel *model, int direction);
void ptc_ui_move_parent_selection(PtcUiModel *model, int horizontal, int vertical);
bool ptc_ui_open_today_settings(PtcUiModel *model, int index);
bool ptc_ui_return_today_settings(PtcUiModel *model);
uint16_t ptc_ui_today_limit_start_value(const PtcUiModel *model, uint16_t fallback);
int ptc_ui_preview_remaining_minutes(const PtcUiModel *model);
int ptc_ui_preview_added_remaining_minutes(const PtcUiModel *model, uint16_t minutes);
typedef enum {
    PTC_UI_CHILD_FORECAST_UNKNOWN = 0,
    PTC_UI_CHILD_FORECAST_CONFIRMED,
    PTC_UI_CHILD_FORECAST_WEEKLY
} PtcUiChildForecastSource;
PtcUiChildForecastSource ptc_ui_child_forecast_source(const PtcUiModel *model, int offset, int64_t now);
void ptc_ui_move_child_forecast_focus(PtcUiModel *model, int direction, int64_t now);
bool ptc_ui_move_child_focus(PtcUiModel *model, int horizontal, int vertical, int64_t now);
int ptc_ui_preview_effective_add_minutes(const PtcUiModel *model);
void ptc_ui_mark_status_updated(PtcUiModel *model, int64_t now);
int64_t ptc_ui_status_age_seconds(const PtcUiModel *model, int64_t now);
bool ptc_ui_status_is_fresh(const PtcUiModel *model, int64_t now);
bool ptc_ui_status_refresh_failed(const PtcUiModel *model);
bool ptc_ui_status_needs_refresh(const PtcUiModel *model, int64_t now);
const char *ptc_ui_today_action_unavailable_reason(const PtcUiModel *model,
    int index, int64_t now);
void ptc_ui_format_eye_care_cycle(const PtcUiModel *model, int64_t now,
    char *out, size_t out_size);
void ptc_ui_project_today(const PtcUiModel *model, int64_t now,
    uint16_t local_day_index, int second_of_day, PtcUiTodayProjection *out);
typedef struct {
    bool fresh, available, blocked, total_known, total_unlimited;
    int total_remaining;
    unsigned reasons;
    PtcPolicyDisplayState state;
    char title[160], value[64], hint[192], balance[64];
} PtcUiOverview;
void ptc_ui_project_overview(const PtcUiModel *model, int64_t now,
    uint16_t day, int second, PtcUiOverview *out);
PtcScheduleWindow ptc_ui_today_school_action(const PtcUiModel *model, bool *clear);
void ptc_ui_quota_recheck_snapshot(const PtcUiModel *model,
    PtcUiQuotaRecheckSnapshot *out);
PtcUiQuotaRecheckDecision ptc_ui_quota_recheck_decide(
    const PtcUiQuotaRecheckSnapshot *before, const PtcUiModel *after,
    bool refresh_succeeded, bool manual, int64_t now, bool *hold_required);
bool ptc_ui_parent_status_alert_visible(const PtcUiModel *model);
bool ptc_ui_operation_feedback_visible(const PtcUiModel *model);
const char *ptc_ui_runtime_notice_summary(const PtcUiModel *model);
void ptc_ui_project_notice(const PtcUiModel *model, PtcUiNoticeProjection *out);
void ptc_ui_project_time_status(
    const PtcUiModel *model,
    int64_t now,
    PtcUiTimeProjection *out);
void ptc_ui_format_status_age(const PtcUiModel *model, int64_t now, char *out, size_t out_size);
void ptc_ui_format_usage_history(const PtcUiModel *model, bool direct, char *out, size_t out_size);
void ptc_ui_match_redemption_result(PtcUiModel *model);
const char *ptc_ui_code_failure_guidance(int error_code);
void ptc_ui_format_code(const char *code, char *out, size_t out_size);
void ptc_ui_format_today_mode(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_quota_remaining(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_home_remaining(const PtcUiModel *model, int64_t now, char *out, size_t out_size);
bool ptc_ui_home_remaining_minutes(const PtcUiModel *model, int64_t now, int *minutes);
void ptc_ui_format_home_total(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_home_total_value(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_timer_status(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_console_date(const PtcUiModel *model, char *out, size_t out_size);
void ptc_ui_format_parent_status_summary(
    const PtcUiModel *model,
    int64_t now,
    char *out,
    size_t out_size);
void ptc_ui_format_holiday_priority_summary(const PtcUiModel *model, char *out, size_t out_size);
PtcRuleMode ptc_ui_next_rule_mode(PtcRuleMode mode);
bool ptc_ui_day_rule_effectively_changed(PtcDayRule before, PtcDayRule after);
bool ptc_ui_weekly_today_changed(const PtcUiModel *model);
bool ptc_ui_limit_minutes_would_restrict(const PtcUiModel *model, uint16_t minutes);
bool ptc_ui_today_limit_requires_hold(const PtcUiModel *model, uint16_t minutes);
void ptc_ui_format_today_limit_confirmation(
    const PtcUiModel *model,
    char *risk,
    size_t risk_size,
    char *recovery,
    size_t recovery_size);
bool ptc_ui_day_rule_would_restrict(const PtcUiModel *model, PtcDayRule rule);
bool ptc_ui_plan_save_requires_hold(const PtcUiModel *model, PtcUiPlanKind kind, int64_t now);
void ptc_ui_project_plan_impact(const PtcUiModel *model, PtcUiPlanKind kind,
                                bool dirty, int64_t now, PtcUiPlanImpactProjection *out);
bool ptc_ui_setup_takeover_complete(const PtcUiModel *model);
bool ptc_ui_setup_activating_grace(const PtcUiModel *model);
bool ptc_ui_runtime_fingerprint_reconfirmation_needed(const PtcUiModel *model);
bool ptc_ui_upgrade_flow_busy(const PtcUiModel *model);
bool ptc_ui_upgrade_flow_blocks_input(const PtcUiModel *model);
bool ptc_ui_online_update_blocks_input(const PtcUiModel *model);
bool ptc_ui_busy_modal_blocks_input(const PtcUiModel *model);
int ptc_ui_update_primary_action(const PtcUiModel *model);
void ptc_ui_upgrade_flow_open(PtcUiModel *model, PtcUiUpgradeFlowStage stage,
                              bool from_hot_reload, bool reconfirm_context, const char *detail);
void ptc_ui_upgrade_flow_close(PtcUiModel *model);
bool ptc_ui_error_is_grant_code(const PtcUiModel *model);
void ptc_ui_weekly_leave_move(PtcUiModel *model, int direction);
void ptc_ui_move_weekly_focus(PtcUiModel *model, int horizontal, int vertical);
bool ptc_ui_apply_weekly_bulk(PtcUiModel *model, bool weekend);
void ptc_ui_weekly_bulk_stats(const PtcUiModel *model, bool weekend, PtcUiWeeklyBulkStats *stats);
void ptc_ui_move_overlay_selection(PtcUiModel *model, int horizontal, int vertical);
int ptc_ui_grant_estimate_remaining(const PtcUiModel *model, uint16_t grant_minutes, bool *capped);
int64_t ptc_ui_setup_grace_remaining(const PtcUiModel *model, int64_t now);
bool ptc_ui_cancel_overlay(PtcUiModel *model);
void ptc_ui_open_setup_pctl_help(PtcUiModel *model);
bool ptc_ui_scheduled_dirty(const PtcUiModel *model);
void ptc_ui_discard_scheduled(PtcUiModel *model);
void ptc_ui_reconcile_scheduled_result(PtcUiModel *model, const PtcScheduledOverride *draft, bool preserve);
void ptc_ui_build_plan_rules(const PtcUiModel *model, PtcUiPlanKind kind, PtcRules *rules);
PtcEffectiveRule ptc_ui_plan_rule(const PtcUiModel *model, PtcUiPlanKind kind);
const char *ptc_ui_effective_rule_label(PtcRuleSource source);
void ptc_ui_format_plan_impact(const PtcUiModel *model, PtcUiPlanKind kind,
                             int64_t now, char *out, size_t out_size);
int ptc_ui_support_recommended_action(const PtcUiModel *model);
bool ptc_ui_support_can_load_backend(const PtcUiModel *model);
bool ptc_ui_support_layout_mismatch(const PtcUiModel *model);
const char *ptc_ui_support_problem(const PtcUiModel *model);
PtcUiOperation ptc_ui_take_confirmed_operation(PtcUiModel *model);
bool ptc_ui_apply_result_json(PtcUiModel *model, const char *text);
bool ptc_ui_apply_redemption_history_text(PtcUiModel *model, const char *text);
bool ptc_ui_apply_activity_history_text(PtcUiModel *model, const char *text);
bool ptc_ui_apply_usage_history_text(PtcUiModel *model, uint16_t today_day_index,
    const char *summary_archive, const char *summary_current,
    const char *timeline_archive, const char *timeline_current);
void ptc_ui_select_usage_day(PtcUiModel *model, int offset);
void ptc_ui_step_usage_day(PtcUiModel *model, int delta);
void ptc_ui_toggle_usage_range(PtcUiModel *model);
int ptc_ui_usage_timeline_default_slot(const PtcUiModel *model);
void ptc_ui_step_usage_timeline_slot(PtcUiModel *model, int delta);
int ptc_ui_redemption_history_page_count(const PtcUiModel *model);
int ptc_ui_redemption_visible_count(const PtcUiModel *model);
int ptc_ui_redemption_record_index_for_row(const PtcUiModel *model, int row);
bool ptc_ui_redemption_step_detail(PtcUiModel *model, int delta);
void ptc_ui_redemption_detail_position(const PtcUiModel *model, int *out_pos, int *out_total);
void ptc_ui_change_redemption_history_page(PtcUiModel *model, int direction);
int ptc_ui_activity_history_page_count(const PtcUiModel *model);
int ptc_ui_activity_visible_count(const PtcUiModel *model);
int ptc_ui_activity_record_index_for_row(const PtcUiModel *model, int row);
bool ptc_ui_activity_step_detail(PtcUiModel *model, int delta);
void ptc_ui_activity_detail_position(const PtcUiModel *model, int *out_pos, int *out_total);
void ptc_ui_change_activity_history_page(PtcUiModel *model, int direction);
bool ptc_ui_activity_matches_filter(const PtcActivityHistoryRecord *record, int filter);
int ptc_ui_activity_filtered_count(const PtcUiModel *model);
void ptc_ui_set_execution(PtcUiModel *model, const char *command_name, const char *transport_label);

PtcUiActionState ptc_ui_safety_action_available(const PtcUiModel *model, int index);
bool ptc_ui_safety_action_visible(const PtcUiModel *model, int index);
const char *ptc_ui_safety_action_hint(const PtcUiModel *model, int index);

bool ptc_ui_dock_dirty(const PtcUiModel *model);
void ptc_ui_project_dock_policy(const PtcUiModel *model, const PtcDockPolicy *policy,
    int64_t now, PtcUiDockPreview *out);
void ptc_ui_format_dock_usage(const PtcUiModel *model, int64_t now, char *out, size_t out_size);
void ptc_ui_format_dock_preview(const PtcUiModel *model, int64_t now, char *out, size_t out_size);
bool ptc_ui_dock_save_requires_hold(const PtcUiModel *model, int64_t now);

void ptc_ui_move_bedtime_focus(PtcUiModel *model, int horizontal, int vertical);
void ptc_ui_home_details_scroll(PtcUiModel *model, int pixels);
void ptc_ui_home_details_move(PtcUiModel *model, int direction);
void ptc_ui_home_details_activate(PtcUiModel *model, int index);
void ptc_ui_home_details_back(PtcUiModel *model);
PtcUiOperation ptc_ui_today_operation(int index);
bool ptc_ui_open_home_details_page(PtcUiModel *model, int page);
bool ptc_ui_open_home_details(PtcUiModel *model);
bool ptc_ui_open_notice_details(PtcUiModel *model);
bool ptc_ui_home_notice_expanded(const PtcUiModel *model);

bool ptc_ui_open_calendar_manager(PtcUiModel *model);
int ptc_ui_calendar_list_page_size(int tab);
int ptc_ui_calendar_pages(const PtcUiModel *model);
int ptc_ui_calendar_row_index(const PtcUiModel *model, int row);
bool ptc_ui_calendar_select_index(PtcUiModel *model, int index);
void ptc_ui_calendar_move_sources_focus(PtcUiModel *model, int horizontal, int vertical);
bool ptc_ui_calendar_action_enabled(const PtcUiModel *model, PtcUiCalendarAction action, int64_t now);
const char *ptc_ui_calendar_region_name(const PtcUiModel *model);
int ptc_ui_school_focus_target(const PtcUiModel *model, int horizontal, int vertical);
bool ptc_ui_update_action_enabled(const PtcUiModel *model, int action);
bool ptc_ui_update_can_resume_backup(const PtcUiModel *model);
bool ptc_ui_update_badge_visible(const PtcUiModel *model);
bool ptc_ui_update_checking_hint_visible(const PtcUiModel *model);
static inline bool ptc_ui_pairing_qr_visible(const PtcUiModel *model)
{
    return model != NULL && model->qr_code[0] > 0;
}
#endif
