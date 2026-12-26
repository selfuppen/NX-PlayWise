#ifndef PTC_COMPANION_UI_MODEL_H
#define PTC_COMPANION_UI_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../common/protocol/redemption_history.h"
#include "../../common/protocol/activity_history.h"
#include "../../common/protocol/result_builder.h"
#include "../../common/rules/rules.h"
#include "../../common/token/passcode.h"
#include "../../common/usage/usage_timeline.h"
#include "ui_theme.h"
#include "../ui_language.h"
#include "../../common/security/credential_policy.h"
#include "../../third_party/qrcodegen/qrcodegen.h"

enum {
    PTC_UI_SETUP_OPTION_LANGUAGE, PTC_UI_SETUP_OPTION_THEME, PTC_UI_SETUP_OPTION_SHORTCUT,
    PTC_UI_SETUP_OPTION_NOTIFICATIONS, PTC_UI_SETUP_OPTION_EYE_CARE, PTC_UI_SETUP_OPTION_BEDTIME,
    PTC_UI_SETUP_OPTION_LAN_REMOTE,
    PTC_UI_SETUP_OPTION_COUNT
};

enum {
    PTC_UI_NOTIFICATION_TOGGLE, PTC_UI_NOTIFICATION_PROBE, PTC_UI_NOTIFICATION_TEST,
    PTC_UI_NOTIFICATION_OPTION_COUNT
};

enum {
    PTC_UI_NOTIFICATION_FOCUS_PRELOAD = 3,
    PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0 = 4,
    PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1 = 5
};

typedef enum {
    PTC_UI_DOCK_PREVIEW_UNKNOWN = 0,
    PTC_UI_DOCK_PREVIEW_OFF,
    PTC_UI_DOCK_PREVIEW_WAIVED,
    PTC_UI_DOCK_PREVIEW_ALLOWED,
    PTC_UI_DOCK_PREVIEW_REQUIRED,
    PTC_UI_DOCK_PREVIEW_USAGE_UNKNOWN
} PtcUiDockPreviewState;

typedef struct {
    PtcUiDockPreviewState state;
    bool usage_known;
    bool remaining_known;
    int remaining_minutes;
} PtcUiDockPreview;

typedef enum {
    PTC_UI_CHILD = 0,
    PTC_UI_PARENT = 1,
    PTC_UI_ERROR = 2,
    PTC_UI_SETUP = 3
} PtcUiView;

typedef enum {
    PTC_UI_SETUP_PREPARE = 1,
    PTC_UI_SETUP_PARENT = 2,
    PTC_UI_SETUP_CONFIRM = 3
} PtcUiSetupStep;

typedef enum {
    PTC_UI_SETUP_ISSUE_LANGUAGE = 0,
    PTC_UI_SETUP_ISSUE_PIN,
    PTC_UI_SETUP_ISSUE_THEME,
    PTC_UI_SETUP_ISSUE_SHORTCUT,
    PTC_UI_SETUP_ISSUE_PROGRESS,
    PTC_UI_SETUP_ISSUE_STATUS,
    PTC_UI_SETUP_ISSUE_ACTIVATION,
    PTC_UI_SETUP_ISSUE_DEFAULTS,
    PTC_UI_SETUP_ISSUE_COUNT
} PtcUiSetupIssueKind;

typedef enum {
    PTC_UI_SHORTCUT_PRESET_LR = 0,
    PTC_UI_SHORTCUT_PRESET_COUNT = 14
} PtcUiShortcutPreset;

typedef enum {
    PTC_UI_ACTIVITY_FOCUS_TABS = 0,
    PTC_UI_ACTIVITY_FOCUS_RANGE = 1,
    PTC_UI_ACTIVITY_FOCUS_MAIN = 2,
    PTC_UI_ACTIVITY_FOCUS_TIMELINE = 3,
    PTC_UI_ACTIVITY_FOCUS_FILTER = 4,
    PTC_UI_ACTIVITY_FOCUS_LIST = 5,
    PTC_UI_ACTIVITY_FOCUS_FOOTER = 6
} PtcUiActivityFocusZone;

typedef enum {
    PTC_UI_PARENT_TODAY = 0,
    PTC_UI_PARENT_PLAN = 1,
    PTC_UI_PARENT_GRANT = 2,
    PTC_UI_PARENT_SETTINGS = 3,
    PTC_UI_PARENT_SUPPORT = 4,
    PTC_UI_PARENT_PAGE_COUNT = 5
} PtcUiParentPage;

typedef enum {
    PTC_UI_PLAN_PAGE_ROOT = 0,
    PTC_UI_PLAN_PAGE_WEEKLY = 1,
    PTC_UI_PLAN_PAGE_HOLIDAY = 2,
    PTC_UI_PLAN_PAGE_BEDTIME = 3,
    PTC_UI_PLAN_PAGE_EYE_CARE = 4,
    PTC_UI_PLAN_PAGE_DOCK = 5
} PtcUiPlanPage;

typedef enum {
    PTC_UI_BEDTIME_WEEKLY = 0,
    PTC_UI_BEDTIME_CALENDAR = 1,
    PTC_UI_BEDTIME_SCHEDULED = 2,
    PTC_UI_BEDTIME_SCHOOL = 3
} PtcUiBedtimeSection;

typedef enum {
    PTC_UI_SCHOOL_DAY_FIRST = 0, PTC_UI_SCHOOL_DAY_LAST = 6,
    PTC_UI_SCHOOL_ENABLE, PTC_UI_SCHOOL_HOLIDAYS, PTC_UI_SCHOOL_DATE_MODE,
    PTC_UI_SCHOOL_DATE_START, PTC_UI_SCHOOL_DATE_LENGTH, PTC_UI_SCHOOL_EDIT_DATE,
    PTC_UI_SCHOOL_COPY, PTC_UI_SCHOOL_TIME_FIRST, PTC_UI_SCHOOL_TIME_LAST = PTC_UI_SCHOOL_TIME_FIRST + 8,
    PTC_UI_SCHOOL_SKIP, PTC_UI_SCHOOL_UNSKIP, PTC_UI_SCHOOL_DISCARD, PTC_UI_SCHOOL_SAVE,
    PTC_UI_SCHOOL_CALENDAR, PTC_UI_SCHOOL_FIELD_COUNT
} PtcUiSchoolField;

