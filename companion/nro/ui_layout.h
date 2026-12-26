#ifndef PTC_COMPANION_UI_LAYOUT_H
#define PTC_COMPANION_UI_LAYOUT_H

#include "ui_model.h"

typedef struct {
    int x;
    int y;
    int w;
    int h;
} PtcUiRect;

typedef enum {
    PTC_UI_HIT_NONE = 0,
    PTC_UI_HIT_CHILD_SUBMIT_CODE,
    PTC_UI_HIT_CHILD_REFRESH,
    PTC_UI_HIT_CHILD_BUFFER,
    PTC_UI_HIT_CHILD_PARENT,
    PTC_UI_HIT_CHILD_EXIT,
    PTC_UI_HIT_CHILD_FORECAST,
    PTC_UI_HIT_ERROR_RETRY,
    PTC_UI_HIT_ERROR_BACK,
    PTC_UI_HIT_SETUP_LANGUAGE,
    PTC_UI_HIT_SETUP_TIME_HELP,
    PTC_UI_HIT_SETUP_MORE,
    PTC_UI_HIT_SETUP_SHORTCUT,
    PTC_UI_HIT_SETUP_SKIP,
    PTC_UI_HIT_SETUP_PRIMARY,
    PTC_UI_HIT_SETUP_BACK,
    PTC_UI_HIT_SETUP_PIN,
    PTC_UI_HIT_SETUP_THEME_OPTION,
    PTC_UI_HIT_SETUP_EYE_CARE,
    PTC_UI_HIT_SETUP_BEDTIME,
    PTC_UI_HIT_SETUP_NOTIFICATIONS,
    PTC_UI_HIT_SETUP_LAN_REMOTE,
    PTC_UI_HIT_PARENT_PREV_PAGE,
    PTC_UI_HIT_PARENT_NEXT_PAGE,
    PTC_UI_HIT_PARENT_REFRESH,
    PTC_UI_HIT_PARENT_STATUS,
    PTC_UI_HIT_PARENT_BACK,
    PTC_UI_HIT_PARENT_TAB,
    PTC_UI_HIT_PARENT_CARD,
    PTC_UI_HIT_OVERLAY_CONFIRM,
    PTC_UI_HIT_NOTIFICATION_OPTION,
    PTC_UI_HIT_NOTIFICATION_PREVIEW,
    PTC_UI_HIT_NOTIFICATION_PRELOAD,
    PTC_UI_HIT_OVERLAY_CANCEL,
    PTC_UI_HIT_MINUTES_DEC,
    PTC_UI_HIT_MINUTES_INC,
    PTC_UI_HIT_MINUTES_DEC_LARGE,
    PTC_UI_HIT_MINUTES_INC_LARGE,
    PTC_UI_HIT_MINUTES_VALUE,
    PTC_UI_HIT_WEEKLY_DAY,
    PTC_UI_HIT_WEEKLY_MODE,
    PTC_UI_HIT_HOLIDAY_ENABLE,
    PTC_UI_HIT_HOLIDAY_MODE,
    PTC_UI_HIT_HOLIDAY_MINUTES,
    PTC_UI_HIT_HOLIDAY_CALENDAR,
    PTC_UI_HIT_CALENDAR_MANAGER,
    PTC_UI_HIT_CALENDAR_MANAGER_TAB,
    PTC_UI_HIT_CALENDAR_MANAGER_ROW,
    PTC_UI_HIT_CALENDAR_MANAGER_NAV,
    PTC_UI_HIT_HOLIDAY_PAGE_ACTION,
    PTC_UI_HIT_WEEKLY_MIN_UP,
    PTC_UI_HIT_WEEKLY_MIN_DOWN,
    PTC_UI_HIT_WEEKLY_MIN_DEC,
    PTC_UI_HIT_WEEKLY_MIN_INC,
    PTC_UI_HIT_WEEKLY_MIN_INPUT,
    PTC_UI_HIT_NUMPAD_KEY,
    PTC_UI_HIT_NUMPAD_QUICK,
    PTC_UI_HIT_DURATION_FIELD,
    PTC_UI_HIT_TODAY_MODE,
    PTC_UI_HIT_QUOTA_REFRESH,
    PTC_UI_HIT_TODAY_LIMIT_REFRESH,
    PTC_UI_HIT_WEEKLY_SAVE,
    PTC_UI_HIT_WEEKLY_DISCARD,
    PTC_UI_HIT_WEEKLY_BULK,
    PTC_UI_HIT_WEEKLY_BULK_TARGET,
    PTC_UI_HIT_ALBUM_ACTION,
    PTC_UI_HIT_ALBUM_REFRESH,
    PTC_UI_HIT_OVERLAY_DISCARD,
    PTC_UI_HIT_SUPPORT_EVENT,
    PTC_UI_HIT_CREDENTIAL_INPUT,
    PTC_UI_HIT_CREDENTIAL_RANDOM,
    PTC_UI_HIT_CREDENTIAL_REVEAL,
    PTC_UI_HIT_CREDENTIAL_SAVE,
    PTC_UI_HIT_CREDENTIAL_DEMO,
    PTC_UI_HIT_GRANT_MANAGER_CARD,
    PTC_UI_HIT_GRANT_GENERATE,
    PTC_UI_HIT_SHORTCUT_OPTION,
    PTC_UI_HIT_SHORTCUT_DISABLE,
    PTC_UI_HIT_SHORTCUT_HINT,
    PTC_UI_HIT_GRANT_ADJUST,
    PTC_UI_HIT_THEME_OPTION,
    PTC_UI_HIT_LANGUAGE_OPTION,
    PTC_UI_HIT_QR_EXPORT,
    PTC_UI_HIT_PIN_KEY,
    PTC_UI_HIT_PIN_BACKSPACE,
    PTC_UI_HIT_PIN_CONFIRM,
    PTC_UI_HIT_PIN_CANCEL,
    PTC_UI_HIT_PIN_KEYBOARD,
    PTC_UI_HIT_HISTORY_PREV,
    PTC_UI_HIT_HISTORY_NEXT,
    PTC_UI_HIT_SCHEDULED_FIELD,
    PTC_UI_HIT_SCHEDULED_QUICK,
    PTC_UI_HIT_AUTONOMY_OPTION,
    PTC_UI_HIT_EYE_CARE_FIELD,
    PTC_UI_HIT_QUICK_ADD_OPTION,
    PTC_UI_HIT_BEDTIME_SECTION,
    PTC_UI_HIT_BEDTIME_FIELD,
    PTC_UI_HIT_BEDTIME_MASTER_SWITCH,
    PTC_UI_HIT_BEDTIME_MANAGE,
    PTC_UI_HIT_BEDTIME_OVERLAY_FIELD,
    PTC_UI_HIT_BEDTIME_PRESET,
    PTC_UI_HIT_EYE_CARE_PAGE_MASTER,
    PTC_UI_HIT_EYE_CARE_PAGE_PLAY_PRESET,
    PTC_UI_HIT_EYE_CARE_PAGE_PLAY_DEC,
    PTC_UI_HIT_EYE_CARE_PAGE_PLAY_VAL,
    PTC_UI_HIT_EYE_CARE_PAGE_PLAY_INC,
    PTC_UI_HIT_EYE_CARE_PAGE_REST_PRESET,
    PTC_UI_HIT_EYE_CARE_PAGE_REST_DEC,
    PTC_UI_HIT_EYE_CARE_PAGE_REST_VAL,
    PTC_UI_HIT_EYE_CARE_PAGE_REST_INC,
    PTC_UI_HIT_EYE_CARE_PAGE_SAVE,
    PTC_UI_HIT_EYE_CARE_PAGE_SKIP,
    PTC_UI_HIT_EYE_CARE_PAGE_RULES,
    PTC_UI_HIT_EYE_CARE_PAGE_DISCARD,
    PTC_UI_HIT_HOME_DETAILS,
    PTC_UI_HIT_HOME_DETAILS_ACTION,
    PTC_UI_HIT_HOME_RULES,
    PTC_UI_HIT_NOTICE_DETAILS,
    PTC_UI_HIT_FORECAST_DAY,
    PTC_UI_HIT_SETUP_PCTL_HELP,
    PTC_UI_HIT_SUPPORT_GUIDE,
    PTC_UI_HIT_CONFIG_BACKUP_FIELD,
    PTC_UI_HIT_UPDATE_ACTION,
    PTC_UI_HIT_DOCK_FIELD,
    PTC_UI_HIT_DOCK_PRESET,
    PTC_UI_HIT_DOCK_STEP,
    PTC_UI_HIT_DOCK_VALUE,
    PTC_UI_HIT_DAY_DECISION_REFRESH,
    PTC_UI_HIT_DAY_DECISION_PREV,
    PTC_UI_HIT_DAY_DECISION_NEXT,
    PTC_UI_HIT_LANGUAGE_SWITCH,
    PTC_UI_HIT_UPDATE_BADGE,
    PTC_UI_HIT_GRANT_HUB_MODE,
    PTC_UI_HIT_GRANT_PRESET,
    PTC_UI_HIT_TODAY_QUOTA_PRESET,
    PTC_UI_HIT_SUPPORT_GUIDE_STEP,
    PTC_UI_HIT_ACTIVITY_FILTER,
    PTC_UI_HIT_ACTIVITY_TAB,
    PTC_UI_HIT_USAGE_RANGE,
    PTC_UI_HIT_USAGE_DAY,
    PTC_UI_HIT_SHORTCUT_PREFIX,
    PTC_UI_HIT_SOFTWARE_INFO_QR_TAB,
    PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE,
    PTC_UI_HIT_SOFTWARE_INFO_AUTO_CHECK,
    PTC_UI_HIT_SETUP_PCTL_STEP,
    PTC_UI_HIT_VERSION_UPDATE_TAB,
    PTC_UI_HIT_UPDATE_TRACK_OPTION,
    PTC_UI_HIT_UPDATE_CHECK_REFRESH,
    PTC_UI_HIT_GRANT_AUX,
    PTC_UI_HIT_QR_REVEAL,
    PTC_UI_HIT_GRANT_OFFLINE_SOURCE,
    PTC_UI_HIT_WEEKLY_MODE_SEG,
    PTC_UI_HIT_WEEKLY_STEP,
    PTC_UI_HIT_WEEKLY_PRESET,
    PTC_UI_HIT_UPDATE_REPO_QR_OPEN,
    PTC_UI_HIT_UPDATE_REPO_QR_CLOSE,
    PTC_UI_HIT_LAN_REMOTE_ACTION,
    PTC_UI_HIT_PASSCODE_ACTION,
    PTC_UI_HIT_PASSCODE_ROW,
    PTC_UI_HIT_PASSCODE_EDITOR_FIELD,
    PTC_UI_HIT_PASSCODE_EDITOR_PRESET,
    PTC_UI_HIT_PASSCODE_EDITOR_PERIOD,
    PTC_UI_HIT_PASSCODE_EDITOR_DAY_FILTER,
    PTC_UI_HIT_PASSCODE_EDITOR_MINUTE,
    PTC_UI_HIT_GRANT_TYPE_TAB,
    PTC_UI_HIT_GRANT_LOCAL_DATE,
    PTC_UI_HIT_NUMPAD_MODE_TOGGLE,
    PTC_UI_HIT_USAGE_TIMELINE_SLOT,
    PTC_UI_HIT_ACTIVITY_ROW,
    PTC_UI_HIT_REDEMPTION_ROW,
    PTC_UI_HIT_HISTORY_DETAIL_PREV,
    PTC_UI_HIT_HISTORY_DETAIL_NEXT,
    PTC_UI_HIT_HISTORY_DETAIL_CLOSE
} PtcUiHitKind;

