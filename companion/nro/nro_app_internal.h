#ifndef PTC_COMPANION_NRO_APP_INTERNAL_H
#define PTC_COMPANION_NRO_APP_INTERNAL_H

#include <switch.h>
#include "release_manifest.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "../../companion/auth.h"
#include "../../companion/auth_clock.h"
#include "../../companion/album_restriction.h"
#include "../../companion/file_protocol.h"
#include "../../companion/transport_client.h"
#include "../../companion/ui_status_trace.h"
#include "../../companion/input_owner.h"
#include "../../companion/notification_test.h"
#include "../../companion/switch_ipc_client.h"
#include "../../platform/switch/fs_storage.h"
#include "../../platform/calendar_store.h"
#include "../../platform/config_backup.h"
#include "../../platform/install_defaults.h"
#include "../../third_party/cjson/cJSON.h"
#include "../../common/support/support_export.h"
#include "../../common/time/ptc_time.h"
#include "../../common/usage/daily_summary.h"
#include "../../common/usage/usage_timeline.h"
#include "../../common/rules/holiday_calendar.h"
#include "../../common/security/credential_policy.h"
#include "../../common/crypto/sha256.h"
#include "../../common/token/token_v2.h"
#include "../../common/token/passcode.h"
#include "../pin_stick_input.h"
#include "../../common/version.h"
#include "../../third_party/qrcodegen/qrcodegen.h"
#include "ui_graphics.h"
#include "ui_state.h"
#include "ui_layout.h"
#include "../ui_language.h"
#include "ptc_audio.h"
#include "loop_clock.h"
#ifndef PLAYWISE_EDEN
#include "hot_reload.h"
#include "online_update.h"
#endif
#ifdef PLAYWISE_EDEN
#include "eden_runtime.h"
#endif

#define APP_ROOT PLAYWISE_SD_ROOT
#define RULES_PATH APP_ROOT "/rules.json"
#define CONFIG_PATH APP_ROOT "/config.json"
#define CREDENTIALS_PATH APP_ROOT "/credentials.json"
#define ISSUED_NONCES_PATH APP_ROOT "/grant-issued.json"
#define LEDGER_PATH APP_ROOT "/ledger/used_nonces.jsonl"
#define PASSCODES_PATH APP_ROOT "/passcodes.json"
#define PASSCODE_LEDGER_PATH APP_ROOT "/ledger/used_passcodes.jsonl"
#define REDEMPTION_HISTORY_PATH APP_ROOT "/ledger/redemption-history.jsonl"
#define ACTIVITY_HISTORY_PATH APP_ROOT "/activity/history.jsonl"
#define DAILY_SUMMARY_HISTORY_PATH APP_ROOT "/stats/daily-summaries.jsonl"
#define DAILY_SUMMARY_CURRENT_PATH APP_ROOT "/stats/daily-summaries-current.jsonl"
#define DAILY_TIMELINE_HISTORY_PATH APP_ROOT "/stats/daily-timeline.jsonl"
#define DAILY_TIMELINE_CURRENT_PATH APP_ROOT "/stats/daily-timeline-current.jsonl"
#ifndef PLAYWISE_EDEN
#define STANDARD_BOOT_FLAG_PATH "sdmc:/atmosphere/contents/4200000000BD2300/flags/boot2.flag"
#endif
#define RESULT_TEXT_SIZE 8192
#define REQUEST_TIMEOUT_MS 30000
#define INPUT_LOOP_SLEEP_NS 20000000LL
#define INPUT_LOOP_MS 20
#define DRAW_INTERVAL_MS 40
#define DRAW_INTERVAL_FAST_MS 20
#define BACKGROUND_POLL_INTERVAL_MS 100
#define INPUT_SAMPLES_FOR_MS(milliseconds) (((milliseconds) + INPUT_LOOP_MS - 1) / INPUT_LOOP_MS)
#define HIDDEN_HOLD_TICKS INPUT_SAMPLES_FOR_MS(2000)
#define HIDDEN_LEFT_SHOULDER_MASK (HidNpadButton_L | HidNpadButton_ZL)
#define HIDDEN_RIGHT_SHOULDER_MASK (HidNpadButton_R | HidNpadButton_ZR)
#define CUSTOM_SHORTCUT_HOLD_TICKS INPUT_SAMPLES_FOR_MS(400)
#define DANGER_CONFIRM_HOLD_MS 1000
#define PIN_KEYBOARD_HOLD_TICKS INPUT_SAMPLES_FOR_MS(1000)
#define DIRECTION_REPEAT_INITIAL_TICKS INPUT_SAMPLES_FOR_MS(400)
#define DIRECTION_REPEAT_TICKS INPUT_SAMPLES_FOR_MS(100)
#define CUSTOM_SHORTCUT_VALID_MASK (HidNpadButton_X | HidNpadButton_Y | HidNpadButton_Plus | HidNpadButton_Minus | \
    HidNpadButton_L | HidNpadButton_ZL | HidNpadButton_R | HidNpadButton_ZR | \
    HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right)