typedef enum {
    PTC_UI_OVERLAY_NONE = 0,
    PTC_UI_OVERLAY_MINUTES = 1,
    PTC_UI_OVERLAY_WEEKLY = 2,
    PTC_UI_OVERLAY_CONFIRM = 3,
    PTC_UI_OVERLAY_NUMPAD = 4,
    PTC_UI_OVERLAY_CREDENTIAL = 5,
    PTC_UI_OVERLAY_GRANT_MANAGER = 6,
    PTC_UI_OVERLAY_QR = 7,
    PTC_UI_OVERLAY_WEEKLY_LEAVE = 8,
    PTC_UI_OVERLAY_SHORTCUT_MANAGER = 9,
    PTC_UI_OVERLAY_GRANT_LOCAL = 10,
    PTC_UI_OVERLAY_CREDENTIAL_LEAVE = 11,
    PTC_UI_OVERLAY_CODE_RESULT = 12,
    PTC_UI_OVERLAY_AUTH_ERROR = 13,
    PTC_UI_OVERLAY_SOFTWARE_INFO = 14,
    PTC_UI_OVERLAY_HOLIDAY_CALENDAR = 15,
    PTC_UI_OVERLAY_HOLIDAY_LEAVE = 16,
    PTC_UI_OVERLAY_SUPPORT_EVENT = 17,
    PTC_UI_OVERLAY_WEEKLY_BULK = 18,
    PTC_UI_OVERLAY_ALBUM_MANAGER = 19,
    PTC_UI_OVERLAY_MINUTE_EDITOR = 20,
    PTC_UI_OVERLAY_THEME = 21,
    PTC_UI_OVERLAY_PIN = 22,
    PTC_UI_OVERLAY_REDEMPTION_HISTORY = 23,
    PTC_UI_OVERLAY_SCHEDULED = 24,
    PTC_UI_OVERLAY_AUTONOMY = 25,
    PTC_UI_OVERLAY_ACTIVITY_HISTORY = 26,
    PTC_UI_OVERLAY_HOME_DETAILS = 27,
    PTC_UI_OVERLAY_SCHEDULED_LEAVE = 28,
    PTC_UI_OVERLAY_BEDTIME = 29,
    /* 30: reserved (removed legacy PTC_UI_OVERLAY_QUICK_ADD) */
    PTC_UI_OVERLAY_BEDTIME_WINDOW = 31,
    PTC_UI_OVERLAY_BEDTIME_SPECIAL = 32,
    PTC_UI_OVERLAY_BEDTIME_LEAVE = 33,
    PTC_UI_OVERLAY_BEDTIME_BULK = 34,
    PTC_UI_OVERLAY_NOTICE_DETAILS = 35,
    PTC_UI_OVERLAY_DAY_DECISION = 36,
    PTC_UI_OVERLAY_LANGUAGE = 37,
    PTC_UI_OVERLAY_PARENT_EXPORT_RESULT = 38,
    PTC_UI_OVERLAY_EYE_CARE = 39,
    PTC_UI_OVERLAY_CALENDAR_MANAGER = 40,
    PTC_UI_OVERLAY_CALENDAR_FORMAT = 41,
    PTC_UI_OVERLAY_SETUP_PCTL_HELP = 42,
    PTC_UI_OVERLAY_SUPPORT_GUIDE = 43,
    PTC_UI_OVERLAY_CONFIG_BACKUP = 44,
    PTC_UI_OVERLAY_DOCK_RULES = 45,
    PTC_UI_OVERLAY_ONLINE_UPDATE = 46,
    PTC_UI_OVERLAY_UPDATE_BACKUPS = 47,
    PTC_UI_OVERLAY_NOTIFICATIONS = 48,
    PTC_UI_OVERLAY_EYE_CARE_RULES = 49,
    PTC_UI_OVERLAY_UPGRADE_FLOW = 50,
    PTC_UI_OVERLAY_LAN_REMOTE = 51,
    PTC_UI_OVERLAY_PASSCODE_EDITOR = 52
} PtcUiOverlay;

typedef enum {
    PTC_UI_LAN_REMOTE_TOGGLE = 0,
    PTC_UI_LAN_REMOTE_PORT,
    PTC_UI_LAN_REMOTE_QR,
    PTC_UI_LAN_REMOTE_ROTATE,
    PTC_UI_LAN_REMOTE_ACTION_COUNT,
    PTC_UI_LAN_REMOTE_REFRESH = PTC_UI_LAN_REMOTE_ACTION_COUNT
} PtcUiLanRemoteAction;

#define PTC_UI_LAN_QR_VERSION_MAX 10
#define PTC_UI_LAN_QR_BUFFER_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(PTC_UI_LAN_QR_VERSION_MAX)

typedef enum {
    PTC_UI_UPGRADE_FLOW_NONE = 0,
    PTC_UI_UPGRADE_FLOW_HOT_RELOAD = 1,
    PTC_UI_UPGRADE_FLOW_REFRESHING = 2,
    PTC_UI_UPGRADE_FLOW_RECONFIRM_READY = 3,
    PTC_UI_UPGRADE_FLOW_ACTIVATING = 4,
    PTC_UI_UPGRADE_FLOW_GRACE_WAIT = 5,
    PTC_UI_UPGRADE_FLOW_DONE = 6,
    PTC_UI_UPGRADE_FLOW_FAILED = 7
} PtcUiUpgradeFlowStage;

#define PTC_UI_PIN_MAX_DIGITS 64
#define PTC_UI_OVERLAY_OPEN_FRAMES 8
#define PTC_UI_OVERLAY_OPEN_FRAME_MS 40
#define PTC_UI_OVERLAY_OPEN_TOTAL_MS (PTC_UI_OVERLAY_OPEN_FRAMES * PTC_UI_OVERLAY_OPEN_FRAME_MS)