typedef struct {
    PtcUiHitKind kind;
    int index;
} PtcUiHit;

/* Shared control geometry (single source of truth for drawing and touch). */
PtcUiRect ptc_ui_child_submit_rect(void);
PtcUiRect ptc_ui_child_refresh_rect(void);
PtcUiRect ptc_ui_child_buffer_rect(void);
PtcUiRect ptc_ui_child_status_rect(void);
PtcUiRect ptc_ui_child_footer_rect(int index);
PtcUiRect ptc_ui_error_retry_rect(void);
PtcUiRect ptc_ui_error_back_rect(void);
PtcUiRect ptc_ui_setup_language_rect(int index);
PtcUiRect ptc_ui_setup_time_help_rect(void);
PtcUiRect ptc_ui_setup_pctl_help_rect(void);
PtcUiRect ptc_ui_setup_more_rect(void);
PtcUiRect ptc_ui_setup_notifications_rect(void);
PtcUiRect ptc_ui_setup_lan_remote_rect(void);
PtcUiRect ptc_ui_setup_shortcut_rect(void);
PtcUiRect ptc_ui_setup_skip_rect(void);
PtcUiRect ptc_ui_setup_review_rect(int index);
PtcUiRect ptc_ui_setup_primary_rect(void);
PtcUiRect ptc_ui_setup_back_rect(void);
PtcUiRect ptc_ui_setup_pin_rect(void);
PtcUiRect ptc_ui_setup_theme_rect(int index);
PtcUiRect ptc_ui_setup_eye_care_rect(void);
PtcUiRect ptc_ui_setup_bedtime_rect(void);
PtcUiRect ptc_ui_notice_rect(void);
PtcUiRect ptc_ui_notice_rect_for_model(const PtcUiModel *model);
PtcUiRect ptc_ui_notice_details_rect_for_model(const PtcUiModel *model);
PtcUiRect ptc_ui_parent_status_footer_rect(const PtcUiModel *model);
bool ptc_ui_parent_footer_shortcuts(const PtcUiModel *model);
bool ptc_ui_parent_footer_feedback(const PtcUiModel *model);
bool ptc_ui_parent_footer_status_visible(const PtcUiModel *model);
enum {
    PTC_UI_PARENT_FOOTER_REFRESH, PTC_UI_PARENT_FOOTER_STATUS,
    PTC_UI_PARENT_FOOTER_DETAILS, PTC_UI_PARENT_FOOTER_RULES
};
PtcUiRect ptc_ui_notice_details_rect(void);
PtcUiRect ptc_ui_notice_status_icon_rect(int y);
PtcUiRect ptc_ui_notice_command_text_rect(int y, int height);
PtcUiRect ptc_ui_time_status_bar_rect(void);
PtcUiRect ptc_ui_time_status_bar_for_model(const PtcUiModel *model);
bool ptc_ui_time_status_compact(const PtcUiModel *model);
PtcUiRect ptc_ui_header_language_rect(void);
bool ptc_ui_header_language_visible(const PtcUiModel *model);
PtcUiRect ptc_ui_parent_footer_details_rect(void);
PtcUiRect ptc_ui_parent_footer_rules_rect(void);
PtcUiRect ptc_ui_parent_footer_rect(int index);
PtcUiRect ptc_ui_parent_subpage_footer_rect(int index);
PtcUiRect ptc_ui_parent_tab_track_rect(void);
PtcUiRect ptc_ui_parent_shoulder_key_rect(int key);
PtcUiRect ptc_ui_parent_shoulder_hit_rect(int key);
PtcUiRect ptc_ui_parent_tab_rect(int index);
PtcUiRect ptc_ui_parent_card_rect(int index);
PtcUiRect ptc_ui_settings_card_rect(int index);
PtcUiRect ptc_ui_settings_language_rect(void);
PtcUiRect ptc_ui_settings_lan_rect(void);
PtcUiRect ptc_ui_lan_remote_action_rect(int index);
PtcUiRect ptc_ui_lan_remote_warning_rect(void);
PtcUiRect ptc_ui_lan_remote_summary_rect(void);
PtcUiRect ptc_ui_lan_remote_pairing_rect(void);
PtcUiRect ptc_ui_lan_remote_qr_rect(void);
PtcUiRect ptc_ui_settings_help_cta_rect(void);
PtcUiRect ptc_ui_notification_option_rect(int index);
PtcUiRect ptc_ui_notification_preview_group_rect(void);
PtcUiRect ptc_ui_notification_preview_rect(void);
PtcUiRect ptc_ui_notification_preview_card_rect(int index);
PtcUiRect ptc_ui_notification_preview_screen_rect(int index);
PtcUiRect ptc_ui_notification_preview_tab_rect(int index);
PtcUiRect ptc_ui_notification_preload_rect(void);
PtcUiRect ptc_ui_notification_info_rect(int index); /* 0 detail desc, 1 brief desc, 2 receipt */
PtcUiRect ptc_ui_notification_verification_rect(void);
PtcUiRect ptc_ui_software_info_qr_tab_rect(int index);
PtcUiRect ptc_ui_software_info_repo_source_rect(int index);
PtcUiRect ptc_ui_software_info_update_banner_rect(void);
PtcUiRect ptc_ui_software_info_auto_check_rect(void);
PtcUiRect ptc_ui_version_update_tab_rect(int index);
PtcUiRect ptc_ui_update_primary_rect(void);
PtcUiRect ptc_ui_update_track_rect(int index);
PtcUiRect ptc_ui_version_about_reload_rect(void);
PtcUiRect ptc_ui_version_about_go_update_rect(void);
PtcUiRect ptc_ui_update_check_footer_rect(void);
PtcUiRect ptc_ui_update_repo_qr_button_rect(void);
PtcUiRect ptc_ui_update_repo_qr_dialog_rect(void);
PtcUiRect ptc_ui_update_repo_qr_source_rect(int index);
PtcUiRect ptc_ui_update_repo_qr_close_rect(void);
PtcUiRect ptc_ui_qr_export_rect(void);
PtcUiRect ptc_ui_qr_reveal_rect(void);
PtcUiRect ptc_ui_grant_offline_qr_card_rect(void);
PtcUiRect ptc_ui_grant_offline_qr_rect(void);
PtcUiRect ptc_ui_grant_offline_source_rect(int index);
int ptc_ui_grant_offline_html_source(const PtcUiModel *model);
const char *ptc_ui_grant_offline_html_url(const PtcUiModel *model);
PtcUiRect ptc_ui_qr_panel_rect(int index);
PtcUiRect ptc_ui_qr_code_rect(void);
PtcUiRect ptc_ui_qr_address_rect(void);
PtcUiRect ptc_ui_qr_warning_rect(void);
PtcUiRect ptc_ui_grant_type_shoulder_key_rect(int index);
PtcUiRect ptc_ui_grant_type_tab_rect(int index);
PtcUiRect ptc_ui_grant_local_date_rect(int index);
PtcUiRect ptc_ui_grant_hub_mode_rect(int index);
PtcUiRect ptc_ui_grant_aux_rect(int index);
PtcUiRect ptc_ui_passcode_workbench_rect(void);
PtcUiRect ptc_ui_passcode_action_rect(int index);
PtcUiRect ptc_ui_passcode_row_rect(int index);
PtcUiRect ptc_ui_passcode_editor_field_rect(int index);
PtcUiRect ptc_ui_passcode_editor_minute_chip_rect(int index);
PtcUiRect ptc_ui_passcode_editor_preset_rect(int index);
PtcUiRect ptc_ui_passcode_editor_period_rect(int index);
PtcUiRect ptc_ui_passcode_editor_day_filter_rect(int index);
PtcUiRect ptc_ui_passcode_editor_delete_rect(void);
PtcUiRect ptc_ui_numpad_mode_toggle_rect(int index);
PtcUiRect ptc_ui_grant_preset_rect(int index);
uint16_t ptc_ui_grant_preset_minutes(int index);
int ptc_ui_grant_hub_active_mode(const PtcUiModel *model);
PtcUiRect ptc_ui_today_quota_preset_rect(int index);
uint16_t ptc_ui_today_quota_preset_minutes(int index);
PtcUiRect ptc_ui_settings_page_back_rect(void);
PtcUiRect ptc_ui_settings_page_primary_rect(void);
PtcUiRect ptc_ui_settings_page_footer_rect(int index);
PtcUiRect ptc_ui_auth_error_guide_rect(void);
PtcUiRect ptc_ui_upgrade_flow_close_rect(void);
PtcUiRect ptc_ui_plan_card_rect(int index);
PtcUiRect ptc_ui_forecast_day_row_rect(int index);
PtcUiRect ptc_ui_today_card_rect(int index);
PtcUiRect ptc_ui_home_summary_rect(bool parent);
PtcUiRect ptc_ui_child_hero_rect(void);
PtcUiRect ptc_ui_child_balance_rect(void);
PtcUiRect ptc_ui_child_guard_rect(int index);
PtcUiRect ptc_ui_child_action_rect(int index);
PtcUiHitKind ptc_ui_child_action_kind(int index);
PtcUiRect ptc_ui_child_forecast_rect(void);
PtcUiRect ptc_ui_child_forecast_day_rect(int offset, int count);
PtcUiRect ptc_ui_home_details_rect(bool parent);
PtcUiRect ptc_ui_home_details_body_rect(void);
PtcUiRect ptc_ui_home_details_guide_rect(void);
/* Today A: status, daily schedule, continuous estimate, balance, guards. */
PtcUiRect ptc_ui_today_details_panel_rect(const PtcUiModel *model, int index);
PtcUiRect ptc_ui_today_details_event_rect(const PtcUiModel *model, int index);
PtcUiRect ptc_ui_rules_independent_tip_rect(const PtcUiModel *model);
PtcUiRect ptc_ui_rules_dialog_rect(void);
PtcUiRect ptc_ui_rules_dialog_close_rect(void);
PtcUiRect ptc_ui_home_details_action_rect(const PtcUiModel *model, int index);
PtcUiRect ptc_ui_home_details_data_rect(const PtcUiModel *model, int index);
PtcUiRect ptc_ui_home_rules_rect(void);
PtcUiRect ptc_ui_today_quota_card_rect(void);
PtcUiRect ptc_ui_day_decision_refresh_rect(void);
PtcUiRect ptc_ui_day_decision_prev_rect(void);
PtcUiRect ptc_ui_day_decision_next_rect(void);
PtcUiRect ptc_ui_advanced_back_rect(void);
PtcUiRect ptc_ui_support_card_rect(int index);
PtcUiRect ptc_ui_holiday_card_rect(int index);
PtcUiRect ptc_ui_holiday_enable_rect(void);
PtcUiRect ptc_ui_holiday_mode_rect(int index);
PtcUiRect ptc_ui_holiday_minutes_rect(int index);
PtcUiRect ptc_ui_holiday_calendar_rect(void);
PtcUiRect ptc_ui_holiday_manage_rect(void);
PtcUiRect ptc_ui_calendar_manager_tab_rect(int index);
PtcUiRect ptc_ui_calendar_manager_track_rect(void);
PtcUiRect ptc_ui_calendar_manager_shoulder_rect(int direction);
PtcUiRect ptc_ui_calendar_manager_back_rect(void);
PtcUiRect ptc_ui_calendar_manager_row_rect(int index);
PtcUiRect ptc_ui_calendar_import_row_rect(int index);
PtcUiRect ptc_ui_calendar_manager_nav_rect(int tab, PtcUiCalendarAction action);
PtcUiRect ptc_ui_holiday_page_action_rect(int index);
PtcUiRect ptc_ui_support_event_rect(int index);
PtcUiRect ptc_ui_support_guide_rect(void);
PtcUiRect ptc_ui_support_guide_nav_rect(int index);
PtcUiRect ptc_ui_support_guide_step_rect(int index);
PtcUiRect ptc_ui_support_guide_refresh_rect(void);
PtcUiRect ptc_ui_shortcut_prefix_rect(int index);
#define PTC_UI_ACTIVITY_FILTER_COUNT 5
PtcUiRect ptc_ui_activity_filter_rect(int index);
PtcUiRect ptc_ui_activity_shoulder_rect(int index);
PtcUiRect ptc_ui_activity_tab_rect(int index);
PtcUiRect ptc_ui_usage_range_rect(int index);
PtcUiRect ptc_ui_usage_day_bar_rect(int range, int index);
PtcUiRect ptc_ui_usage_timeline_slot_rect(int slot);
PtcUiRect ptc_ui_activity_row_rect(int row);
PtcUiRect ptc_ui_redemption_row_rect(int row);
PtcUiRect ptc_ui_history_detail_dialog_rect(void);
PtcUiRect ptc_ui_history_detail_prev_rect(void);
PtcUiRect ptc_ui_history_detail_next_rect(void);
PtcUiRect ptc_ui_history_detail_close_rect(void);
PtcUiRect ptc_ui_redemption_history_prev_rect(void);
PtcUiRect ptc_ui_redemption_history_next_rect(void);
PtcUiRect ptc_ui_scheduled_field_rect(int index);
PtcUiRect ptc_ui_scheduled_quick_rect(int index);
PtcUiRect ptc_ui_scheduled_refresh_rect(void);
PtcUiRect ptc_ui_autonomy_option_rect(int index);
PtcUiRect ptc_ui_eye_care_field_rect(int index);
PtcUiRect ptc_ui_eye_care_page_master_rect(void);
PtcUiRect ptc_ui_eye_care_play_preset_rect(int index);
PtcUiRect ptc_ui_eye_care_play_dec_rect(void);
PtcUiRect ptc_ui_eye_care_play_value_rect(void);
PtcUiRect ptc_ui_eye_care_play_inc_rect(void);
PtcUiRect ptc_ui_eye_care_rest_preset_rect(int index);
PtcUiRect ptc_ui_eye_care_rest_dec_rect(void);
PtcUiRect ptc_ui_eye_care_rest_value_rect(void);
PtcUiRect ptc_ui_eye_care_rest_inc_rect(void);
PtcUiRect ptc_ui_eye_care_page_save_rect(void);
PtcUiRect ptc_ui_eye_care_page_skip_rect(void);
PtcUiRect ptc_ui_eye_care_page_rules_rect(void);
PtcUiRect ptc_ui_eye_care_page_discard_rect(void);
PtcUiRect ptc_ui_dock_preset_rect(int index);
PtcUiRect ptc_ui_dock_step_rect(int index);
PtcUiRect ptc_ui_dock_value_rect(void);
PtcUiRect ptc_ui_today_quick_add_rect(int option);
int ptc_ui_today_quick_add_preview(const PtcUiModel *model, uint16_t minutes, int64_t now);
uint16_t ptc_ui_quick_add_option_minutes(int index);
PtcUiRect ptc_ui_block_primary_track_rect(void);
PtcUiRect ptc_ui_block_shoulder_key_rect(int index);
PtcUiRect ptc_ui_block_primary_tab_rect(int index);
PtcUiRect ptc_ui_bedtime_sub_shoulder_key_rect(int index);
PtcUiRect ptc_ui_bedtime_section_rect(int index);
PtcUiRect ptc_ui_school_field_rect(const PtcUiModel *model, int field);
PtcUiRect ptc_ui_bedtime_field_rect(int section, int index);
bool ptc_ui_school_field_visible(const PtcUiModel *model, int field);
PtcUiRect ptc_ui_bedtime_master_switch_rect(void);
PtcUiRect ptc_ui_bedtime_manage_rect(int index);
PtcUiRect ptc_ui_bedtime_overlay_field_rect(PtcUiOverlay overlay, int index);
PtcUiRect ptc_ui_bedtime_preset_rect(PtcUiOverlay overlay, int index);
PtcUiRect ptc_ui_bedtime_timeline_rect(PtcUiOverlay overlay);
PtcUiRect ptc_ui_bedtime_inline_editor_rect(void);
PtcUiRect ptc_ui_bedtime_inline_timeline_rect(void);
PtcUiRect ptc_ui_dialog_rect(int width, int height);
PtcUiRect ptc_ui_dialog_for(PtcUiOverlay overlay);
PtcUiRect ptc_ui_minutes_value_rect(void);
PtcUiRect ptc_ui_minutes_dec_rect(void);
PtcUiRect ptc_ui_minutes_inc_rect(void);
PtcUiRect ptc_ui_minutes_dec_large_rect(void);
PtcUiRect ptc_ui_minutes_inc_large_rect(void);
PtcUiRect ptc_ui_weekly_day_rect(int index);
PtcUiRect ptc_ui_weekly_day_header_rect(int index);
PtcUiRect ptc_ui_weekly_day_mode_rect(int index);
PtcUiRect ptc_ui_weekly_day_minutes_rect(int index);
PtcUiRect ptc_ui_weekly_bulk_rect(void);
PtcUiRect ptc_ui_weekly_editor_rect(void);
PtcUiRect ptc_ui_weekly_page_minutes_rect(void);
PtcUiRect ptc_ui_weekly_mode_rect(void);
PtcUiRect ptc_ui_weekly_page_mode_rect(void);
PtcUiRect ptc_ui_weekly_page_mode_segment_rect(int index);
PtcUiRect ptc_ui_weekly_step_rect(int index);
PtcUiRect ptc_ui_weekly_preset_rect(int index);
uint16_t ptc_ui_weekly_preset_minutes(int index);
PtcUiRect ptc_ui_weekly_min_up_rect(void);
PtcUiRect ptc_ui_weekly_min_down_rect(void);
PtcUiRect ptc_ui_weekly_min_dec_rect(void);
PtcUiRect ptc_ui_weekly_min_inc_rect(void);
PtcUiRect ptc_ui_weekly_min_input_rect(void);
PtcUiRect ptc_ui_numpad_display_rect(void);
PtcUiRect ptc_ui_numpad_key_rect(int index);
PtcUiRect ptc_ui_numpad_quick_rect(int index);
PtcUiRect ptc_ui_pin_dialog_rect(void);
PtcUiRect ptc_ui_pin_key_rect(int digit);
PtcUiRect ptc_ui_pin_backspace_rect(void);
PtcUiRect ptc_ui_pin_confirm_rect(void);
PtcUiRect ptc_ui_pin_cancel_rect(void);
PtcUiRect ptc_ui_pin_keyboard_rect(void);
PtcUiRect ptc_ui_minute_editor_key_rect(int index);
PtcUiRect ptc_ui_minute_editor_quick_rect(int index);
PtcUiRect ptc_ui_minute_editor_field_rect(PtcUiDurationField field);
PtcUiRect ptc_ui_today_mode_rect(int index);
PtcUiRect ptc_ui_today_limit_refresh_rect(void);
PtcUiRect ptc_ui_quota_refresh_rect(void);
PtcUiRect ptc_ui_minute_editor_summary_rect(void);
PtcUiRect ptc_ui_code_slot_rect(int index);
PtcUiRect ptc_ui_confirm_rect(PtcUiOverlay overlay);
PtcUiRect ptc_ui_cancel_rect(PtcUiOverlay overlay);
PtcUiRect ptc_ui_discard_rect(PtcUiOverlay overlay);
PtcUiRect ptc_ui_weekly_save_rect(void);
PtcUiRect ptc_ui_weekly_discard_rect(void);
PtcUiRect ptc_ui_weekly_bulk_target_rect(int index);
PtcUiRect ptc_ui_album_action_rect(int index);
PtcUiRect ptc_ui_album_refresh_rect(void);
PtcUiRect ptc_ui_theme_option_rect(int index);
PtcUiRect ptc_ui_theme_style_rect(int index);
PtcUiRect ptc_ui_language_option_rect(int index);
PtcUiRect ptc_ui_credential_input_rect(void);
PtcUiRect ptc_ui_credential_random_rect(void);
PtcUiRect ptc_ui_credential_reveal_rect(void);
PtcUiRect ptc_ui_credential_demo_rect(void);
PtcUiRect ptc_ui_grant_manager_card_rect(int index);
PtcUiRect ptc_ui_grant_generate_rect(void);
PtcUiRect ptc_ui_shortcut_option_rect(int index);
PtcUiRect ptc_ui_shortcut_disable_rect(void);
PtcUiRect ptc_ui_shortcut_hint_rect(void);
PtcUiRect ptc_ui_grant_adjust_rect(int index);
bool ptc_ui_rect_contains(PtcUiRect rect, int x, int y);
PtcUiHit ptc_ui_hit_test(const PtcUiModel *model, int x, int y);
void ptc_ui_note_touch(PtcUiRect target);
PtcUiHit ptc_ui_hit_test_at(const PtcUiModel *model, int x, int y, int64_t now);


PtcUiRect ptc_ui_config_backup_shoulder_rect(int index);
PtcUiRect ptc_ui_config_backup_field_rect(int index);
PtcUiRect ptc_ui_update_action_rect(int index);
PtcUiRect ptc_ui_update_backup_rect(int index);
PtcUiRect ptc_ui_update_backup_action_rect(int index);
PtcUiRect ptc_ui_update_notes_rect(void);
PtcUiRect ptc_ui_update_badge_rect(const PtcUiModel *model);
PtcUiRect ptc_ui_setup_pctl_step_rect(int index);
PtcUiRect ptc_ui_dock_field_rect(int index);
PtcUiRect ptc_ui_today_status_rect(int index);
PtcUiRect ptc_ui_config_backup_group_rect(int group);

#endif