#define STICK_DEADZONE 16000
#define DIRECTION_BUTTON_MASK (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right)


typedef enum {
    AUTH_RETRY_NONE = 0,
    AUTH_RETRY_ENTER_PARENT,
    AUTH_RETRY_DEFAULT_SETUP_PIN,
    AUTH_RETRY_SETUP_PIN,
    AUTH_RETRY_SAVE_CREDENTIAL,
    AUTH_RETRY_CHANGE_PIN,
    AUTH_RETRY_EDIT_URL,
    AUTH_RETRY_RESET_URL,
    AUTH_RETRY_GENERATE_CODE,
    AUTH_RETRY_SHOW_QR,
    AUTH_RETRY_EXPORT_CONFIG,
    AUTH_RETRY_REVEAL_CREDENTIAL,
    AUTH_RETRY_CLEAR_REDEMPTION_HISTORY,
    AUTH_RETRY_CLEAR_ACTIVITY_HISTORY,
    AUTH_RETRY_SKIP_BEDTIME,
    AUTH_RETRY_CLEAR_BEDTIME_SKIP,
    AUTH_RETRY_SCHOOL_SKIP,
    AUTH_RETRY_SCHOOL_UNSKIP,
    AUTH_RETRY_SKIP_EYE_CARE,
    AUTH_RETRY_WAIVE_DOCK
} AuthRetryAction;