/* 弹窗退场动画：5 帧反向淡出下沉，期间输入已回到下层页面。 */
#define PTC_UI_OVERLAY_CLOSE_FRAMES 5
#define PTC_UI_OVERLAY_CLOSE_FRAME_MS 40
#define PTC_UI_OVERLAY_CLOSE_TOTAL_MS (PTC_UI_OVERLAY_CLOSE_FRAMES * PTC_UI_OVERLAY_CLOSE_FRAME_MS)

/* 家长区页签指示胶囊滑动时长。 */
#define PTC_UI_PAGE_SWITCH_TOTAL_MS 240

typedef enum {
    PTC_UI_CREDENTIAL_INPUT = 0,
    PTC_UI_CREDENTIAL_RANDOM = 1,
    PTC_UI_CREDENTIAL_REVEAL = 2,
    PTC_UI_CREDENTIAL_DEMO = 3,
    PTC_UI_CREDENTIAL_SAVE = 4
} PtcUiCredentialSelection;

typedef enum {
    PTC_UI_GRANT_MANAGER_DEVICE = 0,
    PTC_UI_GRANT_MANAGER_SECRET = 1,
    PTC_UI_GRANT_MANAGER_EDIT_URL = 2,
    PTC_UI_GRANT_MANAGER_RESET_URL = 3,
    PTC_UI_GRANT_MANAGER_COUNT = 4
} PtcUiGrantManagerSelection;

typedef enum {
    PTC_UI_DIAGNOSTIC_IDLE = 0,
    PTC_UI_DIAGNOSTIC_EXPORTING = 1,
    PTC_UI_DIAGNOSTIC_SUCCESS = 2,
    PTC_UI_DIAGNOSTIC_ERROR = 3
} PtcUiDiagnosticStatus;

typedef enum {
    PTC_UI_HOT_RELOAD_UNKNOWN = 0,
    PTC_UI_HOT_RELOAD_CURRENT = 1,
    PTC_UI_HOT_RELOAD_PENDING = 2,
    PTC_UI_HOT_RELOAD_UNAVAILABLE = 3,
    PTC_UI_HOT_RELOAD_INCOMPLETE = 4,
    PTC_UI_HOT_RELOAD_RECOVERY_REQUIRED = 5,
    PTC_UI_HOT_RELOAD_RUNNING = 6,
    PTC_UI_HOT_RELOAD_SUCCESS = 7
} PtcUiHotReloadStatus;

typedef enum {
    PTC_UI_GRANT_LOCAL_ADJUST_FIRST = 0,
    PTC_UI_GRANT_LOCAL_ADJUST_LAST = 5,
    PTC_UI_GRANT_LOCAL_GENERATE = 6,
    PTC_UI_GRANT_LOCAL_BACK = 7
} PtcUiGrantLocalSelection;

typedef enum {
    PTC_UI_NUMPAD_NONE = 0,
    PTC_UI_NUMPAD_OFFLINE_CODE = 1,
    PTC_UI_NUMPAD_MINUTES = 2,
    PTC_UI_NUMPAD_WEEKLY_MINUTES = 3,
    PTC_UI_NUMPAD_HOLIDAY_MINUTES = 4,
    PTC_UI_NUMPAD_MAKEUP_MINUTES = 5,
    PTC_UI_NUMPAD_SCHEDULED_MINUTES = 6,
    PTC_UI_NUMPAD_GRANT_MINUTES = 7,
    PTC_UI_NUMPAD_BEDTIME_TIME = 8,
    PTC_UI_NUMPAD_EYE_CARE_PLAY = 9,
    PTC_UI_NUMPAD_EYE_CARE_REST = 10,
    PTC_UI_NUMPAD_DOCK_MINUTES = 11,
    PTC_UI_NUMPAD_SCHOOL_TIME = 12,
    PTC_UI_NUMPAD_GRANT_DATE = 13,
    PTC_UI_NUMPAD_DATE_START = 14,
    PTC_UI_NUMPAD_DATE_SPAN = 15,
    PTC_UI_NUMPAD_PASSCODE_CODE = 16,
    PTC_UI_NUMPAD_PASSCODE_MINUTES = 17,
    PTC_UI_NUMPAD_PASSCODE_MAX_USES = 18,
    PTC_UI_NUMPAD_PASSCODE_INTERVAL = 19
} PtcUiNumpadPurpose;

typedef enum {
    PTC_UI_DATE_TARGET_NONE = 0,
    PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE = 1,
    PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED = 2,
    PTC_UI_DATE_TARGET_SCHOOL_DATE = 3,
    PTC_UI_DATE_TARGET_PASSCODE = 4
} PtcUiDateRangeTarget;

typedef enum {
    PTC_UI_TIME_UNKNOWN = 0,
    PTC_UI_TIME_NORMAL,
    PTC_UI_TIME_REMINDER,
    PTC_UI_TIME_DANGER,
    PTC_UI_TIME_EXHAUSTED,
    PTC_UI_TIME_UNLIMITED,
    PTC_UI_TIME_WAITING,
    PTC_UI_TIME_DISABLED,
    PTC_UI_TIME_PROTECTION,
    PTC_UI_TIME_RECOVERY,
    PTC_UI_TIME_TEMPORARY_UNLOCK
} PtcUiTimeState;

typedef struct {
    char clock_text[6];
    char date_text[32];
    char remaining_text[96];
    char freshness_text[48];
    bool progress_available;
    uint16_t progress_per_mille;
    PtcUiTimeState state;
} PtcUiTimeProjection;

typedef enum {
    PTC_UI_NOTICE_SUCCESS = 0,
    PTC_UI_NOTICE_WARNING,
    PTC_UI_NOTICE_DANGER
} PtcUiNoticeLevel;

typedef struct {
    bool visible;
    bool has_details;
    PtcUiNoticeLevel level;
    char summary[192];
    char details[256];
} PtcUiNoticeProjection;

typedef enum {
    PTC_UI_DURATION_HOURS = 0,
    PTC_UI_DURATION_MINUTES = 1
} PtcUiDurationField;

typedef enum {
    PTC_UI_BEDTIME_TIME_START = 0,
    PTC_UI_BEDTIME_TIME_END = 1
} PtcUiBedtimeTimeTarget;

typedef struct {
    int direction;
    int64_t started_ms;
    int64_t next_step_ms;
} PtcUiValueRepeatState;

typedef enum {
    PTC_UI_OPERATION_NONE = 0,
    PTC_UI_OPERATION_SET_TODAY_LIMIT = 1,
    PTC_UI_OPERATION_ADD_TODAY_MINUTES = 2,
    PTC_UI_OPERATION_COMPLETE_SETUP = 3,
    PTC_UI_OPERATION_EMERGENCY_DISABLE = 4,
    PTC_UI_OPERATION_RESUME_CONTROL = 5,
    PTC_UI_OPERATION_SAVE_WEEKLY = 6,
    PTC_UI_OPERATION_RETRY_SETUP_RELEASE = 7,
    PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT = 8,
    PTC_UI_OPERATION_DISABLE_TODAY_LIMIT = 9,
    PTC_UI_OPERATION_RESTORE_TODAY_POLICY = 10,
    PTC_UI_OPERATION_SAVE_CREDENTIAL = 11,
    PTC_UI_OPERATION_SAVE_WEEKLY_LEAVE = 12,
    PTC_UI_OPERATION_REDEEM_OFFLINE_CODE = 13,
    PTC_UI_OPERATION_RESET_PAIRING_URL = 14,
    PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION = 15,
    PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY = 16,
    PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY = 17,
    PTC_UI_OPERATION_EXPORT_DIAGNOSTICS = 18,
    PTC_UI_OPERATION_CLEAR_REDEMPTION_HISTORY = 19,
    PTC_UI_OPERATION_SAVE_SCHEDULED = 20,
    PTC_UI_OPERATION_SAVE_AUTONOMY = 21,
    PTC_UI_OPERATION_CLEAR_ACTIVITY_HISTORY = 22,
    PTC_UI_OPERATION_HOT_RELOAD = 23,
    PTC_UI_OPERATION_SKIP_BEDTIME = 24,
    PTC_UI_OPERATION_SAVE_HOLIDAY = 25,
    PTC_UI_OPERATION_SAVE_BEDTIME = 26,
    PTC_UI_OPERATION_CLEAR_BEDTIME_SKIP = 27,
    PTC_UI_OPERATION_SKIP_EYE_CARE = 28,
    PTC_UI_OPERATION_IMPORT_CALENDAR = 29,
    PTC_UI_OPERATION_ACTIVATE_CALENDAR = 30,
    PTC_UI_OPERATION_SAVE_DOCK = 31,
    PTC_UI_OPERATION_WAIVE_DOCK = 32,
    PTC_UI_OPERATION_LEAVE_DOCK = 33,
    PTC_UI_OPERATION_CONFIRM_DOCK = 34,
    PTC_UI_OPERATION_CREATE_CONFIG_BACKUP = 35,
    PTC_UI_OPERATION_RESTORE_CONFIG_BACKUP = 36,
    PTC_UI_OPERATION_CONFIG_REQUIREMENTS = 37,
    PTC_UI_OPERATION_ONLINE_UPDATE = 38,
    PTC_UI_OPERATION_UPDATE_RECOVER = 39,
    PTC_UI_OPERATION_UPDATE_CLEANUP = 40,
    PTC_UI_OPERATION_SAVE_PAIRING_URL = 41,
    PTC_UI_OPERATION_SAVE_SCHOOL = 42,
    PTC_UI_OPERATION_SKIP_SCHOOL = 43,
    PTC_UI_OPERATION_CLEAR_SCHOOL_SKIP = 44,
    PTC_UI_OPERATION_CONFIRM_SCHOOL = 45,
    PTC_UI_OPERATION_ROTATE_LAN_SECRET = 46,
    PTC_UI_OPERATION_DELETE_PASSCODE = 47
} PtcUiOperation;

enum {
    PTC_UI_CALENDAR_SCHEDULE_PAGE_SIZE = 4,
    PTC_UI_CALENDAR_REGION_PAGE_SIZE = 6,
    PTC_UI_CALENDAR_IMPORT_PAGE_SIZE = 4,
    PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD = 5,
    PTC_UI_BEDTIME_CALENDAR_FIELD_COUNT = 6
};

typedef enum {
    PTC_UI_CALENDAR_PREV_PAGE, PTC_UI_CALENDAR_NEXT_PAGE,
    PTC_UI_CALENDAR_APPLY, PTC_UI_CALENDAR_FORMAT, PTC_UI_CALENDAR_REFRESH,
    PTC_UI_CALENDAR_BACK, PTC_UI_CALENDAR_PREV_YEAR, PTC_UI_CALENDAR_NEXT_YEAR,
    PTC_UI_CALENDAR_CHECK, PTC_UI_CALENDAR_STARTUP,
    PTC_UI_CALENDAR_SCAN, PTC_UI_CALENDAR_IMPORT, PTC_UI_CALENDAR_ACTION_COUNT
} PtcUiCalendarAction;

typedef enum {
    PTC_UI_CALENDAR_FOCUS_CHECK, PTC_UI_CALENDAR_FOCUS_STARTUP,
    PTC_UI_CALENDAR_FOCUS_FORMAT, PTC_UI_CALENDAR_FOCUS_SCAN,
    PTC_UI_CALENDAR_FOCUS_FILE, PTC_UI_CALENDAR_FOCUS_IMPORT
} PtcUiCalendarFocus;