typedef struct {
    PtcCompanionFileClient client;
    PtcCompanionTransportClient transport;
    PtcSwitchIpcClient ipc;
    PtcCompanionAuth auth;
    bool setup_parent_authorized;
    PtcUiModel model;
    uint8_t lan_qr_matrix[PTC_UI_LAN_QR_BUFFER_SIZE];
    PtcCalendarRuntime calendar_runtime;
    PtcImportedCalendarYear *calendar_view_data;
    uint16_t calendar_view_years[PTC_CALENDAR_PUBLISHED_MAX_YEAR - 2020u + 1u];
    int calendar_view_year_count;
    int calendar_view_year_index;
    PtcUiThemePreference theme_preference;
    PtcUiThemeStyle theme_style;
    PtcUiSystemTheme system_theme;
    PtcUiThemeView theme_view;
    PtcUiLanguagePreference language_preference;
    PtcUiSystemLanguage system_language;
    volatile bool theme_refresh_pending;
    bool render_refresh_pending;
    volatile bool status_refresh_pending;
    volatile PtcUiStatusOrigin status_refresh_origin;
    PtcUiStatusTrace status_trace;
    PtcInputOwnerReader input_owner;
    PtcNotificationTest notification_test;
    char active_request_id[PTC_COMPANION_REQUEST_ID_SIZE];
    char last_result[RESULT_TEXT_SIZE];
    int elapsed_ms;
    int64_t result_poll_at_ms;
    int hidden_ticks;
    PtcUiShortcutHoldState custom_shortcut_hold;
    PtcUiConfirmHoldState confirm_hold;
    bool minus_pending;
    PtcUiValueRepeatState r_stick_repeat;
    int r_stick_prev_h_dir;
    bool waiting;
    bool animating;
    bool exit_requested;
    PtcUiView request_view;
    int64_t last_setup_refresh_second;
    int64_t upgrade_grace_started_at;
    int pending_today_action;
    int pending_quick_add_option;
    uint16_t quick_add_day;
    char quick_add_status_id[PTC_COMPANION_REQUEST_ID_SIZE];
    char quick_add_prev_result_status[sizeof(((PtcUiModel *)0)->result_status)];
    bool quick_add_submitted;
    int quick_add_remaining;
    int quick_add_effective;
    uint16_t quick_add_quota;
    bool quick_add_resting;
    int pending_parent_page;
    bool pending_leave_parent;
    int pending_bedtime_section;
    int bedtime_saved_section;
    bool pending_eye_care_save;
    bool pending_dock_save;
    bool pending_school_save;
    bool pending_config_restore;
    char config_stage_id[80];
    char config_digest[65];
    char config_backup_selected_path[512];
    uint16_t config_submitted_groups;
    bool code_preview_recheck;
    bool code_previous_after_available;
    bool code_previous_after_zero;
    bool code_previous_capped;
    bool code_previous_converts_unlimited;
    bool quota_recheck_pending;
    bool quota_recheck_manual;
    bool quota_recheck_ready;
    bool today_limit_refresh_pending;
    bool today_limit_save_pending;
    PtcUiQuotaRecheckSnapshot quota_before;
    PtcPendingRedemption pending_redemption;
    PtcCompanionResultPoll redemption_result_poll;
    bool recovering_redemption;
    AuthRetryAction auth_retry_action;
    PtcUiOverlay auth_return_overlay;
    PtcUiOverlay export_return_overlay;
    int64_t auth_cooldown_until;
    bool update_open_after_parent_auth;
#ifndef PLAYWISE_EDEN
    PtcHotReloadController hot_reload;
    PtcOnlineUpdater updater;
    bool update_backup_pending;
    bool update_child_notice_shown;
    bool calendar_startup_checked;
    char update_backup_ids[16][33];
    char update_cleanup_id[33];
    bool hot_reload_prompted;
    bool hot_reload_ipc_closed;
    bool hot_reload_terminal_handled;
    bool hot_reload_child_notice_shown;
    bool hot_reload_reconfirm_redirect_pending;
#endif
    PtcPinStickState code_left_stick;
    PtcPinStickState code_right_stick;
} UiState;

extern PadState *g_active_pad;