typedef enum {
    PTC_UI_CALENDAR_ROW_IMPORTED, PTC_UI_CALENDAR_ROW_ACTIVE,
    PTC_UI_CALENDAR_ROW_PENDING, PTC_UI_CALENDAR_ROW_BUILTIN
} PtcUiCalendarRowStatus;

typedef struct {
    char id[81];
    char title[96];
    char detail[112];
    PtcUiCalendarRowStatus status;
} PtcUiCalendarRow;

typedef struct {
    uint16_t day_index;
    PtcCalendarDayType kind;
    bool covered;
} PtcUiCalendarPreviewDay;

typedef struct {
    bool available;
    PtcDayRule quota;
    bool bedtime_active;
    unsigned int day_count;
    PtcUiCalendarPreviewDay days[7];
} PtcUiCalendarPreview;

typedef enum {
    PTC_UI_DECISION_UNKNOWN = 0,
    PTC_UI_DECISION_SELECTED,
    PTC_UI_DECISION_OVERRIDDEN,
    PTC_UI_DECISION_NOT_CONFIGURED,
    PTC_UI_DECISION_NOT_MATCHED,
    PTC_UI_DECISION_DISABLED,
    PTC_UI_DECISION_CALENDAR_UNCOVERED
} PtcUiDecisionState;

typedef struct {
    PtcUiDecisionState state;
    PtcDayRule rule;
    char reason[96];
} PtcUiDecisionStep;

typedef struct {
    PtcEffectiveRule effective;
    PtcUiDecisionStep today_override;
    PtcUiDecisionStep scheduled_override;
    PtcUiDecisionStep holiday;
    PtcUiDecisionStep weekly;
    char final_reason[128];
    char bedtime[128];
    char autonomy[128];
} PtcUiTodayDecision;

typedef enum {
    PTC_UI_CONDITION_UNKNOWN, PTC_UI_CONDITION_PASS, PTC_UI_CONDITION_BLOCK,
    PTC_UI_CONDITION_OFF, PTC_UI_CONDITION_WAIVED
} PtcUiCondition;

enum {
    PTC_UI_STOP_DAILY = 1, PTC_UI_STOP_BEDTIME = 2,
    PTC_UI_STOP_EYE = 4, PTC_UI_STOP_DOCK = 8, PTC_UI_STOP_DAY_END = 16,
    PTC_UI_STOP_SCHOOL = 32
};

typedef struct {
    int start_second, end_second;
    bool resting;
} PtcUiUsageSegment;

typedef struct {
    int start_second, end_second;
    bool skipped;
} PtcUiSleepInterval;

/* At most one transition per minute plus the initial partial rest. */
#define PTC_UI_USAGE_SEGMENTS_MAX 1442
typedef enum {
    PTC_UI_ESTIMATE_READINGS, PTC_UI_ESTIMATE_STALE, PTC_UI_ESTIMATE_DATE,
    PTC_UI_ESTIMATE_REFRESH, PTC_UI_ESTIMATE_RECOVERY, PTC_UI_ESTIMATE_READBACK,
    PTC_UI_ESTIMATE_RUNTIME, PTC_UI_ESTIMATE_TEMPORARY_UNLOCK
} PtcUiEstimatePending;
typedef struct {
    bool fresh, total_known, total_unlimited, undocked_known, undocked_unlimited;
    bool simulation_available;
    int total_remaining, undocked_remaining, continuous_seconds;
    int now_second, stop_second, total_at_stop;
    unsigned active_reasons, stop_reasons;
    PtcUiEstimatePending pending_reason;
    PtcUiCondition conditions[4]; /* total, bedtime, eye care, dock */
    PtcUiSleepInterval sleep[2];
    int sleep_count, segment_count;
    PtcUiUsageSegment segments[PTC_UI_USAGE_SEGMENTS_MAX];
} PtcUiTodayProjection;

typedef enum {
    PTC_UI_ACTION_AVAILABLE = 0,
    PTC_UI_ACTION_RECOMMENDED = 1,
    PTC_UI_ACTION_DISABLED = 2
} PtcUiActionState;

typedef struct {
    PtcUiView view;
    bool header_language_focused;
    bool child_actions_focused;
    int child_action_focus;
    int settings_last_card_index;
    bool lan_config_valid;
    bool lan_enabled;
    uint16_t lan_port;
    uint32_t lan_key_epoch;
    bool lan_nsp_installed;
    bool lan_boot2_enabled;
    bool lan_web_ready;
    bool lan_running;
    bool lan_has_secret;
    bool lan_runtime_present;
    bool lan_version_mismatch;
    bool lan_qr_visible;
    uint8_t *lan_qr_matrix; /* NRO-owned buffer; render snapshots only copy the reference. */
    char lan_ip[46];
    char lan_runtime_state[32];
    char lan_feedback[160];
    char lan_display_url[96];
    PtcUiParentPage parent_page;
    PtcUiPlanPage plan_page;
    bool today_settings_origin;
    int today_settings_selection;
    int today_quick_add_option;
    bool quick_add_refresh_pending;
    PtcUiBedtimeSection bedtime_section;
    PtcUiBedtimeSection last_bedtime_sub_section;
    int selected_index;
    bool waiting;
    bool status_loaded;
    int64_t status_updated_at;
    bool usage_present;
    int64_t usage_captured_at;
    uint64_t usage_ns;
    bool restriction_enabled_available;
    bool restriction_enabled;
    bool temporary_unlocked_available;
    bool temporary_unlocked;
    bool remaining_available;
    bool played_minutes_available;
    int limited_today;
    int blocked_today;
    int unrestricted_today;
    int remaining_minutes;
    int played_minutes;
    int play_timer_enabled;
    int restricted_now;
    bool disable_flag_present;
    bool recovery_active;
    bool apply_pending_confirmation;
    bool parent_footer_focused;
    int parent_footer_selection;
    int parent_content_selection;
    int error_code;
    bool setup_restriction_cleared;
    bool setup_snapshot_available;
    int64_t setup_activate_after;
    char setup_phase[32];
    char compatibility_status[32];
    char apply_status[48];
    char disable_reason[48];
    char setup_last_error[64];
    char environment_hos[32];
    char environment_atmosphere_version[32];
    char environment_model[32];
    bool environment_available;
    bool environment_atmosphere;
    bool recent_events_available;
    int recent_event_count;
    char recent_events[3][128];
    char recent_event_names[3][48];
    char recent_event_types[3][48];
    char recent_event_errors[3][48];
    char recent_event_details[3][96];
    char recent_event_request_ids[3][80];
    int64_t recent_event_timestamps[3];
    bool redemption_history_available;
    int redemption_history_count;
    int redemption_history_page;
    int redemption_focus_zone; /* 0 = list rows, 1 = footer buttons */
    int redemption_focus_index;
    bool redemption_detail_open;
    int redemption_detail_record_index;
    PtcRedemptionHistoryRecord redemption_history[PTC_REDEMPTION_HISTORY_MAX_RECORDS];
    bool activity_history_available;
    int activity_history_count;
    int activity_history_page;
    int activity_history_filter;
    bool activity_detail_open;
    int activity_detail_record_index;
    PtcActivityHistoryRecord activity_history[PTC_ACTIVITY_HISTORY_MAX_RECORDS];
    PtcResultForecastDay forecast[PTC_RESULT_FORECAST_DAYS];
    char forecast_rule_sources[PTC_RESULT_FORECAST_DAYS][32];
    bool forecast_available;
    int child_forecast_focus; /* 0 leaves the row, 1 to 7 select a forecast day. */
    uint16_t daily_buffer_minutes;
    bool daily_buffer_claimed;
    bool daily_buffer_available;
    char daily_buffer_reason[32];
    PtcScheduledOverride scheduled_override;
    PtcScheduledOverride draft_scheduled_override;
    PtcAutonomyPolicy autonomy_policy;
    PtcAutonomyPolicy draft_autonomy_policy;
    PtcDockPolicy dock_policy;
    PtcDockPolicy draft_dock_policy;
    bool dock_available;
    bool dock_status_available;
    bool dock_dirty;
    int dock_field_focus;
    bool eden_mode_controls;
    bool config_backup_ready;
    bool config_today_available;
    bool config_pin_available;
    bool config_needs_confirmation;
    uint16_t config_groups;
    int config_backup_tab;
    char config_metadata[128];
    char config_preview[512];
    bool dock_supported_available;
    bool dock_supported;
    char operation_mode[16];
    bool undocked_usage_available;
    int undocked_used_minutes;
    int undocked_remaining_minutes;
    bool dock_waived_today;
    bool dock_restriction_active;
    bool dock_unlimited_capped;
    uint16_t pending_dock_waiver_day;
    PtcEyeCarePolicy eye_care_policy;
    PtcEyeCarePolicy draft_eye_care_policy;
    char eye_care_phase[20];
    uint16_t eye_care_used_minutes;
    int eye_care_rest_remaining_seconds;
    uint64_t eye_care_break_id;
    uint64_t pending_eye_care_break_id;
    bool eye_care_unlimited_capped;
    bool daily_restriction_active;
    PtcBedtimePolicy bedtime_policy;
    PtcBedtimePolicy draft_bedtime_policy;
    PtcSchoolPolicy school_policy;
    PtcSchoolPolicy draft_school_policy;
    PtcSchoolStatus school_status;
    bool config_school_available;
    bool config_passcodes_available;
    bool school_dirty;
    bool school_edit_date;
    bool school_copy_active;
    uint8_t school_copy_days;
    int school_editor_day;
    int school_editor_field;
    PtcScheduleWindow school_pending_window;
    bool bedtime_status_available;
    bool bedtime_status_enabled;
    bool bedtime_active;
    bool bedtime_skipped;
    uint64_t bedtime_window_instance_id;
    uint16_t bedtime_start_day_index;
    uint16_t bedtime_start_minute;
    uint16_t bedtime_end_minute;
    char bedtime_source[32];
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
    char bedtime_skipped_source[32];
    bool bedtime_official_setting_confirmed;
    bool bedtime_overlay_verified;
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
    bool usage_latest_available;
    int activity_overlay_tab;
    int activity_focus_zone;
    int activity_focus_index;
    bool usage_history_available;
    int usage_history_range;
    int usage_history_selected_offset;
    int usage_timeline_selected_slot;
    uint16_t usage_history_today;
    struct {
        uint16_t day_index;
        bool total_known;
        bool direct_source;
        uint16_t total_minutes;
        bool timeline_available;
        uint32_t unattributed_seconds;
        uint16_t slot_seconds[PTC_USAGE_TIMELINE_SLOTS];
    } usage_days[PTC_USAGE_TIMELINE_MAX_DAYS];
    uint16_t day_index;
    char mode[24];
    char request_id[80];
    char command_name[64];
    char transport_label[64];
    char message[192];
    char feedback_detail[192];
    char result_status[24];
    char result_type[48];
    int setup_step;
    /* Local guide acknowledgements, independent of backend activation. */
    uint32_t setup_option_versions[PTC_UI_SETUP_OPTION_COUNT];
    unsigned setup_option_skipped;
    bool setup_options_loaded;
    bool setup_review_active;
    int setup_review_selection;
    bool setup_wizard_completed;
    bool setup_completion_known;
    bool setup_legacy_completed_candidate;
    bool setup_more;
    bool setup_time_help;
    int support_guide_page;
    int support_guide_focus_zone; /* 0 = 4 step tabs, 1 = retest, 2 = footer (prev/next/back) */
    int support_guide_focus_index;
    bool setup_pin_ready;
    bool parent_support_only;
    bool setup_activation_pending;
    int setup_focus;
    unsigned setup_issue_mask;
    int setup_issue_steps[PTC_UI_SETUP_ISSUE_COUNT];
    int setup_issue_codes[PTC_UI_SETUP_ISSUE_COUNT];
    int setup_shortcut_index;
    int setup_theme_index;
    bool setup_eye_care_enabled;
    bool setup_bedtime_enabled;
    PtcUiLanguagePreference language_preference;
    bool parent_export_succeeded;
    bool parent_export_html_written;
    uint64_t custom_shortcut_mask;
    bool custom_shortcut_enabled;
    uint64_t shortcut_draft_mask;
    bool shortcut_draft_enabled;
    bool shortcut_draft_show_hint;
    uint64_t captured_shortcut_mask;
    bool show_parent_shortcut_hint;
    bool reason_notifications_enabled;
    bool reason_overlay_preload_enabled;
    int reason_external_notifications;
    bool reason_app_muted;
    bool reason_detail_ready;
    bool reason_overlay_installed;
    bool reason_preload_supported;
    int reason_preload_state;
    int notification_preview;
    bool notification_checked;
    char reason_test_message[384];
    char reason_overlay_shortcut[96];
    char reason_manager_label[48];
    char custom_shortcut_label[96];
    char shortcut_draft_label[96];
    PtcUiOverlay overlay;
    PtcUiOverlay confirm_return_overlay;
    char confirm_return_title[64];
    char confirm_return_body[320];
    PtcUiOperation operation;
    int overlay_selection;
    /* 外观主题页的两组单选：草稿只用于预览，按 A 才把主题模式与设计风格一起保存。 */
    PtcUiThemePreference theme_draft_preference;
    PtcUiThemeStyle theme_draft_style;
    PtcUiThemePreference theme_saved_preference;
    PtcUiThemeStyle theme_saved_style;
    bool theme_draft_valid;
    uint16_t draft_minutes;
    bool today_limit_unlimited_draft;
    uint16_t minimum_minutes;
    uint16_t maximum_minutes;
    PtcDayRule draft_week[7];
    PtcDayRule current_week[7];
    bool weekly_baseline_available;
    bool weekly_dirty;
    int weekly_grid_slot;
    int weekly_last_day_slot;
    int weekly_leave_selection;
    bool today_override_present;
    bool today_override_cleared_in_session;
    PtcDayRule today_override_rule;
    bool holiday_enabled;
    bool draft_holiday_enabled;
    PtcDayRule holiday_rule;
    PtcDayRule draft_holiday_rule;
    PtcDayRule makeup_workday_rule;
    PtcDayRule draft_makeup_workday_rule;
    bool holiday_dirty;
    int holiday_leave_selection;
    bool calendar_covered;
    bool calendar_update_warning;
    const PtcHolidayCalendarSet *calendar;
    char calendar_option_id[PTC_CALENDAR_REGION_ID_SIZE];
    char calendar_region_name[PTC_CALENDAR_REGION_NAME_SIZE];
    bool calendar_builtin;
    int holiday_calendar_page;
    const PtcImportedCalendarYear *holiday_calendar_data;
    uint16_t holiday_calendar_year;
    bool holiday_calendar_has_previous_year;
    bool holiday_calendar_has_next_year;
    int holiday_last_rule;
    int calendar_manager_tab;
    int calendar_focus_zone; /* 0 = tabs, 1 = content, 2 = footer refresh */
    int calendar_focus_index;
    PtcUiCalendarFocus calendar_sources_focus;
    int calendar_update_status;
    bool calendar_check_on_startup;
    bool calendar_check_unavailable;
    int calendar_manager_count;
    int calendar_manager_selected;
    int calendar_manager_page;
    PtcUiCalendarRow calendar_manager_rows[96];
    PtcUiCalendarPreview calendar_region_preview;
    char calendar_preview_lines[12][144];
    int calendar_preview_count;
    char calendar_pending_file[81];
    char calendar_pending_sha256[65];
    char calendar_pending_option_id[17];
    char calendar_pending_catalog_sha256[65];
    bool bedtime_dirty;
    bool bedtime_switch_pending;
    bool bedtime_section_focused;
    bool bedtime_master_focused;
    int bedtime_editor_day;
    int bedtime_special_kind;
    PtcUiBedtimeTimeTarget bedtime_editor_time_target;
    int bedtime_bulk_target;
    uint64_t pending_bedtime_skip_instance_id;
    uint16_t pending_bedtime_skip_start_day_index;
    uint16_t pending_bedtime_skip_start_minute;
    uint16_t pending_bedtime_skip_end_minute;
    bool eye_care_dirty;
    int eye_care_field_focus;
    int album_restriction_state;
    bool album_backup_valid;
    char album_restriction_detail[160];
    char rule_source[32];
    int home_details_page;
    int home_details_entry_page;
    int home_details_focus;
    int day_decision_focus; /* 0 = guard principles, 1 = refresh, 2 = back */
    bool home_details_data_expanded;
    int home_details_scroll;
    bool home_details_refresh_failed;
    bool rules_dialog_open;
#ifdef PTC_UI_PREVIEW_ANIM_CLOCK_MS
    int home_details_preview_second;
#endif
    int forecast_detail_day_offset;
    int editor_index;
    char overlay_title[64];
    char overlay_body[320];
    bool confirm_hold_required;
    bool quota_refresh_failed;
    uint16_t confirm_hold_progress;
    PtcUiNumpadPurpose numpad_purpose;
    PtcUiOverlay numpad_return_overlay;
    PtcUiDateRangeTarget numpad_date_target;
    char numpad_text[9];
    int numpad_cursor;
    uint8_t numpad_max_digits;
    uint16_t numpad_minimum;
    uint16_t numpad_maximum;
    uint16_t numpad_current;
    bool numpad_replace_on_input;
    char duration_hours_text[6];
    char duration_minutes_text[6];
    PtcUiDurationField duration_field;
    bool duration_hours_replace_on_input;
    bool duration_minutes_replace_on_input;
    int8_t duration_scroll_dir;
    uint8_t duration_scroll_anim_ticks;
    uint8_t duration_step_feedback;
    char numpad_title[64];
    char numpad_guide[128];
    char numpad_error[96];
    bool numpad_code_masked;
    bool numpad_code_stick_mode;
    char pin_text[PTC_UI_PIN_MAX_DIGITS + 1];
    char pin_title[64];
    char pin_guide[192];
    char pin_error[96];
    bool pin_keyboard_mode;
    int pin_focus;
    char safety_hint[192];
    char auth_error_title[64];
    char auth_error_message[192];
    int auth_cooldown_seconds;
    bool auth_error_parent_entry;
    char pending_code[9];
    int code_grant_minutes;
    bool code_preview_after_available;
    int code_preview_after_minutes;
    int code_effective_add_minutes;
    bool code_preview_capped;
    bool code_preview_converts_unlimited;
    bool code_before_remaining_available;
    int code_before_remaining_minutes;
    bool code_before_unlimited;
    bool code_result_pending;
    bool code_result_failed;
    int64_t code_completed_at;
    bool code_actual_add_available;
    int code_actual_add_minutes;
    bool code_is_passcode;
    char code_passcode_label[PTC_PASSCODE_LABEL_SIZE];
    int code_passcode_used_count;
    int code_passcode_max_uses;
    int credential_kind;
    bool credential_revealed;
    bool credential_new_revealed;
    bool demo_secret_enabled;
    char credential_current[80];
    char credential_new[80];
    char pairing_base_url[PTC_PAIRING_BASE_URL_MAX_LEN + 1];
    char pending_pairing_base_url[PTC_PAIRING_BASE_URL_MAX_LEN + 1];
    char pairing_url[768];
    int grant_hub_mode;
    int grant_last_onetime_mode;
    int grant_date_mode; /* 0 = today, 1 = tomorrow, 2 = custom */
    uint16_t grant_target_day_index;
    uint8_t grant_offline_html_source; /* 0 = auto by language, 1 = GitHub, 2 = Gitee */
    uint16_t grant_minutes;
    uint16_t grant_max_minutes;
    uint16_t grant_day_index;
    bool grant_has_code;
    uint16_t grant_issued_minutes;
    bool grant_estimate_available;
    int grant_estimate_minutes;
    bool grant_estimate_capped;
    bool grant_estimate_unrestricted;
    int64_t grant_estimated_at;
    bool grant_status_refresh_failed;
    char grant_code[9];
    char grant_notice[192];
    PtcDailyPasscodeStore passcodes;
    bool passcodes_loaded;
    bool passcode_used_today[PTC_PASSCODE_MAX_COUNT];
    uint8_t passcode_used_count[PTC_PASSCODE_MAX_COUNT];
    int64_t passcode_used_at[PTC_PASSCODE_MAX_COUNT];
    bool passcodes_revealed;
    int passcode_selected_index;
    uint32_t passcode_pending_delete_id;
    PtcDailyPasscode passcode_draft;
    int passcode_editor_field;
    int passcode_validity_preset;
    char passcode_editor_error[128];
    char software_version[32];
    int update_status;
    int update_error;
    bool update_check_on_startup;
    bool update_stable_only;
    bool update_busy;
    bool update_exit_pending;
    bool update_requires_reboot;
    bool update_overlay_changed;
    unsigned update_received_kib;
    unsigned update_size_kib;
    unsigned update_source;
    char update_version[64];
    char update_installed_version[64];
    char update_notes[2048];
    bool update_notes_open;
    int update_notes_page;
    int update_backup_count;
    int update_backup_index;
    int update_backups_focus_zone; /* 0 = list, 1 = right detail buttons, 2 = footer buttons */
    int update_backups_focus_index;
    bool update_cleanup_failed;
    char update_backup_labels[16][192];
    char app_release_id[96];
    char backend_release_id[96];
    char hot_reload_detail[192];
    int hot_reload_status;
    bool hot_reload_capture_restart;
    PtcUiUpgradeFlowStage upgrade_flow_stage;
    int upgrade_flow_substep;
    bool upgrade_flow_from_hot_reload;
    bool upgrade_flow_reconfirm_context;
    char upgrade_flow_detail[192];
    char repository_url[128];
    char gitee_repository_url[128];
    char pwa_url[PTC_PAIRING_BASE_URL_MAX_LEN + 1];
    int software_info_qr_tab;
    int software_info_repo_source; /* 0 = GitHub, 1 = Gitee */
    int update_hub_tab; /* legacy compat; unified Version & Update page uses 0 */
    bool update_repo_qr_open;
    unsigned update_progress_stage; /* 1=verify/extract, 2=prepare/backup, 3=install, 4=recover */
    unsigned update_progress_step;
    unsigned update_progress_total;
    uint8_t qr_code[qrcodegen_BUFFER_LEN_MAX];
    PtcUiDiagnosticStatus diagnostic_status;
    char diagnostic_path[192];
    int overlay_open_frames;
    int64_t overlay_opened_at_ms;
    PtcUiOverlay previous_overlay;
    PtcUiOverlay closing_overlay;
    int64_t closing_started_ms;
    /* 绘制侧可见的弹层：打开时等于 overlay，关闭动画期间保持上一个弹层。 */
    PtcUiOverlay rendered_overlay;
    PtcUiParentPage last_parent_page;
    int64_t page_switched_at_ms;
    int displayed_remaining_minutes;
    int displayed_grant_minutes;
} PtcUiModel;

typedef struct {
    int held_samples;
    bool latched;
} PtcUiShortcutHoldState;

typedef struct {
    int64_t started_ms;
    bool holding;
    bool completed;
} PtcUiConfirmHoldState;

typedef struct {
    PtcDayRule rule;
    int count;
} PtcUiWeeklyBulkRuleCount;

typedef struct {
    int target_count;
    int changed_count;
    int unchanged_count;
    int rule_group_count;
    PtcUiWeeklyBulkRuleCount rule_groups[5];
} PtcUiWeeklyBulkStats;

typedef enum { PTC_UI_PLAN_SAVED, PTC_UI_PLAN_WEEKLY, PTC_UI_PLAN_HOLIDAY, PTC_UI_PLAN_SCHEDULED } PtcUiPlanKind;

#endif