bool standard_backend_expected(void);
void current_environment_fingerprint(UiState *ui, char out[65]);
void sync_hot_reload_model(UiState *ui);
void open_hot_reload_confirmation(UiState *ui);
void poll_hot_reload(UiState *ui);
void open_online_update(UiState *ui);
void open_version_update(UiState *ui, int tab);
void open_online_update_badge(UiState *ui);
void poll_online_update(UiState *ui);
void handle_online_update_input(UiState *ui, u64 down);
void online_update_action(UiState *ui, int action);
void online_update_set_track(UiState *ui, bool stable_only);
void online_update_refresh_check(UiState *ui);
void toggle_update_check_on_startup(UiState *ui);
void confirm_online_update(UiState *ui, PtcUiOperation operation);
bool online_update_backup_result(UiState *ui);
bool online_update_backup_before_submit(UiState *ui);
void online_update_status_result(UiState *ui);
bool update_animations(PtcUiModel *model);
void make_next_request_id(char *out, size_t out_size);
const char *auth_status_zh(PtcAuthStatus status);
void set_message(UiState *ui, const char *prefix, PtcCompanionStatus status);
void show_auth_error(UiState *ui, const char *title, const char *message, int64_t retry_after);
void close_auth_error(UiState *ui, bool cancelled);
void show_parent_pin_error(UiState *ui, int64_t retry_after);
void refresh_auth_error_cooldown(UiState *ui);
bool handle_parent_auth_error_input(UiState *ui, u64 down);
bool handle_parent_auth_error_touch(UiState *ui, int x, int y);
void set_command_name(UiState *ui, const char *type);
void sync_transport_label(UiState *ui);
void set_local_sd_command(UiState *ui, const char *command_name);
bool hidden_parent_combo_held(u64 buttons);
bool custom_parent_combo_held(const UiState *ui, u64 buttons);
void refresh_disable_flag(UiState *ui);
bool weekly_editing_blocked(UiState *ui);
u64 stick_direction_buttons(HidAnalogStickState stick);
bool switch_random(uint8_t *out, size_t out_size, void *ctx);
bool keyboard_input( const char *header, const char *guide, char *out, size_t out_size, bool password, bool numeric, bool download_code);
void open_date_range_start_numpad(UiState *ui, PtcUiDateRangeTarget target);
void open_date_range_span_numpad(UiState *ui, PtcUiDateRangeTarget target);
bool edit_date_range_start(UiState *ui, uint16_t *start, uint16_t *end);
bool edit_date_range_span(UiState *ui, uint16_t start, uint16_t *end);
bool pin_input(UiState *ui, const char *title, const char *guide, char *out, size_t out_size);
u64 shortcut_preset_mask(int index);
bool shortcut_mask_valid(u64 mask);
void refresh_custom_shortcut_label(UiState *ui);
void refresh_shortcut_draft_label(UiState *ui);
void open_config_backup(UiState *ui);
void config_backup_action(UiState *ui, int index);
void config_backup_preview(UiState *ui);
void request_config_restore(UiState *ui);
void submit_config_backup(UiState *ui, bool restore);
void config_backup_result(UiState *ui);
void load_ui_preferences(UiState *ui);
bool save_ui_preferences(UiState *ui);
void open_notification_preferences(UiState *ui);
void load_setup_options(UiState *ui);
void complete_setup_option(UiState *ui, int index);
void setup_review_action(UiState *ui, int action);
void probe_notification_environment(UiState *ui);
void test_notification(UiState *ui);
void poll_notification_test(UiState *ui);
bool toggle_notification_preference(UiState *ui, int index);
bool toggle_notification_preload(UiState *ui);
void handle_notification_preferences_input(UiState *ui, u64 down);
bool save_setup_step(UiState *ui, int step);
void edit_overlay_minutes(UiState *ui);
void edit_weekly_minutes(UiState *ui);
void open_offline_code_input(UiState *ui);
void load_daily_passcodes(UiState *ui);
void open_passcode_editor(UiState *ui, int item_index);
void toggle_passcode_reveal(UiState *ui);
void toggle_passcode_enabled(UiState *ui, int item_index);
void request_delete_passcode(UiState *ui, int item_index);
void confirm_delete_passcode(UiState *ui);
void generate_random_passcode_draft(UiState *ui);
void handle_passcode_editor_field(UiState *ui, int field);
void handle_passcode_editor_preset(UiState *ui, int preset);
void handle_passcode_editor_period(UiState *ui, int period_kind);
void handle_passcode_editor_day_filter(UiState *ui, int day_filter);
void handle_passcode_editor_minute_chip(UiState *ui, int chip);
void submit_passcode_draft(UiState *ui);
bool handle_passcode_editor_input(UiState *ui, u64 down);
void toggle_numpad_code_mask(UiState *ui);
void toggle_numpad_code_stick_mode(UiState *ui);
void begin_wait(UiState *ui, const char *type, const char *message);
void submit_transport_empty(UiState *ui, const char *type, const char *ok_message, const char *fail_prefix);
void submit_status(UiState *ui);
void refresh_status_on_navigation(UiState *ui);
void submit_status_with_origin(UiState *ui, PtcUiStatusOrigin origin);
void activate_parent_status(UiState *ui);
void enter_child_area(UiState *ui);
void show_pending_redemption(UiState *ui);
void poll_pending_redemption(UiState *ui);
bool restore_pending_redemption(UiState *ui);
void submit_preview_offline_code(UiState *ui, const char *code);
void submit_minutes(UiState *ui, PtcUiOperation operation, uint16_t minutes);
void submit_weekly(UiState *ui);
void submit_holiday_policy(UiState *ui);
void edit_scheduled_minutes(UiState *ui);
void edit_grant_minutes(UiState *ui);
void load_rule_drafts(UiState *ui);
void poll_result(UiState *ui, bool force);
#ifdef PLAYWISE_EDEN
void poll_eden_ready_result(UiState *ui);
#endif
void refresh_setup_activation(UiState *ui);
void start_reconfirm_activation(UiState *ui, bool from_hot_reload);
void enter_parent_area(UiState *ui);
void select_setup_shortcut(UiState *ui, int index);
bool commit_shortcut_preferences(UiState *ui);
void open_shortcut_manager(UiState *ui);
void setup_pin(UiState *ui);
bool ensure_default_setup_pin(UiState *ui);
void setup_previous(UiState *ui);
void setup_primary(UiState *ui);
void finish_setup(UiState *ui, bool activated);
void setup_action(UiState *ui, int action, int index);
void enter_support_area(UiState *ui);
void handle_setup_input(UiState *ui, u64 down, u64 held);
void open_confirm_overlay(UiState *ui, PtcUiOperation operation, const char *title, const char *body);
void open_danger_confirm_overlay(UiState *ui, PtcUiOperation operation, const char *title, const char *body);
void open_weekly_page(UiState *ui);
void open_calendar_manager(UiState *ui);
void open_holiday_calendar_view(UiState *ui);
void holiday_calendar_view_step(UiState *ui, int direction);
void holiday_calendar_view_year_step(UiState *ui, int direction);
void calendar_manager_update_schedule(UiState *ui);
void calendar_manager_select_tab(UiState *ui, int tab);
void calendar_manager_select_row(UiState *ui, int row);
void calendar_manager_select_index(UiState *ui, int index);
void calendar_manager_nav(UiState *ui, PtcUiCalendarAction action);
void check_calendar_update(UiState *ui);
void calendar_manager_refresh(UiState *ui);
void submit_calendar_operation(UiState *ui, PtcUiOperation operation);
void refresh_security_state(UiState *ui);
void refresh_lan_remote_state(UiState *ui);
void open_lan_remote_overlay(UiState *ui);
void handle_lan_remote_input(UiState *ui, u64 down);
void confirm_lan_remote_rotation(UiState *ui);
bool verify_sensitive_pin(UiState *ui, const char *action);
bool load_redemption_history(UiState *ui);
void open_redemption_history(UiState *ui);
void request_clear_redemption_history(UiState *ui);
void submit_scheduled_override(UiState *ui);
void submit_autonomy_policy(UiState *ui);
void submit_dock_policy(UiState *ui);
void save_dock_from_page(UiState *ui);
void request_dock_waiver(UiState *ui);
void submit_dock_waiver(UiState *ui);
void dock_page_action(UiState *ui, int action, int delta);
void submit_eye_care_policy(UiState *ui);
void submit_eye_care_skip(UiState *ui);
void submit_bedtime_confirmation(UiState *ui);
void submit_bedtime_policy(UiState *ui);
void submit_school_policy(UiState *ui);
void submit_school_skip(UiState *ui, bool clear);
void request_school_skip(UiState *ui, bool clear, bool retry);
void school_page_action(UiState *ui, int field);
void school_set_date_mode(UiState *ui, PtcBedtimeOverrideMode mode);
void school_accept_time(UiState *ui, uint16_t minute);
void submit_bedtime_skip(UiState *ui);
void submit_clear_bedtime_skip(UiState *ui);
void request_clear_bedtime_skip(UiState *ui);
void open_activity_history(UiState *ui);
void request_clear_activity_history(UiState *ui);
bool commit_credential(UiState *ui);
void open_credential_manager(UiState *ui, int kind);
void edit_credential_input(UiState *ui);
void randomize_credential(UiState *ui);
void request_save_credential(UiState *ui);
void change_parent_pin(UiState *ui);
void show_grant_manager(UiState *ui, int selection);
void open_grant_manager(UiState *ui);
void enter_grant_page(UiState *ui);
void open_local_grant(UiState *ui);
void select_grant_hub_mode(UiState *ui, int mode);
void edit_pairing_base_url(UiState *ui);
bool commit_pairing_base_url(UiState *ui);
void apply_default_pairing_base_url(UiState *ui);
void request_reset_pairing_base_url(UiState *ui);
void generate_local_grant_code(UiState *ui);
void select_grant_local_date_mode(UiState *ui, int mode);
void submit_audit_activity_log(UiState *ui, const char *action, uint16_t minutes, const char *label);
void toggle_pairing_qr(UiState *ui);
void export_parent_import(UiState *ui);
void reveal_current_credential(UiState *ui);
void dispatch_auth_retry(UiState *ui, AuthRetryAction action);
void export_diagnostics(UiState *ui);
void open_support_event(UiState *ui, int event_index);
void refresh_theme(UiState *ui);
void refresh_language(UiState *ui);
void open_language_overlay(UiState *ui);
void ptc_ui_refresh_recent_event_labels(PtcUiModel *model);
bool apply_language_preference(UiState *ui, PtcUiLanguagePreference preference);
void trigger_resume_status_refresh(UiState *ui, int *background_poll_elapsed_ms);
bool input_owner_blocks(UiState *ui, bool non_neutral);
void applet_hook(AppletHookType hook, void *param);
bool apply_theme_preference(UiState *ui, PtcUiThemePreference preference);
void open_theme_overlay(UiState *ui);
void preview_theme_draft(UiState *ui);
void theme_draft_select_mode(UiState *ui, PtcUiThemePreference preference);
void theme_draft_select_style(UiState *ui, PtcUiThemeStyle style);
void discard_theme_draft(UiState *ui);
bool commit_theme_draft(UiState *ui);
void handle_today_action_ready(UiState *ui, int index);
void handle_parent_action(UiState *ui);
void clear_pending_today_action(UiState *ui);
void cancel_today_precheck(UiState *ui);
bool quick_add_context_valid(const UiState *ui);
void open_quick_add_confirmation(UiState *ui, uint16_t minutes);
void confirm_operation(UiState *ui);
bool quota_operation_needs_recheck(PtcUiOperation operation);
void start_quota_recheck(UiState *ui, bool manual);
void finish_quota_recheck(UiState *ui, bool success);
void refresh_today_limit_editor(UiState *ui, bool save_after_refresh);
void finish_today_limit_refresh(UiState *ui, bool success);
void accept_numpad(UiState *ui);
void update_weekly_dirty(UiState *ui);
void update_holiday_dirty(UiState *ui);
void refresh_album_restriction(UiState *ui);
void save_weekly_from_page(UiState *ui);
void save_holiday_from_page(UiState *ui);
void save_scheduled_from_overlay(UiState *ui);
void apply_pending_navigation(UiState *ui);
void refresh_recovery_state(UiState *ui);
void discard_holiday_draft(UiState *ui);
void update_bedtime_dirty(UiState *ui);
void school_mark_dirty(UiState *ui);
void discard_bedtime_draft(UiState *ui);
void finish_bedtime_navigation(UiState *ui);
void cancel_bedtime_navigation(UiState *ui);
void save_bedtime_from_page(UiState *ui);
void save_school_from_page(UiState *ui);
void select_bedtime_section(UiState *ui, int section);
void open_bedtime_window_editor(UiState *ui, int weekday);
void open_bedtime_special_editor(UiState *ui, int kind);
void open_bedtime_time_editor(UiState *ui, PtcUiBedtimeTimeTarget target);
void request_bedtime_leave(UiState *ui, int target_page, bool leave_parent);
void request_parent_navigation(UiState *ui, int target_page, bool leave_parent);
void close_code_result(UiState *ui);
void apply_bedtime_preset(UiState *ui, int preset);
/* Called only without an overlay; false requests application exit. */
bool handle_page_input(UiState *ui, u64 down, u64 held,
                       bool custom_combo_candidate, bool parent_minus_released);
void handle_overlay_input(UiState *ui, u64 down);
/* Backup input precedes the common overlay audio; other routers return whether handled. */
void handle_config_backup_input(UiState *ui, u64 down);
bool handle_plan_overlay_input(UiState *ui, u64 down);
bool handle_account_overlay_input(UiState *ui, u64 down);
void handle_touch(UiState *ui, int x, int y);
void draw(UiState *ui);
void retry_error(UiState *ui);

#endif
