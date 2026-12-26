#include "ui_state.h"
#include "ui_layout.h"

PtcUiRect ptc_ui_version_update_tab_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){834 + index * 198, 120, 194, 38};
}

PtcUiRect ptc_ui_update_primary_rect(void)
{
    return (PtcUiRect){74, 444, 520, 50};
}

PtcUiRect ptc_ui_update_track_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){469 + index * 173, 562, 169, 34};
}

PtcUiRect ptc_ui_version_about_reload_rect(void)
{
    return (PtcUiRect){544, 456, 218, 44};
}

PtcUiRect ptc_ui_version_about_go_update_rect(void)
{
    return (PtcUiRect){54, 554, 730, 86};
}

PtcUiRect ptc_ui_update_check_footer_rect(void)
{
    return (PtcUiRect){310, 664, 210, 44};
}

PtcUiRect ptc_ui_update_repo_qr_button_rect(void)
{
    return (PtcUiRect){966, 120, 260, 38};
}

PtcUiRect ptc_ui_update_repo_qr_dialog_rect(void)
{
    return (PtcUiRect){310, 124, 660, 472};
}

PtcUiRect ptc_ui_update_repo_qr_source_rect(int index)
{
    PtcUiRect d = ptc_ui_update_repo_qr_dialog_rect();
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){d.x + 178 + index * 154, d.y + 72, 150, 32};
}

PtcUiRect ptc_ui_update_repo_qr_close_rect(void)
{
    PtcUiRect d = ptc_ui_update_repo_qr_dialog_rect();
    return (PtcUiRect){d.x + (d.w - 196) / 2, d.y + d.h - 58, 196, 40};
}

PtcUiRect ptc_ui_update_action_rect(int index)
{
    /* Situational primary CTA in Online Updates tab (0/1/5/6/7 share the primary button). */
    if (index == 0 || index == 1 || index == 5 || index == 6 || index == 7)
        return ptc_ui_update_primary_rect();
    /* Bottom row: 3 preference and maintenance cards (2: Auto check, 3: Release track, 4: Backups) */
    if (index == 2) return (PtcUiRect){54, 518, 378, 122};
    if (index == 3) return (PtcUiRect){451, 518, 378, 122};
    if (index == 4) return (PtcUiRect){848, 518, 378, 122};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_update_backup_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54, 206 + index * 106, 586, 94};
}

PtcUiRect ptc_ui_update_backup_action_rect(int index)
{
    if (index == 0) return (PtcUiRect){676, 574, 314, 46};
    if (index == 1) return (PtcUiRect){1002, 574, 204, 46};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_update_notes_rect(void) { return (PtcUiRect){1002, 194, 190, 30}; }

PtcUiRect ptc_ui_update_badge_rect(const PtcUiModel *model)
{
    (void)model;
    return (PtcUiRect){124, 80, 128, 20};
}
#include "ui_layout_internal.h"
#include "../ui_language.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../file_protocol.h"
#include "../../common/protocol/error_code.h"
#include "../../common/time/ptc_time.h"
#include "../../common/version.h"
#include "../../third_party/cjson/cJSON.h"

/*
 * Shared control geometry. These rects are the single source of truth for both
 * the renderer (ui_graphics.c) and touch hit-testing (ptc_ui_hit_test), so a
 * tap always lands on exactly the control that was drawn.
 */

#define PTC_UI_SCREEN_W 1280
#define PTC_UI_SCREEN_H 720
#define PTC_UI_DIALOG_BTN_W 210
#define PTC_UI_DIALOG_BTN_H 52

static int dialog_button_top(PtcUiRect dialog)
{
    return dialog.y + dialog.h - PTC_UI_DIALOG_BTN_H - 24;
}

PtcUiRect ptc_ui_child_submit_rect(void)
{
    PtcUiRect rect = {48, 596, 236, 48};
    return rect;
}

PtcUiRect ptc_ui_child_refresh_rect(void)
{
    PtcUiRect rect = {1044, 660, 188, 48};
    return rect;
}

PtcUiRect ptc_ui_child_buffer_rect(void)
{
    PtcUiRect rect = {296, 596, 256, 48};
    return rect;
}

PtcUiRect ptc_ui_child_status_rect(void)
{
    /* Parent entry sits at the far right of the bottom action row, bottom-aligned at y=644. */
    PtcUiRect rect = {1004, 596, 228, 48};
    return rect;
}

PtcUiRect ptc_ui_child_footer_rect(int index)
{
    static const int widths[] = {250, 500, 180};
    static const int xs[] = {54, 322, 840};
    PtcUiRect rect = {0, 660, 0, 48};
    if (index >= 0 && index < 3) {
        rect.x = xs[index];
        rect.w = widths[index];
    }
    return rect;
}

PtcUiRect ptc_ui_error_retry_rect(void)
{
    PtcUiRect rect = {294, 478, 320, 76};
    return rect;
}

PtcUiRect ptc_ui_error_back_rect(void)
{
    PtcUiRect rect = {666, 478, 320, 76};
    return rect;
}

PtcUiRect ptc_ui_setup_language_rect(int index)
{
    if (index < 0 || index > 3) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){74 + index * 286, 240, 274, 48};
}

PtcUiRect ptc_ui_setup_primary_rect(void) { return (PtcUiRect){946, 664, 280, 44}; }
PtcUiRect ptc_ui_setup_back_rect(void) { return (PtcUiRect){54, 664, 188, 44}; }
PtcUiRect ptc_ui_setup_skip_rect(void) { return (PtcUiRect){256, 664, 312, 44}; }
PtcUiRect ptc_ui_setup_review_rect(int index)
{
    switch (index) {
    case 0: return (PtcUiRect){54, 462, 576, 86};
    case 1: return (PtcUiRect){650, 462, 576, 86};
    case 2: return (PtcUiRect){54, 664, 248, 44};
    case 3: return (PtcUiRect){318, 664, 290, 44};
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}
PtcUiRect ptc_ui_setup_pin_rect(void) { return (PtcUiRect){74, 274, 538, 86}; }
PtcUiRect ptc_ui_setup_more_rect(void) { return (PtcUiRect){0, 0, 0, 0}; }
PtcUiRect ptc_ui_setup_notifications_rect(void) { return (PtcUiRect){668, 446, 538, 80}; }
PtcUiRect ptc_ui_setup_lan_remote_rect(void) { return (PtcUiRect){668, 536, 538, 84}; }
PtcUiRect ptc_ui_setup_shortcut_rect(void) { return (PtcUiRect){74, 514, 538, 54}; }
PtcUiRect ptc_ui_setup_time_help_rect(void) { return (PtcUiRect){74, 508, 644, 104}; }
PtcUiRect ptc_ui_setup_pctl_help_rect(void) { return (PtcUiRect){482, 418, 220, 44}; }
PtcUiRect ptc_ui_setup_theme_rect(int index)
{
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){74 + index * 184, 420, 170, 44};
}

PtcUiRect ptc_ui_setup_eye_care_rect(void)
{
    return (PtcUiRect){668, 266, 538, 80};
}

PtcUiRect ptc_ui_setup_bedtime_rect(void)
{
    return (PtcUiRect){668, 356, 538, 80};
}

PtcUiRect ptc_ui_notice_rect(void)
{
    return (PtcUiRect){806, 664, 420, 44};
}

bool ptc_ui_parent_footer_shortcuts(const PtcUiModel *model)
{
    return model->view == PTC_UI_PARENT && model->overlay == PTC_UI_OVERLAY_NONE &&
        (model->parent_page != PTC_UI_PARENT_PLAN || model->plan_page == PTC_UI_PLAN_PAGE_ROOT);
}

bool ptc_ui_parent_footer_feedback(const PtcUiModel *model)
{
    bool operation = ptc_ui_operation_feedback_visible(model);
    bool alert = ptc_ui_parent_status_alert_visible(model);
    if (alert && !operation) return true;
    PtcUiNoticeProjection notice;
    ptc_ui_project_notice(model, &notice);
    return notice.visible && (operation || !alert) &&
        !(model->parent_page == PTC_UI_PARENT_SUPPORT && model->diagnostic_status != PTC_UI_DIAGNOSTIC_IDLE);
}

bool ptc_ui_parent_footer_status_visible(const PtcUiModel *model)
{
    return ptc_ui_parent_status_alert_visible(model) && !ptc_ui_operation_feedback_visible(model);
}

PtcUiRect ptc_ui_notice_rect_for_model(const PtcUiModel *model)
{
    if (!model || !ptc_ui_parent_footer_shortcuts(model)) return ptc_ui_notice_rect();
    return (PtcUiRect){378, 664, 396, 44};
}

PtcUiRect ptc_ui_parent_status_footer_rect(const PtcUiModel *model)
{
    return ptc_ui_parent_footer_shortcuts(model) ?
        ptc_ui_notice_rect_for_model(model) : ptc_ui_parent_footer_rect(4);
}

PtcUiRect ptc_ui_notice_details_rect(void)
{
    return ptc_ui_notice_details_rect_for_model(NULL);
}

PtcUiRect ptc_ui_notice_details_rect_for_model(const PtcUiModel *model)
{
    PtcUiRect notice = ptc_ui_notice_rect_for_model(model);
    return (PtcUiRect){notice.x + notice.w - 82, notice.y + (notice.h - 28) / 2, 70, 28};
}

PtcUiRect ptc_ui_notice_status_icon_rect(int y)
{
    PtcUiRect notice = ptc_ui_notice_rect();
    (void)y;
    return (PtcUiRect){notice.x + 14, notice.y + (notice.h - 20) / 2, 20, 20};
}

PtcUiRect ptc_ui_notice_command_text_rect(int y, int height)
{
    /* The support-only command follows up to two lines of user feedback. */
    return (PtcUiRect){108, y + height - 28, 1094, 22};
}

PtcUiRect ptc_ui_time_status_bar_rect(void)
{
    return (PtcUiRect){754, 18, 472, 66};
}

PtcUiRect ptc_ui_header_language_rect(void)
{
    return (PtcUiRect){596, 28, 146, 36};
}

bool ptc_ui_header_language_visible(const PtcUiModel *model)
{
    if (!model || model->overlay != PTC_UI_OVERLAY_NONE) return false;
    if (model->view == PTC_UI_CHILD) return true;
    if (model->view == PTC_UI_PARENT) {
        if (model->parent_page == PTC_UI_PARENT_PLAN && model->plan_page != PTC_UI_PLAN_PAGE_ROOT) {
            return false;
        }
        return true;
    }
    return false;
}

PtcUiRect ptc_ui_time_status_bar_for_model(const PtcUiModel *model)
{
    PtcUiRect rect = ptc_ui_time_status_bar_rect();
    if (!model) return rect;
    if (ptc_ui_time_status_compact(model)) {
        rect.y = 28;
        rect.h = model->demo_secret_enabled ? 50 : 36;
        return rect;
    }
    bool policy = model->bedtime_policy.enabled || model->bedtime_status_enabled ||
        model->school_policy.enabled || model->school_status.enabled || model->school_status.current.active ||
        model->dock_policy.force_docked || model->dock_policy.undocked_limit_enabled;
    rect.h += (model->eye_care_policy.enabled ? 12 : 0) + (policy ? 16 : 0);
    /* 保持状态胶囊与顶部通栏底分界线(Y=104)之间至少留出 10px 舒适呼吸空间 (即底边缘不超过 Y=94) */
    if (rect.y + rect.h > 94) {
        rect.y = 94 - rect.h;
        if (rect.y < 6) rect.y = 6;
    }
    return rect;
}

bool ptc_ui_time_status_compact(const PtcUiModel *model)
{
    return model && model->overlay == PTC_UI_OVERLAY_NONE &&
        (model->view == PTC_UI_CHILD ||
         (model->view == PTC_UI_PARENT && model->parent_page == PTC_UI_PARENT_TODAY &&
          !model->parent_support_only));
}

PtcUiRect ptc_ui_parent_footer_details_rect(void)
{
    return (PtcUiRect){790, 664, 210, 44};
}

PtcUiRect ptc_ui_parent_footer_rules_rect(void)
{
    return (PtcUiRect){1016, 664, 210, 44};
}

PtcUiRect ptc_ui_parent_footer_rect(int index)
{
    static const int widths[] = {130, 130, 170, 130, 564};
    static const int xs[] = {54, 196, 338, 520, 662};
    PtcUiRect rect = {0, 664, 0, 44};
    if (index >= 0 && index < 5) {
        rect.x = xs[index];
        rect.w = widths[index];
    }
    return rect;
}

PtcUiRect ptc_ui_parent_subpage_footer_rect(int index)
{
    if (index == 0) return (PtcUiRect){54, 664, 170, 44};
    if (index == 1) return (PtcUiRect){236, 664, 130, 44};
    return (PtcUiRect){0, 664, 0, 44};
}

PtcUiRect ptc_ui_parent_tab_track_rect(void)
{
    return (PtcUiRect){54, 116, 1172, 44};
}

PtcUiRect ptc_ui_parent_shoulder_key_rect(int key)
{
    if (key == 0) return (PtcUiRect){66, 124, 34, 28}; /* L */
    return (PtcUiRect){1178, 124, 34, 28};              /* R */
}

PtcUiRect ptc_ui_parent_tab_rect(int index)
{
    PtcUiRect rect = {118 + index * 210, 120, 196, 36};
    return rect;
}

PtcUiRect ptc_ui_parent_shoulder_hit_rect(int key)
{
    PtcUiRect track = ptc_ui_parent_tab_track_rect();
    PtcUiRect tab = ptc_ui_parent_tab_rect(key == 0 ? 0 : PTC_UI_PARENT_PAGE_COUNT - 1);
    if (key == 0) return (PtcUiRect){track.x, track.y, tab.x - track.x - 2, track.h};
    int left = tab.x + tab.w + 2;
    return (PtcUiRect){left, track.y, track.x + track.w - left, track.h};
}

PtcUiRect ptc_ui_parent_card_rect(int index)
{
    int column = index % 2;
    int row = index / 2;
    PtcUiRect rect = {54 + column * 385, 176 + row * 136, 365, 120};
    return rect;
}

PtcUiRect ptc_ui_settings_card_rect(int index)
{
    /* Scheme A: 2 grouped rows x 3 cards on the left column (indices 0,2,4 = Security; 1,3,5 = Preferences). */
    int row = index % 2;
    int col = index / 2;
    if (index < 0 || index >= 6) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + col * 260, row == 0 ? 204 : 400, 248, 152};
}

PtcUiRect ptc_ui_settings_language_rect(void)
{
    return (PtcUiRect){54, 568, 378, 60};
}

PtcUiRect ptc_ui_settings_lan_rect(void)
{
    return (PtcUiRect){444, 568, 378, 60};
}

PtcUiRect ptc_ui_lan_remote_warning_rect(void)
{
    return (PtcUiRect){54, 168, 1172, 46};
}

PtcUiRect ptc_ui_lan_remote_action_rect(int index)
{
    if (index == PTC_UI_LAN_REMOTE_REFRESH) return ptc_ui_settings_page_footer_rect(1);
    if (index < 0 || index >= PTC_UI_LAN_REMOTE_ACTION_COUNT) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54, 224 + index * 66, 440, 58};
}

PtcUiRect ptc_ui_lan_remote_summary_rect(void)
{
    return (PtcUiRect){54, 488, 440, 148};
}

PtcUiRect ptc_ui_lan_remote_pairing_rect(void)
{
    return (PtcUiRect){510, 224, 716, 412};
}

PtcUiRect ptc_ui_lan_remote_qr_rect(void)
{
    PtcUiRect panel = ptc_ui_lan_remote_pairing_rect();
    return (PtcUiRect){panel.x + 20, panel.y + 52, 256, 256};
}

PtcUiRect ptc_ui_settings_help_cta_rect(void)
{
    return (PtcUiRect){860, 528, 346, 44};
}

PtcUiRect ptc_ui_notification_option_rect(int index)
{
    if (index < 0 || index >= PTC_UI_NOTIFICATION_OPTION_COUNT) return (PtcUiRect){0, 0, 0, 0};
    if (index == PTC_UI_NOTIFICATION_TOGGLE)
        return (PtcUiRect){54, 168, 1172, 74};
    return (PtcUiRect){index == PTC_UI_NOTIFICATION_PROBE ? 70 : 332, 586, 224, 44};
}

PtcUiRect ptc_ui_notification_preview_card_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 594, 252, 578, 310};
}

PtcUiRect ptc_ui_notification_preview_screen_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    /* Exact 16:9, centered above the instructions. */
    return (PtcUiRect){183 + index * 594, 290, 320, 180};
}

PtcUiRect ptc_ui_notification_preview_group_rect(void)
{
    return (PtcUiRect){54, 252, 1172, 310};
}

PtcUiRect ptc_ui_notification_preview_rect(void)
{
    return ptc_ui_notification_preview_screen_rect(0);
}

PtcUiRect ptc_ui_notification_preview_tab_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 594, 252, 578, 38};
}

PtcUiRect ptc_ui_notification_preload_rect(void)
{
    /* Interactive Stage-B opt-in pill in top-right of Card 1 (Detail overlay). */
    PtcUiRect card = ptc_ui_notification_preview_card_rect(0);
    return (PtcUiRect){card.x + card.w - 16 - 224, card.y + 8, 224, 26};
}

PtcUiRect ptc_ui_notification_info_rect(int index)
{
    if (index == 0) return (PtcUiRect){70, 478, 546, 76};
    if (index == 1) return (PtcUiRect){664, 478, 546, 76};
    if (index == 2) return (PtcUiRect){574, 582, 636, 52};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_notification_verification_rect(void)
{
    return (PtcUiRect){54, 572, 1172, 72};
}

PtcUiRect ptc_ui_software_info_qr_tab_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){826 + index * 188, 224, 188, 36};
}

PtcUiRect ptc_ui_software_info_repo_source_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){826 + index * 125, 466, 125, 30};
}

PtcUiRect ptc_ui_software_info_update_banner_rect(void)
{
    return ptc_ui_version_about_go_update_rect();
}

PtcUiRect ptc_ui_software_info_auto_check_rect(void)
{
    return (PtcUiRect){0, 0, 0, 0};
}

/* Scheme B orthogonal Grant & Pairing page:
   Top segmented bar splits One-Time Codes (mode 0/1/2) vs Recurring Codes (mode 3).
   All main panels end at y=644. */
int ptc_ui_grant_hub_active_mode(const PtcUiModel *model)
{
    if (!model) return 0;
    if (model->grant_hub_mode < 0 || model->grant_hub_mode > 3) return 0;
    return model->grant_hub_mode;
}

PtcUiRect ptc_ui_grant_type_shoulder_key_rect(int index)
{
    if (index == 0) return (PtcUiRect){62, 179, 34, 28};
    if (index == 1) return (PtcUiRect){1184, 179, 34, 28};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_grant_type_tab_rect(int index)
{
    if (index == 0) return (PtcUiRect){104, 176, 532, 34};
    if (index == 1) return (PtcUiRect){644, 176, 532, 34};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_grant_local_date_rect(int index)
{
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){518 + index * 130, 286, 122, 32};
}

PtcUiRect ptc_ui_grant_hub_mode_rect(int index)
{
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54, 224 + index * 112, 408, 102};
}

PtcUiRect ptc_ui_grant_aux_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 209, 562, 199, 82};
}

PtcUiRect ptc_ui_passcode_workbench_rect(void)
{
    return (PtcUiRect){54, 224, 1172, 420};
}

PtcUiRect ptc_ui_passcode_action_rect(int index)
{
    PtcUiRect panel = ptc_ui_passcode_workbench_rect();
    if (index == 0) return (PtcUiRect){panel.x + panel.w - 24 - 182 - 10 - 178, panel.y + 16, 178, 36}; /* reveal */
    if (index == 1) return (PtcUiRect){panel.x + panel.w - 24 - 182, panel.y + 16, 182, 36};            /* new */
    if (index == 2) return (PtcUiRect){panel.x + panel.w - 24 - 182 - 10 - 178 - 10 - 142, panel.y + 16, 142, 36}; /* history */
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_passcode_row_rect(int index)
{
    PtcUiRect panel = ptc_ui_passcode_workbench_rect();
    int col;
    int row;
    if (index < 0 || index >= (int)PTC_PASSCODE_MAX_COUNT) return (PtcUiRect){0, 0, 0, 0};
    col = index % 2;
    row = index / 2;
    return (PtcUiRect){panel.x + 24 + col * 570, panel.y + 66 + row * 74, 554, 66};
}

PtcUiRect ptc_ui_passcode_editor_field_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PASSCODE_EDITOR);
    int lx = dialog.x + 26;
    int cw = 636;
    int ix = lx + 12;
    int iw = cw - 24;          /* 612 */
    int label_col = 84;        /* 74px label + 10px gap */
    int track_x = ix + label_col;
    int track_w = iw - label_col; /* 528 */
    int half = (iw - 10) / 2;  /* 301 */
    int rx = lx + cw + 18;
    int rw = dialog.w - 52 - cw - 18; /* 354 */
    switch (index) {
    case 0: return (PtcUiRect){ix, dialog.y + 104, iw, 38};                  /* label */
    case 1: return (PtcUiRect){ix, dialog.y + 148, iw - 142, 38};            /* 8-digit code */
    case 6: return (PtcUiRect){ix + iw - 134, dialog.y + 148, 134, 38};      /* random code */
    case 2: return (PtcUiRect){track_x, dialog.y + 192, track_w, 36};        /* minutes preset row */
    case 8: return (PtcUiRect){track_x, dialog.y + 280, track_w, 38};        /* period kind track */
    case 9: return (PtcUiRect){ix, dialog.y + 326, half, 38};                /* max uses */
    case 10: return (PtcUiRect){ix + half + 10, dialog.y + 326, half, 38};   /* interval days */
    case 11: return (PtcUiRect){track_x, dialog.y + 372, track_w, 38};       /* day filter track */
    case 3: return (PtcUiRect){track_x, dialog.y + 458, track_w, 38};        /* validity preset track */
    case 4: return (PtcUiRect){ix, dialog.y + 502, half, 36};                /* start date */
    case 7: return (PtcUiRect){ix + half + 10, dialog.y + 502, half, 36};    /* valid days */
    case 5: return (PtcUiRect){ix, dialog.y + 544, iw, 34};                  /* enabled toggle */
    case 12: return (PtcUiRect){rx, dialog.y + 486, rw, 42};                 /* delete (edit mode) */
    case 13: return ptc_ui_confirm_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR);     /* save */
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}

PtcUiRect ptc_ui_passcode_editor_minute_chip_rect(int index)
{
    PtcUiRect row = ptc_ui_passcode_editor_field_rect(2);
    int gap = 6;
    int chip_w;
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    chip_w = (row.w - gap * 3) / 4;
    if (index == 3) {
        int x = row.x + 3 * (chip_w + gap);
        return (PtcUiRect){x, row.y, row.x + row.w - x, row.h};
    }
    return (PtcUiRect){row.x + index * (chip_w + gap), row.y, chip_w, row.h};
}

PtcUiRect ptc_ui_passcode_editor_period_rect(int index)
{
    PtcUiRect row = ptc_ui_passcode_editor_field_rect(8);
    int arrow_pad = 18;
    int inner_w = row.w - arrow_pad * 2;
    int gap = 5;
    int btn_w;
    if (index < 0 || index >= 5) return (PtcUiRect){0, 0, 0, 0};
    btn_w = (inner_w - gap * 4) / 5;
    return (PtcUiRect){row.x + arrow_pad + index * (btn_w + gap), row.y + 3, btn_w, row.h - 6};
}

PtcUiRect ptc_ui_passcode_editor_day_filter_rect(int index)
{
    PtcUiRect row = ptc_ui_passcode_editor_field_rect(11);
    int arrow_pad = 18;
    int inner_w = row.w - arrow_pad * 2;
    int gap = 6;
    int btn_w;
    if (index < 0 || index >= 3) return (PtcUiRect){0, 0, 0, 0};
    btn_w = (inner_w - gap * 2) / 3;
    return (PtcUiRect){row.x + arrow_pad + index * (btn_w + gap), row.y + 3, btn_w, row.h - 6};
}

PtcUiRect ptc_ui_passcode_editor_preset_rect(int index)
{
    PtcUiRect row = ptc_ui_passcode_editor_field_rect(3);
    int arrow_pad = 18;
    int inner_w = row.w - arrow_pad * 2;
    int gap = 5;
    int btn_w;
    if (index < 0 || index >= 5) return (PtcUiRect){0, 0, 0, 0};
    btn_w = (inner_w - gap * 4) / 5;
    return (PtcUiRect){row.x + arrow_pad + index * (btn_w + gap), row.y + 3, btn_w, row.h - 6};
}

PtcUiRect ptc_ui_passcode_editor_delete_rect(void)
{
    return ptc_ui_passcode_editor_field_rect(12);
}

PtcUiRect ptc_ui_numpad_mode_toggle_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_NUMPAD);
    if (index == 0) return (PtcUiRect){dialog.x + 34, dialog.y + 212, 278, 28};
    if (index == 1) return (PtcUiRect){dialog.x + 326, dialog.y + 212, 278, 28};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_grant_preset_rect(int index)
{
    if (index < 0 || index >= 5) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){518 + index * 78, 328, 70, 34};
}

uint16_t ptc_ui_grant_preset_minutes(int index)
{
    static const uint16_t PRESETS[5] = {15, 30, 45, 60, 120};
    return (index >= 0 && index < 5) ? PRESETS[index] : 30;
}

PtcUiRect ptc_ui_qr_export_rect(void)
{
    return (PtcUiRect){952, 582, 250, 46};
}

PtcUiRect ptc_ui_qr_reveal_rect(void)
{
    return (PtcUiRect){942, 578, 260, 46};
}

PtcUiRect ptc_ui_grant_offline_qr_card_rect(void)
{
    PtcUiRect panel = ptc_ui_qr_panel_rect(1);
    return (PtcUiRect){panel.x + panel.w - 24 - 250, panel.y + 56, 250, 284};
}

PtcUiRect ptc_ui_grant_offline_source_rect(int index)
{
    PtcUiRect card = ptc_ui_grant_offline_qr_card_rect();
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){card.x + 14 + index * 111, card.y + 34, 111, 26};
}

PtcUiRect ptc_ui_grant_offline_qr_rect(void)
{
    PtcUiRect card = ptc_ui_grant_offline_qr_card_rect();
    return (PtcUiRect){card.x + (card.w - 148) / 2, card.y + 68, 148, 148};
}

int ptc_ui_grant_offline_html_source(const PtcUiModel *model)
{
    if (model && model->grant_offline_html_source == 1u) return 0; /* GitHub */
    if (model && model->grant_offline_html_source == 2u) return 1; /* Gitee */
    return (ptc_ui_language_get_resolved() == PTC_UI_LANGUAGE_ENGLISH) ? 0 : 1;
}

const char *ptc_ui_grant_offline_html_url(const PtcUiModel *model)
{
    return ptc_ui_grant_offline_html_source(model) == 1
        ? PLAYWISE_GITEE_OFFLINE_HTML_URL
        : PLAYWISE_GITHUB_OFFLINE_HTML_URL;
}

/* Panel 0 = left navigation column, panel 1 = right focused workbench. */
PtcUiRect ptc_ui_qr_panel_rect(int index)
{
    if (index == 0) return (PtcUiRect){54, 224, 408, 420};
    if (index == 1) return (PtcUiRect){480, 224, 746, 420};
    return (PtcUiRect){0, 0, 0, 0};
}

/* Fixed white QR canvas (quiet zone included) inside the right workbench. */
PtcUiRect ptc_ui_qr_code_rect(void)
{
    PtcUiRect panel = ptc_ui_qr_panel_rect(1);
    return (PtcUiRect){panel.x + 24, panel.y + 58, 236, 236};
}

PtcUiRect ptc_ui_qr_address_rect(void)
{
    PtcUiRect panel = ptc_ui_qr_panel_rect(1);
    return (PtcUiRect){panel.x + 278, panel.y + 176, panel.w - 302, 84};
}

PtcUiRect ptc_ui_qr_warning_rect(void)
{
    PtcUiRect panel = ptc_ui_qr_panel_rect(1);
    return (PtcUiRect){panel.x + 278, panel.y + 268, panel.w - 302, 54};
}

/* Safety & preferences secondary pages: full-page shell with the same footer
   anchors as the time-plan sub-pages. */
PtcUiRect ptc_ui_settings_page_back_rect(void)
{
    return (PtcUiRect){54, 664, 230, 44};
}

PtcUiRect ptc_ui_settings_page_primary_rect(void)
{
    return (PtcUiRect){1026, 664, 200, 44};
}

PtcUiRect ptc_ui_settings_page_footer_rect(int index)
{
    if (index == 0) return ptc_ui_settings_page_back_rect();
    if (index == 1) return (PtcUiRect){300, 664, 150, 44};
    if (index == 2) return (PtcUiRect){466, 664, 150, 44};
    if (index == 3) return ptc_ui_settings_page_primary_rect();
    return (PtcUiRect){0, 664, 0, 44};
}

void ptc_ui_format_home_remaining(const PtcUiModel *model, int64_t now, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    if (!model || !model->status_loaded) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_AWAITING_REFRESH));
    else if (!ptc_ui_status_is_fresh(model, now))
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM));
    else if (model->bedtime_active && !model->bedtime_skipped)
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_BEDTIME_ACTIVE));
    else if (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0)
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_RESTING));
    else if (model->dock_restriction_active)
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_DOCK_BLOCKED));
    else if (model->blocked_today == 1 || model->restricted_now == 1)
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PLAY_BLOCKED));
    else ptc_ui_format_quota_remaining(model, out, out_size);
}

bool ptc_ui_home_remaining_minutes(const PtcUiModel *model, int64_t now, int *minutes)
{
    if (!model || !minutes || !model->status_loaded || !ptc_ui_status_is_fresh(model, now) ||
        (model->bedtime_active && !model->bedtime_skipped) ||
        (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0) ||
        model->dock_restriction_active ||
        model->blocked_today == 1 || model->restricted_now == 1 ||
        model->unrestricted_today == 1 || (model->eye_care_unlimited_capped || model->dock_unlimited_capped) ||
        !model->remaining_available ||
        model->remaining_minutes < 0)
        return false;
    *minutes = model->remaining_minutes;
    return true;
}

void ptc_ui_format_home_total_value(const PtcUiModel *model, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    /* Only the backend's current-day forecast supplies the displayed total;
       do not reconstruct it from remaining time or consumption estimates. */
    if (!model || !model->status_loaded) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PENDING));
    else if (model->unrestricted_today == 1 || (model->eye_care_unlimited_capped || model->dock_unlimited_capped))
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_ADJUST_BADGE_UNLIMITED));
    else if (model->forecast_available && model->forecast[0].day_index == model->day_index &&
             model->forecast[0].mode == PTC_RULE_MODE_LIMIT)
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_U_MIN), (unsigned int)model->forecast[0].minutes);
    else snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_UNAVAILABLE));
}

void ptc_ui_format_home_total(const PtcUiModel *model, char *out, size_t out_size)
{
    char value[64];
    if (!out || out_size == 0) return;
    ptc_ui_format_home_total_value(model, value, sizeof(value));
    snprintf(out, out_size, ptc_ui_text(PTC_UI_T_DAILY_QUOTA_S), value);
}

PtcUiRect ptc_ui_home_summary_rect(bool parent)
{
    return parent ? (PtcUiRect){48, 176, 412, 452} : (PtcUiRect){48, 116, 1184, 468};
}

/* Batch 7 Plan A: Full-width today projection hero (276px) + 12px gap + 7-day calendar (180px)
 * + 12px gap + subtle single-row action strip (48px), sharing the bottom edge at y=644. */
PtcUiRect ptc_ui_child_hero_rect(void)
{
    PtcUiRect box = ptc_ui_home_summary_rect(false);
    return (PtcUiRect){box.x, box.y, box.w, 276};
}

PtcUiRect ptc_ui_child_forecast_rect(void)
{
    PtcUiRect box = ptc_ui_home_summary_rect(false);
    return (PtcUiRect){box.x, box.y + 288, box.w, 180};
}

PtcUiRect ptc_ui_child_forecast_day_rect(int offset, int count)
{
    PtcUiRect panel = ptc_ui_child_forecast_rect();
    int width = 156, gap = 10;
    return (PtcUiRect){panel.x + 16 + offset * (width + gap), panel.y + 38,
        count * (width + gap) - gap, panel.h - 48};
}

PtcUiRect ptc_ui_child_balance_rect(void)
{
    PtcUiRect hero = ptc_ui_child_hero_rect();
    return (PtcUiRect){hero.x, hero.y + 174, 316, hero.h - 174};
}

PtcUiRect ptc_ui_child_guard_rect(int index)
{
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    PtcUiRect hero = ptc_ui_child_hero_rect();
    return (PtcUiRect){hero.x + 338 + index * 188, hero.y + hero.h - 36, 180, 24};
}

PtcUiRect ptc_ui_child_action_rect(int index)
{
    if (index == 0) return ptc_ui_child_submit_rect();
    if (index == 1) return ptc_ui_child_buffer_rect();
    if (index == 2) return ptc_ui_home_details_rect(false);
    if (index == 3) return ptc_ui_child_status_rect();
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiHitKind ptc_ui_child_action_kind(int index)
{
    static const PtcUiHitKind actions[] = {PTC_UI_HIT_CHILD_SUBMIT_CODE, PTC_UI_HIT_CHILD_BUFFER,
        PTC_UI_HIT_HOME_DETAILS, PTC_UI_HIT_CHILD_PARENT};
    if (index < 0 || index >= (int)(sizeof(actions) / sizeof(actions[0]))) return PTC_UI_HIT_NONE;
    return actions[index];
}

PtcUiRect ptc_ui_today_card_rect(int index)
{
    if (index < 0 || index >= 8) return (PtcUiRect){0, 0, 0, 0};
    if (index == 1) return (PtcUiRect){492, 204, 740, 90};
    if (index == 0 || index == 2 || index == 3) {
        int column = index == 0 ? 0 : index - 1;
        return (PtcUiRect){492 + column * 250, 304, 240, 90};
    }
    if (index == 6) return (PtcUiRect){492, 444, 360, 82};
    if (index == 4) return (PtcUiRect){872, 444, 360, 82};
    if (index == 5) return (PtcUiRect){492, 536, 360, 82};
    return (PtcUiRect){872, 536, 360, 82};
}

PtcUiRect ptc_ui_plan_card_rect(int index)
{
    /* Two 24px priority gaps align the last quota card with the fourth parallel card. */
    if (index >= 0 && index < 3) return (PtcUiRect){54, 212 + index * 144, 365, 120};
    if (index >= 3 && index <= 6) return (PtcUiRect){439, 212 + (index - 3) * 106, 365, 90};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_forecast_day_row_rect(int index)
{
    if (index < 0 || index >= 7) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){834, 210 + index * 51, 382, 44};
}

PtcUiRect ptc_ui_block_primary_track_rect(void)
{
    return (PtcUiRect){658, 116, 568, 44};
}

PtcUiRect ptc_ui_block_shoulder_key_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){668 + index * 514, 124, 34, 28};
}

PtcUiRect ptc_ui_block_primary_tab_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){710 + index * 236, 120, 228, 36};
}

PtcUiRect ptc_ui_bedtime_sub_shoulder_key_rect(int index)
{
    if (index == 0) return (PtcUiRect){420, 182, 34, 28};
    if (index == 1) return (PtcUiRect){782, 182, 34, 28};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_bedtime_section_rect(int index)
{
    if (index == PTC_UI_BEDTIME_SCHOOL) return ptc_ui_block_primary_tab_rect(1);
    if (index < 0 || index > PTC_UI_BEDTIME_SCHEDULED) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){460 + index * 106, 176, 102, 40};
}

PtcUiRect ptc_ui_bedtime_inline_editor_rect(void)
{
    return (PtcUiRect){54, 354, 768, 278};
}

PtcUiRect ptc_ui_bedtime_inline_timeline_rect(void)
{
    return (PtcUiRect){70, 416, 736, 30};
}

bool ptc_ui_school_field_visible(const PtcUiModel *model, int field)
{
    if (field == PTC_UI_SCHOOL_EDIT_DATE)
        return model->draft_school_policy.date_mode == PTC_BEDTIME_OVERRIDE_CUSTOM || model->school_edit_date;
    if (field == PTC_UI_SCHOOL_DATE_START || field == PTC_UI_SCHOOL_DATE_LENGTH)
        return model->draft_school_policy.date_mode != PTC_BEDTIME_OVERRIDE_INHERIT;
    if (field < PTC_UI_SCHOOL_TIME_FIRST || field > PTC_UI_SCHOOL_TIME_LAST)
        return field >= 0 && field < PTC_UI_SCHOOL_FIELD_COUNT;
    unsigned weekday = (unsigned)model->school_editor_day % 7u;
    const PtcSchoolDay *day = model->school_edit_date ? &model->draft_school_policy.date_windows :
        &model->draft_school_policy.week[weekday];
    unsigned part = (unsigned)(field - PTC_UI_SCHOOL_TIME_FIRST);
    return part / 3u < day->count || (part / 3u == day->count && part % 3u == 0);
}

PtcUiRect ptc_ui_school_field_rect(const PtcUiModel *model, int field)
{
    PtcUiRect rect = ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_SCHOOL, field);
    if (field == PTC_UI_SCHOOL_COPY && !ptc_ui_school_field_visible(model, PTC_UI_SCHOOL_EDIT_DATE))
        rect.x = ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_SCHOOL, PTC_UI_SCHOOL_EDIT_DATE).x;
    return rect;
}

PtcUiRect ptc_ui_bedtime_field_rect(int section, int index)
{
    if (section == PTC_UI_BEDTIME_SCHOOL) {
        if (index >= 0 && index <= PTC_UI_SCHOOL_DAY_LAST) {
            int slot = (index == 0 ? 6 : index - 1);
            return (PtcUiRect){54 + slot * 111, 232, 102, 82};
        }
        if (index >= PTC_UI_SCHOOL_TIME_FIRST && index <= PTC_UI_SCHOOL_TIME_LAST) {
            int part = index - PTC_UI_SCHOOL_TIME_FIRST;
            int row = part / 3;
            int col = part % 3;
            int y = 442 + row * 58;
            if (col == 0) return (PtcUiRect){124, y, 250, 46};
            if (col == 1) return (PtcUiRect){402, y, 250, 46};
            return (PtcUiRect){666, y, 138, 46};
        }
        switch (index) {
        case PTC_UI_SCHOOL_ENABLE: return (PtcUiRect){54, 172, 768, 48};
        case PTC_UI_SCHOOL_COPY: return (PtcUiRect){446, 334, 174, 36};
        case PTC_UI_SCHOOL_EDIT_DATE: return (PtcUiRect){630, 334, 176, 36};
        case PTC_UI_SCHOOL_HOLIDAYS: return (PtcUiRect){854, 208, 356, 46};
        case PTC_UI_SCHOOL_DATE_MODE: return (PtcUiRect){854, 264, 356, 38};
        case PTC_UI_SCHOOL_DATE_START: return (PtcUiRect){854, 312, 172, 50};
        case PTC_UI_SCHOOL_DATE_LENGTH: return (PtcUiRect){1038, 312, 172, 50};
        case PTC_UI_SCHOOL_SKIP: return (PtcUiRect){854, 518, 172, 36};
        case PTC_UI_SCHOOL_UNSKIP: return (PtcUiRect){1038, 518, 172, 36};
        case PTC_UI_SCHOOL_DISCARD: return (PtcUiRect){838, 578, 180, 54};
        case PTC_UI_SCHOOL_SAVE: return (PtcUiRect){1030, 578, 196, 54};
        case PTC_UI_SCHOOL_CALENDAR: return (PtcUiRect){1086, 178, 124, 26};
        default: return (PtcUiRect){0, 0, 0, 0};
        }
    }
    if (section == PTC_UI_BEDTIME_WEEKLY) {
        if (index >= 0 && index < 7) return (PtcUiRect){54 + index * 111, 232, 102, 110};
        if (index == 11) return (PtcUiRect){420, 366, 112, 36};
        if (index == 7) return (PtcUiRect){540, 366, 130, 36};
        if (index == 8) return (PtcUiRect){678, 366, 128, 36};
        if (index == 12) return (PtcUiRect){70, 478, 362, 60};
        if (index == 13) return (PtcUiRect){444, 478, 362, 60};
        if (index >= 14 && index <= 18) return (PtcUiRect){70 + (index - 14) * 149, 552, 141, 62};
        if (index == 9) return (PtcUiRect){838, 578, 180, 54};
        if (index == 10) return (PtcUiRect){1030, 578, 196, 54};
        if (index == 19) return ptc_ui_bedtime_manage_rect(0);
        if (index == 20) return ptc_ui_bedtime_manage_rect(1);
    } else if (section == PTC_UI_BEDTIME_CALENDAR) {
        if (index == 0) return (PtcUiRect){54, 228, 768, 66};
        if (index == 1) return (PtcUiRect){54, 308, 376, 240};
        if (index == 2) return (PtcUiRect){446, 308, 376, 240};
        if (index == 3) return (PtcUiRect){838, 578, 180, 54};
        if (index == 4) return (PtcUiRect){1030, 578, 196, 54};
        if (index == PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD) return (PtcUiRect){588, 574, 218, 44};
        if (index == 6) return ptc_ui_bedtime_manage_rect(0);
        if (index == 7) return ptc_ui_bedtime_manage_rect(1);
    } else if (section == PTC_UI_BEDTIME_SCHEDULED) {
        if (index == 0) return (PtcUiRect){68, 240, 740, 48};
        if (index == 1) return (PtcUiRect){68, 338, 362, 56};
        if (index == 2) return (PtcUiRect){446, 338, 362, 56};
        if (index == 3) return (PtcUiRect){54, 418, 768, 134};
        if (index == 4) return (PtcUiRect){838, 578, 180, 54};
        if (index == 5) return (PtcUiRect){1030, 578, 196, 54};
        if (index == 6) return ptc_ui_bedtime_manage_rect(0);
        if (index == 7) return ptc_ui_bedtime_manage_rect(1);
    }
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_bedtime_master_switch_rect(void)
{
    return (PtcUiRect){54, 172, 348, 48};
}

PtcUiRect ptc_ui_eye_care_page_master_rect(void)
{
    return (PtcUiRect){54, 174, 748, 66};
}

PtcUiRect ptc_ui_eye_care_play_preset_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){296 + index * 62, 274, 56, 34};
}

PtcUiRect ptc_ui_eye_care_play_dec_rect(void)
{
    return (PtcUiRect){554, 274, 36, 34};
}

PtcUiRect ptc_ui_eye_care_play_value_rect(void)
{
    return (PtcUiRect){596, 274, 134, 34};
}

PtcUiRect ptc_ui_eye_care_play_inc_rect(void)
{
    return (PtcUiRect){736, 274, 36, 34};
}

PtcUiRect ptc_ui_eye_care_rest_preset_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){296 + index * 62, 344, 56, 34};
}

PtcUiRect ptc_ui_eye_care_rest_dec_rect(void)
{
    return (PtcUiRect){554, 344, 36, 34};
}

PtcUiRect ptc_ui_eye_care_rest_value_rect(void)
{
    return (PtcUiRect){596, 344, 134, 34};
}

PtcUiRect ptc_ui_eye_care_rest_inc_rect(void)
{
    return (PtcUiRect){736, 344, 36, 34};
}

PtcUiRect ptc_ui_eye_care_page_rules_rect(void)
{
    return (PtcUiRect){646, 422, 140, 32};
}

PtcUiRect ptc_ui_eye_care_page_discard_rect(void)
{
    return (PtcUiRect){818, 582, 188, 54};
}

PtcUiRect ptc_ui_eye_care_page_save_rect(void)
{
    return (PtcUiRect){1018, 582, 208, 54};
}

PtcUiRect ptc_ui_eye_care_page_skip_rect(void)
{
    return (PtcUiRect){846, 424, 352, 52};
}

PtcUiRect ptc_ui_bedtime_manage_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){854 + index * 184, 434, 172, 44};
}

PtcUiRect ptc_ui_bedtime_overlay_field_rect(PtcUiOverlay overlay, int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    if ((overlay != PTC_UI_OVERLAY_BEDTIME_WINDOW &&
         overlay != PTC_UI_OVERLAY_BEDTIME_SPECIAL) || index < 0 || index >= 3)
        return (PtcUiRect){0, 0, 0, 0};
    /* Reserve two measured header lines, including the longer English guide. */
    if (index == 0) return (PtcUiRect){dialog.x + 44, dialog.y + 130, dialog.w - 88, 58};
    return (PtcUiRect){dialog.x + 44 + (index - 1) * ((dialog.w - 100) / 2 + 12),
        dialog.y + 202, (dialog.w - 100) / 2, 66};
}

PtcUiRect ptc_ui_bedtime_timeline_rect(PtcUiOverlay overlay)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    if (overlay != PTC_UI_OVERLAY_BEDTIME_WINDOW &&
        overlay != PTC_UI_OVERLAY_BEDTIME_SPECIAL)
        return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){dialog.x + 44, dialog.y + 292, dialog.w - 88, 32};
}

PtcUiRect ptc_ui_bedtime_preset_rect(PtcUiOverlay overlay, int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    int gap = 8;
    int width;
    if ((overlay != PTC_UI_OVERLAY_BEDTIME_WINDOW &&
         overlay != PTC_UI_OVERLAY_BEDTIME_SPECIAL) || index < 0 || index >= 5)
        return (PtcUiRect){0, 0, 0, 0};
    width = (dialog.w - 88 - gap * 4) / 5;
    return (PtcUiRect){dialog.x + 44 + index * (width + gap), dialog.y + 378, width, 42};
}

PtcUiRect ptc_ui_home_details_rect(bool parent)
{
    return parent ? ptc_ui_parent_footer_details_rect() : (PtcUiRect){564, 596, 212, 48};
}

PtcUiRect ptc_ui_home_rules_rect(void)
{
    PtcUiRect box = ptc_ui_home_summary_rect(true);
    return (PtcUiRect){box.x + box.w - 24 - 144, box.y + 14, 144, 32};
}

PtcUiRect ptc_ui_today_quota_card_rect(void)
{
    PtcUiRect box = ptc_ui_home_summary_rect(true);
    return (PtcUiRect){box.x + 22, box.y + 154, box.w - 44, 52};
}

PtcUiRect ptc_ui_day_decision_refresh_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_DAY_DECISION);
    return (PtcUiRect){dialog.x + dialog.w - 28 - PTC_UI_DIALOG_BTN_W - 16 - 160, dialog_button_top(dialog), 160, PTC_UI_DIALOG_BTN_H};
}

PtcUiRect ptc_ui_day_decision_prev_rect(void)
{
    return (PtcUiRect){624, 66, 44, 30};
}

PtcUiRect ptc_ui_day_decision_next_rect(void)
{
    return (PtcUiRect){852, 66, 44, 30};
}

PtcUiRect ptc_ui_home_details_body_rect(void) { return (PtcUiRect){40, 72, 1200, 552}; }

/* 孩子区使用详情顶部的导读条。它不是控件，只是把阅读顺序和“三条规则各自独立”
 * 固定成一条可被预览与布局测试核对的矩形，避免绘制端再各写一套坐标。 */
PtcUiRect ptc_ui_home_details_guide_rect(void) { return (PtcUiRect){40, 72, 1200, 32}; }

PtcUiRect ptc_ui_today_details_panel_rect(const PtcUiModel *model, int index)
{
    bool child = model && model->view == PTC_UI_CHILD;
    switch (index) {
    case 0: return (PtcUiRect){40, child ? 112 : 72, 736, 70};
    case 1: return (PtcUiRect){40, child ? 194 : 154, 736, child ? 164 : 184};
    case 2: return (PtcUiRect){40, child ? 370 : 350, 736, child ? 246 : 266};
    case 3: return (PtcUiRect){796, child ? 112 : 72, 444, 148};
    case 4: return (PtcUiRect){796, child ? 272 : 232, 444, child ? 256 : 296};
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}

PtcUiRect ptc_ui_today_details_event_rect(const PtcUiModel *model, int index)
{
    PtcUiRect panel = ptc_ui_today_details_panel_rect(model, 2);
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){panel.x + 20 + index * 236, panel.y + 122, 224, 68};
}

PtcUiRect ptc_ui_rules_independent_tip_rect(const PtcUiModel *model)
{
    if (model && model->overlay == PTC_UI_OVERLAY_DAY_DECISION)
        return (PtcUiRect){124, 354, 1032, 26};
    return (PtcUiRect){1054, 88, 170, 38};
}

PtcUiRect ptc_ui_rules_dialog_rect(void)
{
    return (PtcUiRect){140, 80, 1000, 560};
}

PtcUiRect ptc_ui_rules_dialog_close_rect(void)
{
    return (PtcUiRect){140 + (1000 - 220) / 2, 80 + 560 - 58, 220, 44};
}

PtcUiRect ptc_ui_home_details_action_rect(const PtcUiModel *model, int index)
{
    if (!model) return (PtcUiRect){0, 0, 0, 0};
    if (index == 1) return (PtcUiRect){276, 628, 170, 44};
    if (index == 2) return (PtcUiRect){40, 628, 220, 44};
    if (index == 0) {
        if (model->home_details_page == 0) {
            return (PtcUiRect){796, 540, 444, 76};
        }
        if (model->home_details_page == 1) return ptc_ui_rules_independent_tip_rect(model);
    }
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_home_details_data_rect(const PtcUiModel *model, int index)
{
    (void)model;
    (void)index;
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_advanced_back_rect(void)
{
    return (PtcUiRect){54, 120, 192, 38};
}

PtcUiRect ptc_ui_support_card_rect(int index)
{
    int column;
    int row;
    if (index < 0 || index >= 6) return (PtcUiRect){0, 0, 0, 0};
    column = index % 2;
    row = index / 2;
    return (PtcUiRect){54 + column * 385, 176 + row * 136, 365, 120};
}

PtcUiRect ptc_ui_holiday_card_rect(int index)
{
    switch (index) {
    case 0: return (PtcUiRect){54, 176, 396, 124};
    case 1: return (PtcUiRect){482, 214, 728, 76};
    case 2: return (PtcUiRect){482, 300, 728, 76};
    case 4: return (PtcUiRect){730, 586, 220, 48};
    case 5: return (PtcUiRect){966, 586, 260, 48};
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}

PtcUiRect ptc_ui_holiday_calendar_rect(void)
{
    return (PtcUiRect){70, 514, 364, 48};
}

PtcUiRect ptc_ui_holiday_manage_rect(void)
{
    return (PtcUiRect){70, 514, 364, 48};
}

PtcUiRect ptc_ui_calendar_manager_tab_rect(int index)
{
    if (index < 0 || index > 2) return (PtcUiRect){0, 0, 0, 0};
    PtcUiRect track = ptc_ui_calendar_manager_track_rect();
    return (PtcUiRect){track.x + 54 + index * 184, track.y + 4, 182, track.h - 8};
}

PtcUiRect ptc_ui_calendar_manager_track_rect(void)
{
    return (PtcUiRect){568, 116, 658, 44};
}

PtcUiRect ptc_ui_calendar_manager_shoulder_rect(int direction)
{
    PtcUiRect track = ptc_ui_calendar_manager_track_rect();
    return (PtcUiRect){track.x + (direction < 0 ? 6 : track.w - 46), track.y + 5, 40, 34};
}

PtcUiRect ptc_ui_calendar_manager_back_rect(void)
{
    return ptc_ui_advanced_back_rect();
}

PtcUiRect ptc_ui_calendar_manager_row_rect(int index)
{
    if (index < 0 || index >= PTC_UI_CALENDAR_REGION_PAGE_SIZE) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){68, 214 + index * 62, 414, 56};
}

PtcUiRect ptc_ui_calendar_import_row_rect(int index)
{
    if (index < 0 || index >= PTC_UI_CALENDAR_IMPORT_PAGE_SIZE) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){612, 232 + index * 50, 598, 44};
}

PtcUiRect ptc_ui_calendar_manager_nav_rect(int tab, PtcUiCalendarAction action)
{
    if (action == PTC_UI_CALENDAR_BACK) return ptc_ui_settings_page_back_rect();
    if (action == PTC_UI_CALENDAR_REFRESH) return ptc_ui_settings_page_footer_rect(1);
    if (action == PTC_UI_CALENDAR_PREV_PAGE || action == PTC_UI_CALENDAR_NEXT_PAGE) {
        bool next = action == PTC_UI_CALENDAR_NEXT_PAGE;
        if (tab == 0) return (PtcUiRect){next ? 1104 : 774, 185, 106, 42};
        if (tab == 1) return (PtcUiRect){next ? 376 : 68, 590, 106, 34};
        return (PtcUiRect){next ? 1104 : 612, 438, 106, 34};
    }
    if (tab == 0) {
        if (action == PTC_UI_CALENDAR_PREV_YEAR) return (PtcUiRect){520, 185, 50, 42};
        if (action == PTC_UI_CALENDAR_NEXT_YEAR) return (PtcUiRect){698, 185, 50, 42};
    } else if (tab == 1) {
        if (action == PTC_UI_CALENDAR_APPLY) return (PtcUiRect){996, 574, 214, 48};
    } else if (tab == 2) {
        switch (action) {
        case PTC_UI_CALENDAR_CHECK: return (PtcUiRect){70, 358, 492, 48};
        case PTC_UI_CALENDAR_STARTUP: return (PtcUiRect){70, 426, 492, 62};
        case PTC_UI_CALENDAR_FORMAT: return (PtcUiRect){926, 186, 136, 34};
        case PTC_UI_CALENDAR_SCAN: return (PtcUiRect){1072, 186, 138, 34};
        case PTC_UI_CALENDAR_IMPORT: return (PtcUiRect){962, 568, 248, 50};
        default: break;
        }
    }
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_holiday_page_action_rect(int index)
{
    PtcUiRect rect = {280 + index * 250, 576, 230, 50};
    if (index < 0 || index >= 3) return (PtcUiRect){0, 0, 0, 0};
    return rect;
}

PtcUiRect ptc_ui_holiday_enable_rect(void)
{
    return (PtcUiRect){374, 196, 60, 30};
}

PtcUiRect ptc_ui_holiday_mode_rect(int index)
{
    PtcUiRect card = ptc_ui_holiday_card_rect(index + 1);
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){card.x + 364, card.y + 18, 168, 40};
}

PtcUiRect ptc_ui_holiday_minutes_rect(int index)
{
    PtcUiRect card = ptc_ui_holiday_card_rect(index + 1);
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){card.x + 544, card.y + 18, 168, 40};
}

uint16_t ptc_ui_today_limit_start_value(const PtcUiModel *model, uint16_t fallback)
{
    int played;
    if (model && model->played_minutes_available && model->played_minutes >= 0) {
        played = model->played_minutes;
        if (played < 1) played = 1;
        if (played > 1440) played = 1440;
        if (fallback >= 1 && fallback <= 1440 && fallback > played) return fallback;
        return (uint16_t)played;
    }
    if (fallback >= 1 && fallback <= 1440) return fallback;
    return 60;
}

PtcUiRect ptc_ui_support_guide_rect(void) { return (PtcUiRect){860, 578, 348, 38}; }

PtcUiRect ptc_ui_support_guide_nav_rect(int index)
{
    if (index == 0) return ptc_ui_settings_page_footer_rect(1);
    if (index == 1) return ptc_ui_settings_page_footer_rect(2);
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_support_guide_step_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 296, 172, 284, 44};
}

PtcUiRect ptc_ui_support_guide_refresh_rect(void)
{
    return (PtcUiRect){1052, 236, 160, 38};
}

PtcUiRect ptc_ui_support_event_rect(int index)
{
    if (index < 0 || index >= 3) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){860, 434 + index * 44, 348, 38};
}

PtcUiRect ptc_ui_dialog_rect(int width, int height)
{
    PtcUiRect rect = {(PTC_UI_SCREEN_W - width) / 2, (PTC_UI_SCREEN_H - height) / 2 - 10, width, height};
    if (rect.y < 10) rect.y = 10;
    return rect;
}

static void dialog_dims(PtcUiOverlay overlay, int *width, int *height)
{
    switch (overlay) {
    case PTC_UI_OVERLAY_SUPPORT_GUIDE:
        *width = 1100;
        *height = 610;
        break;
    case PTC_UI_OVERLAY_SETUP_PCTL_HELP:
        *width = 1080;
        *height = 620;
        break;
    case PTC_UI_OVERLAY_NOTICE_DETAILS:
        *width = 780;
        *height = 420;
        break;
    case PTC_UI_OVERLAY_HOME_DETAILS:
        *width = 1240;
        *height = 684;
        break;
    case PTC_UI_OVERLAY_MINUTES:
        *width = 720;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_WEEKLY:
        *width = 1172;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_NUMPAD:
        *width = 1040;
        *height = 610;
        break;
    case PTC_UI_OVERLAY_CREDENTIAL:
        *width = 900;
        *height = 500;
        break;
    case PTC_UI_OVERLAY_PASSCODE_EDITOR:
        *width = 1060;
        *height = 636;
        break;
    case PTC_UI_OVERLAY_GRANT_MANAGER:
        *width = 1120;
        *height = 650;
        break;
    case PTC_UI_OVERLAY_REDEMPTION_HISTORY:
        *width = 1120;
        *height = 650;
        break;
    case PTC_UI_OVERLAY_ACTIVITY_HISTORY:
        *width = 1120;
        *height = 650;
        break;
    case PTC_UI_OVERLAY_CALENDAR_MANAGER:
        *width = 1280;
        *height = 720;
        break;
    case PTC_UI_OVERLAY_SCHEDULED:
    case PTC_UI_OVERLAY_DAY_DECISION:
        *width = 1120;
        *height = 640;
        break;
    case PTC_UI_OVERLAY_CALENDAR_FORMAT:
        *width = 1000;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_AUTONOMY:
    case PTC_UI_OVERLAY_EYE_CARE:
        *width = 880;
        *height = 480;
        break;
    case PTC_UI_OVERLAY_BEDTIME:
        *width = 860;
        *height = 540;
        break;
    case PTC_UI_OVERLAY_QR:
        *width = 1160;
        *height = 700;
        break;
    case PTC_UI_OVERLAY_SHORTCUT_MANAGER:
        *width = 1120;
        *height = 650;
        break;
    case PTC_UI_OVERLAY_GRANT_LOCAL:
        *width = 920;
        *height = 650;
        break;
    case PTC_UI_OVERLAY_BEDTIME_BULK:
        *width = 700;
        *height = 370;
        break;
    case PTC_UI_OVERLAY_BEDTIME_LEAVE:
        *width = 860;
        *height = 360;
        break;
    case PTC_UI_OVERLAY_WEEKLY_LEAVE:
        *width = 860;
        *height = 350;
        break;
    case PTC_UI_OVERLAY_CREDENTIAL_LEAVE:
    case PTC_UI_OVERLAY_SCHEDULED_LEAVE:
        *width = 720;
        *height = 300;
        break;
    case PTC_UI_OVERLAY_CODE_RESULT:
        *width = 860;
        *height = 476;
        break;
    case PTC_UI_OVERLAY_AUTH_ERROR:
        *width = 820;
        *height = 400;
        break;
    case PTC_UI_OVERLAY_LAN_REMOTE:
    case PTC_UI_OVERLAY_NOTIFICATIONS:
        *width = 1180;
        *height = 680;
        break;
    case PTC_UI_OVERLAY_SOFTWARE_INFO:
        *width = 960;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_HOLIDAY_CALENDAR:
        *width = 1040;
        *height = 600;
        break;
    case PTC_UI_OVERLAY_MINUTE_EDITOR:
        *width = 960;
        *height = 630;
        break;
    case PTC_UI_OVERLAY_HOLIDAY_LEAVE:
        *width = 720;
        *height = 320;
        break;
    case PTC_UI_OVERLAY_SUPPORT_EVENT:
        *width = 960;
        *height = 580;
        break;
    case PTC_UI_OVERLAY_WEEKLY_BULK:
        *width = 1040;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_ALBUM_MANAGER:
        *width = 980;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_THEME:
        *width = 1160;
        *height = 600;
        break;
    case PTC_UI_OVERLAY_LANGUAGE:
        *width = 820;
        *height = 360;
        break;
    case PTC_UI_OVERLAY_PARENT_EXPORT_RESULT:
        *width = 800;
        *height = 420;
        break;
    case PTC_UI_OVERLAY_BEDTIME_WINDOW:
    case PTC_UI_OVERLAY_BEDTIME_SPECIAL:
        *width = 960;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_DOCK_RULES:
    case PTC_UI_OVERLAY_EYE_CARE_RULES:
        *width = 1000;
        *height = 560;
        break;
    case PTC_UI_OVERLAY_PIN:
        *width = 1080;
        *height = 620;
        break;
    case PTC_UI_OVERLAY_CONFIRM:
    case PTC_UI_OVERLAY_UPGRADE_FLOW:
    default:
        *width = 860;
        *height = 476;
        break;
    }
}

PtcUiRect ptc_ui_dialog_for(PtcUiOverlay overlay)
{
    int width = 0;
    int height = 0;
    dialog_dims(overlay, &width, &height);
    return ptc_ui_dialog_rect(width, height);
}

PtcUiRect ptc_ui_redemption_history_prev_rect(void)
{
    return ptc_ui_settings_page_footer_rect(1);
}

PtcUiRect ptc_ui_redemption_history_next_rect(void)
{
    return ptc_ui_settings_page_footer_rect(2);
}

PtcUiRect ptc_ui_activity_filter_rect(int index)
{
    if (index < 0 || index >= PTC_UI_ACTIVITY_FILTER_COUNT) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 132, 246, 122, 34};
}

PtcUiRect ptc_ui_activity_shoulder_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){index == 0 ? 794 : 1192, 125, 32, 28};
}

PtcUiRect ptc_ui_activity_tab_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){832 + index * 180, 120, 174, 38};
}

PtcUiRect ptc_ui_usage_range_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){1022 + index * 94, 258, 90, 28};
}

PtcUiRect ptc_ui_usage_day_bar_rect(int range, int index)
{
    int count = range == 1 ? 30 : 7;
    int chart_x = 76;
    int chart_w = 1128;
    int chart_y = 294;
    int chart_h = 114;
    int gap;
    int slot_w;
    int total_w;
    int start_x;
    if (index < 0 || index >= count) return (PtcUiRect){0, 0, 0, 0};
    if (count == 7) {
        gap = 18;
        slot_w = (chart_w - gap * (count - 1)) / count;
    } else {
        gap = 4;
        slot_w = (chart_w - gap * (count - 1)) / count;
    }
    total_w = slot_w * count + gap * (count - 1);
    start_x = chart_x + (chart_w - total_w) / 2;
    return (PtcUiRect){start_x + index * (slot_w + gap), chart_y, slot_w, chart_h};
}

PtcUiRect ptc_ui_usage_timeline_slot_rect(int slot)
{
    int grid_x = 54 + 24;
    int grid_w = 1172 - 48;
    int slot_gap = 3;
    int slot_w = (grid_w - slot_gap * (int)(PTC_USAGE_TIMELINE_SLOTS - 1u)) / (int)PTC_USAGE_TIMELINE_SLOTS;
    int actual_w = slot_w * (int)PTC_USAGE_TIMELINE_SLOTS + slot_gap * (int)(PTC_USAGE_TIMELINE_SLOTS - 1u);
    int start_x = grid_x + (grid_w - actual_w) / 2;
    int top_y = 432 + 148 - 80;
    if (slot < 0 || slot >= (int)PTC_USAGE_TIMELINE_SLOTS) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){start_x + slot * (slot_w + slot_gap), top_y, slot_w, 80};
}

PtcUiRect ptc_ui_activity_row_rect(int row)
{
    if (row < 0 || row >= 8) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54, 292 + row * 44, 1172, 40};
}

PtcUiRect ptc_ui_redemption_row_rect(int row)
{
    if (row < 0 || row >= 6) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54, 270 + row * 60, 1172, 52};
}

PtcUiRect ptc_ui_history_detail_dialog_rect(void)
{
    return ptc_ui_dialog_rect(860, 476);
}

PtcUiRect ptc_ui_history_detail_prev_rect(void)
{
    PtcUiRect dialog = ptc_ui_history_detail_dialog_rect();
    return (PtcUiRect){dialog.x + 36, dialog.y + dialog.h - 68, 190, 44};
}

PtcUiRect ptc_ui_history_detail_next_rect(void)
{
    PtcUiRect dialog = ptc_ui_history_detail_dialog_rect();
    return (PtcUiRect){dialog.x + 242, dialog.y + dialog.h - 68, 190, 44};
}

PtcUiRect ptc_ui_history_detail_close_rect(void)
{
    PtcUiRect dialog = ptc_ui_history_detail_dialog_rect();
    return (PtcUiRect){dialog.x + dialog.w - 36 - 200, dialog.y + dialog.h - 68, 200, 44};
}

PtcUiRect ptc_ui_scheduled_field_rect(int index)
{
    switch (index) {
    case 0: return (PtcUiRect){68, 186, 720, 52};
    case 1: return (PtcUiRect){68, 300, 352, 110};
    case 2: return (PtcUiRect){436, 300, 352, 110};
    case 3: return (PtcUiRect){68, 448, 720, 176};
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}

PtcUiRect ptc_ui_scheduled_quick_rect(int index)
{
    switch (index) {
    case 0: return (PtcUiRect){80, 368, 84, 32};
    case 1: return (PtcUiRect){172, 368, 144, 32};
    case 2: return (PtcUiRect){324, 368, 84, 32};
    case 3: return (PtcUiRect){448, 368, 72, 32};
    case 4: return (PtcUiRect){528, 368, 72, 32};
    case 5: return (PtcUiRect){608, 368, 72, 32};
    case 6: return (PtcUiRect){688, 368, 88, 32};
    case 7: return (PtcUiRect){542, 458, 110, 36};
    case 8: return (PtcUiRect){658, 458, 114, 36};
    case 9: return (PtcUiRect){82, 566, 126, 44};
    case 10: return (PtcUiRect){216, 566, 126, 44};
    case 11: return (PtcUiRect){350, 566, 126, 44};
    case 12: return (PtcUiRect){484, 566, 126, 44};
    case 13: return (PtcUiRect){618, 566, 156, 44};
    default: return (PtcUiRect){0, 0, 0, 0};
    }
}

PtcUiRect ptc_ui_scheduled_refresh_rect(void)
{
    return (PtcUiRect){280, 664, 156, 44};
}

PtcUiRect ptc_ui_autonomy_option_rect(int index)
{
    int col;
    int row;
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    col = index % 2;
    row = index / 2;
    return (PtcUiRect){54 + col * 380, 256 + row * 162, 368, 150};
}

PtcUiRect ptc_ui_eye_care_field_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_EYE_CARE);
    if (index == 0) return (PtcUiRect){dialog.x + 48, dialog.y + 120, dialog.w - 96, 64};
    if (index >= 1 && index <= 8) {
        static const int offsets[] = {300, 382, 564, 646};
        int row = index <= 4 ? 0 : 1;
        return (PtcUiRect){dialog.x + 48 + offsets[(index - 1) % 4],
            dialog.y + 194 + row * 74, 72, 64};
    }
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_today_quick_add_rect(int option)
{
    if (option < 0 || option >= 4) return (PtcUiRect){0};
    PtcUiRect row = ptc_ui_today_card_rect(1);
    const int gap = 8;
    int width = (row.w - gap * 3) / 4;
    return (PtcUiRect){row.x + option * (width + gap), row.y, width, row.h};
}

uint16_t ptc_ui_quick_add_option_minutes(int index)
{
    static const uint16_t presets[] = {15, 30, 60};
    return index >= 0 && index < 3 ? presets[index] : 0;
}

PtcUiRect ptc_ui_minutes_value_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTES);
    PtcUiRect rect = {dialog.x + 174, dialog.y + 140, 372, 96};
    return rect;
}

PtcUiRect ptc_ui_minutes_dec_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTES);
    PtcUiRect rect = {dialog.x + 36, dialog.y + 140, 112, 96};
    return rect;
}

PtcUiRect ptc_ui_minutes_inc_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTES);
    PtcUiRect rect = {dialog.x + 572, dialog.y + 140, 112, 96};
    return rect;
}

PtcUiRect ptc_ui_minutes_inc_large_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTES);
    PtcUiRect rect = {dialog.x + 378, dialog.y + 260, 156, 42};
    return rect;
}

PtcUiRect ptc_ui_minutes_dec_large_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTES);
    PtcUiRect rect = {dialog.x + 186, dialog.y + 260, 156, 42};
    return rect;
}

PtcUiRect ptc_ui_weekly_day_rect(int index)
{
    PtcUiRect rect = {54 + index * 111, 176, 102, 152};
    if (index < 0 || index >= 7) rect = (PtcUiRect){0, 0, 0, 0};
    return rect;
}

PtcUiRect ptc_ui_weekly_day_header_rect(int index)
{
    PtcUiRect card = ptc_ui_weekly_day_rect(index);
    return (PtcUiRect){card.x, card.y, card.w, 38};
}

PtcUiRect ptc_ui_weekly_day_mode_rect(int index)
{
    PtcUiRect card = ptc_ui_weekly_day_rect(index);
    return (PtcUiRect){card.x + 4, card.y + 38, card.w - 8, 22};
}

PtcUiRect ptc_ui_weekly_day_minutes_rect(int index)
{
    PtcUiRect card = ptc_ui_weekly_day_rect(index);
    PtcUiRect rect = {card.x + 4, card.y + 60, card.w - 8, 60};
    return rect;
}

PtcUiRect ptc_ui_weekly_bulk_rect(void)
{
    return (PtcUiRect){664, 358, 140, 34};
}

PtcUiRect ptc_ui_numpad_display_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_NUMPAD);
    PtcUiRect rect = {dialog.x + 34, dialog.y + 132, 570, 76};
    return rect;
}

PtcUiRect ptc_ui_code_slot_rect(int index)
{
    PtcUiRect display = ptc_ui_numpad_display_rect();
    const int slot_width = 58;
    const int gap = 6;
    const int group_gap = 24;
    const int total_width = slot_width * 8 + gap * 6 + group_gap;
    int x;
    if (index < 0 || index >= 8) return (PtcUiRect){0, 0, 0, 0};
    x = display.x + (display.w - total_width) / 2 + index * (slot_width + gap);
    if (index >= 4) x += group_gap - gap;
    return (PtcUiRect){x, display.y + 10, slot_width, display.h - 20};
}

PtcUiRect ptc_ui_numpad_key_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_NUMPAD);
    int row = index / 3;
    int column = index % 3;
    PtcUiRect rect = {dialog.x + 34 + column * 194, dialog.y + 246 + row * 60, 182, 52};
    if (index < 0 || index >= 12) {
        rect.w = 0;
        rect.h = 0;
    }
    return rect;
}

PtcUiRect ptc_ui_numpad_quick_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_NUMPAD);
    PtcUiRect rect = {dialog.x + 34 + index * 145, dialog.y + 212, 136, 28};
    if (index < 0 || index >= 4) {
        rect.w = 0;
        rect.h = 0;
    }
    return rect;
}

PtcUiRect ptc_ui_pin_dialog_rect(void)
{
    return ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
}

PtcUiRect ptc_ui_pin_key_rect(int digit)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
    int row;
    int column;
    PtcUiRect rect;
    if (digit < 0 || digit > 9) return (PtcUiRect){0, 0, 0, 0};
    row = digit == 0 ? 3 : (digit - 1) / 3;
    column = digit == 0 ? 1 : (digit - 1) % 3;
    rect = (PtcUiRect){dialog.x + 583 + column * 149, dialog.y + 256 + row * 62, 140, 52};
    return rect;
}

PtcUiRect ptc_ui_pin_backspace_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
    return (PtcUiRect){dialog.x + 583, dialog.y + 442, 140, 52};
}

PtcUiRect ptc_ui_pin_confirm_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
    return (PtcUiRect){dialog.x + dialog.w - 34 - 240, dialog.y + 544, 240, 52};
}

PtcUiRect ptc_ui_pin_cancel_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
    return (PtcUiRect){dialog.x + 34, dialog.y + 544, 220, 52};
}

PtcUiRect ptc_ui_pin_keyboard_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_PIN);
    return (PtcUiRect){dialog.x + 583 + 2 * 149, dialog.y + 442, 140, 52};
}

/* Safety & preferences rows that open a full-page secondary view instead of a
   modal dialog. Their confirm/cancel anchors live in the page footer, so the
   existing overlay-button hit tests keep working without a second geometry. */
static bool settings_page_overlay(PtcUiOverlay overlay)
{
    return overlay == PTC_UI_OVERLAY_THEME || overlay == PTC_UI_OVERLAY_LANGUAGE ||
           overlay == PTC_UI_OVERLAY_SHORTCUT_MANAGER || overlay == PTC_UI_OVERLAY_ALBUM_MANAGER ||
           overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY || overlay == PTC_UI_OVERLAY_SOFTWARE_INFO ||
           overlay == PTC_UI_OVERLAY_GRANT_MANAGER || overlay == PTC_UI_OVERLAY_NOTIFICATIONS ||
           overlay == PTC_UI_OVERLAY_LAN_REMOTE;
}

static PtcUiRect bedtime_leave_button_rect(PtcUiRect dialog, int column)
{
    const int margin = 40, gap = 24, height = 52;
    int width = (dialog.w - 2 * margin - 2 * gap) / 3;
    return (PtcUiRect){dialog.x + margin + column * (width + gap),
        dialog.y + dialog.h - height - 24, width, height};
}

PtcUiRect ptc_ui_confirm_rect(PtcUiOverlay overlay)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    if (overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) return bedtime_leave_button_rect(dialog, 2);
    if (settings_page_overlay(overlay)) {
        /* The album, activity, notifications and grant manager pages have no single
           "confirm" action; their A key acts on the focused control instead. */
        if (overlay == PTC_UI_OVERLAY_ALBUM_MANAGER || overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY ||
            overlay == PTC_UI_OVERLAY_GRANT_MANAGER || overlay == PTC_UI_OVERLAY_NOTIFICATIONS ||
            overlay == PTC_UI_OVERLAY_LAN_REMOTE)
            return (PtcUiRect){0, 0, 0, 0};
        return ptc_ui_settings_page_primary_rect();
    }
    if (overlay == PTC_UI_OVERLAY_HOME_DETAILS || overlay == PTC_UI_OVERLAY_NOTICE_DETAILS ||
        overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP || overlay == PTC_UI_OVERLAY_SUPPORT_GUIDE ||
        overlay == PTC_UI_OVERLAY_EYE_CARE_RULES)
        return (PtcUiRect){0, 0, 0, 0};
    if (overlay == PTC_UI_OVERLAY_SCHEDULED)
        return (PtcUiRect){1020, 582, 206, 54};
    if (overlay == PTC_UI_OVERLAY_AUTONOMY)
        return (PtcUiRect){1018, 582, 208, 54};
    if (overlay == PTC_UI_OVERLAY_QR)
        return ptc_ui_qr_export_rect();
    if (overlay == PTC_UI_OVERLAY_GRANT_LOCAL)
        return ptc_ui_grant_generate_rect();
    if (overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY)
        return ptc_ui_settings_page_primary_rect();
    if (overlay == PTC_UI_OVERLAY_PASSCODE_EDITOR)
        return (PtcUiRect){dialog.x + 26 + 636 + 18 + 152, dialog.y + 540, 202, 46};
    if (overlay == PTC_UI_OVERLAY_AUTH_ERROR)
        return (PtcUiRect){dialog.x + dialog.w - 36 - 220, dialog_button_top(dialog), 220, PTC_UI_DIALOG_BTN_H};
    if (overlay == PTC_UI_OVERLAY_UPGRADE_FLOW)
        return (PtcUiRect){dialog.x + dialog.w - 34 - 250, dialog_button_top(dialog), 250, PTC_UI_DIALOG_BTN_H};
    PtcUiRect rect = {dialog.x + dialog.w - 24 - PTC_UI_DIALOG_BTN_W, dialog_button_top(dialog), PTC_UI_DIALOG_BTN_W, PTC_UI_DIALOG_BTN_H};
    return rect;
}

PtcUiRect ptc_ui_cancel_rect(PtcUiOverlay overlay)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    if (overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) return bedtime_leave_button_rect(dialog, 1);
    if (settings_page_overlay(overlay) || overlay == PTC_UI_OVERLAY_SCHEDULED ||
        overlay == PTC_UI_OVERLAY_AUTONOMY || overlay == PTC_UI_OVERLAY_QR ||
        overlay == PTC_UI_OVERLAY_GRANT_LOCAL || overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY ||
        overlay == PTC_UI_OVERLAY_CALENDAR_MANAGER)
        return ptc_ui_settings_page_back_rect();
    if (overlay == PTC_UI_OVERLAY_SUPPORT_GUIDE)
        return ptc_ui_settings_page_primary_rect();
    if (overlay == PTC_UI_OVERLAY_PASSCODE_EDITOR)
        return (PtcUiRect){dialog.x + 26 + 636 + 18, dialog.y + 540, 142, 46};
    if (overlay == PTC_UI_OVERLAY_AUTH_ERROR)
        return (PtcUiRect){dialog.x + 36, dialog_button_top(dialog), 220, PTC_UI_DIALOG_BTN_H};
    if (overlay == PTC_UI_OVERLAY_UPGRADE_FLOW)
        return (PtcUiRect){dialog.x + dialog.w - 34 - 250 - 16 - 210, dialog_button_top(dialog), 210, PTC_UI_DIALOG_BTN_H};
    if (overlay == PTC_UI_OVERLAY_HOME_DETAILS || overlay == PTC_UI_OVERLAY_DAY_DECISION)
        return (PtcUiRect){dialog.x + dialog.w - 28 - PTC_UI_DIALOG_BTN_W, dialog_button_top(dialog), PTC_UI_DIALOG_BTN_W, PTC_UI_DIALOG_BTN_H};
    if (overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP)
        return (PtcUiRect){dialog.x + dialog.w - 32 - 230, dialog_button_top(dialog), 230, PTC_UI_DIALOG_BTN_H};
    if (overlay == PTC_UI_OVERLAY_NOTICE_DETAILS || overlay == PTC_UI_OVERLAY_CALENDAR_FORMAT ||
        overlay == PTC_UI_OVERLAY_DOCK_RULES ||
        overlay == PTC_UI_OVERLAY_EYE_CARE_RULES)
        return (PtcUiRect){dialog.x + (dialog.w - PTC_UI_DIALOG_BTN_W) / 2, dialog_button_top(dialog), PTC_UI_DIALOG_BTN_W, PTC_UI_DIALOG_BTN_H};
    PtcUiRect rect = {dialog.x + dialog.w - 24 - PTC_UI_DIALOG_BTN_W * 2 - 16, dialog_button_top(dialog), PTC_UI_DIALOG_BTN_W, PTC_UI_DIALOG_BTN_H};
    return rect;
}

PtcUiRect ptc_ui_auth_error_guide_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_AUTH_ERROR);
    return (PtcUiRect){dialog.x + (dialog.w - 230) / 2, dialog_button_top(dialog), 230, PTC_UI_DIALOG_BTN_H};
}

PtcUiRect ptc_ui_upgrade_flow_close_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_UPGRADE_FLOW);
    return (PtcUiRect){dialog.x + (dialog.w - 280) / 2, dialog_button_top(dialog), 280, PTC_UI_DIALOG_BTN_H};
}

PtcUiRect ptc_ui_setup_pctl_step_rect(int index)
{
    if (index < 0 || index >= 6) return (PtcUiRect){0, 0, 0, 0};
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_SETUP_PCTL_HELP);
    return (PtcUiRect){dialog.x + 32, dialog.y + 104 + index * 70, 508, 62};
}

PtcUiRect ptc_ui_discard_rect(PtcUiOverlay overlay)
{
    PtcUiRect dialog = ptc_ui_dialog_for(overlay);
    if (overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) return bedtime_leave_button_rect(dialog, 0);
    if (overlay == PTC_UI_OVERLAY_BEDTIME_BULK) return (PtcUiRect){0, 0, 0, 0};
    if (overlay == PTC_UI_OVERLAY_SCHEDULED)
        return (PtcUiRect){820, 582, 188, 54};
    if (overlay == PTC_UI_OVERLAY_AUTONOMY)
        return (PtcUiRect){818, 582, 188, 54};
    PtcUiRect rect = {dialog.x + 24, dialog_button_top(dialog), PTC_UI_DIALOG_BTN_W, PTC_UI_DIALOG_BTN_H};
    return rect;
}

PtcUiRect ptc_ui_weekly_save_rect(void)
{
    PtcUiRect rect = {1034, 568, 192, 60};
    return rect;
}

PtcUiRect ptc_ui_weekly_discard_rect(void)
{
    PtcUiRect rect = {838, 568, 180, 60};
    return rect;
}

PtcUiRect ptc_ui_credential_input_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_CREDENTIAL);
    PtcUiRect rect = {dialog.x + 42, dialog.y + 224, 600, 64};
    return rect;
}

PtcUiRect ptc_ui_credential_random_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_CREDENTIAL);
    PtcUiRect rect = {dialog.x + 662, dialog.y + 224, 196, 64};
    return rect;
}

PtcUiRect ptc_ui_credential_reveal_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_CREDENTIAL);
    PtcUiRect rect = {dialog.x + 662, dialog.y + 132, 196, 56};
    return rect;
}

PtcUiRect ptc_ui_credential_demo_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_CREDENTIAL);
    PtcUiRect rect = {dialog.x + 42, dialog.y + 318, 270, 52};
    return rect;
}

PtcUiRect ptc_ui_grant_manager_card_rect(int index)
{
    int column;
    int row;
    PtcUiRect rect;
    if (index < 0 || index >= PTC_UI_GRANT_MANAGER_COUNT) return (PtcUiRect){0, 0, 0, 0};
    column = index % 2;
    row = index / 2;
    rect = (PtcUiRect){54 + column * 598, 186 + row * 136, 574, 116};
    return rect;
}

PtcUiRect ptc_ui_grant_generate_rect(void)
{
    return (PtcUiRect){942, 576, 260, 48};
}

PtcUiRect ptc_ui_today_quota_preset_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTE_EDITOR);
    if (index < 0 || index >= 5) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){dialog.x + 34 + index * 78, dialog.y + 148, 70, 34};
}

uint16_t ptc_ui_today_quota_preset_minutes(int index)
{
    static const uint16_t PRESETS[5] = {30, 60, 90, 120, 180};
    return (index >= 0 && index < 5) ? PRESETS[index] : 60;
}

PtcUiRect ptc_ui_minute_editor_key_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTE_EDITOR);
    int row = index / 3;
    int column = index % 3;
    PtcUiRect rect = {dialog.x + 34 + column * 130, dialog.y + 306 + row * 50, 122, 42};
    if (index < 0 || index >= 12) return (PtcUiRect){0, 0, 0, 0};
    return rect;
}

PtcUiRect ptc_ui_minute_editor_quick_rect(int index)
{
    (void)index;
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_minute_editor_field_rect(PtcUiDurationField field)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTE_EDITOR);
    if (field == PTC_UI_DURATION_HOURS) return (PtcUiRect){dialog.x + 34, dialog.y + 206, 186, 54};
    if (field == PTC_UI_DURATION_MINUTES) return (PtcUiRect){dialog.x + 230, dialog.y + 206, 186, 54};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_minute_editor_summary_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTE_EDITOR);
    return (PtcUiRect){dialog.x + 454, dialog.y + 148, 470, 376};
}

PtcUiRect ptc_ui_today_mode_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_MINUTE_EDITOR);
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    int w = dialog.w - 68;
    return (PtcUiRect){dialog.x + 34 + 4 + index * ((w - 8) / 2), dialog.y + 72 + 4, (w - 8) / 2, 36};
}

PtcUiRect ptc_ui_today_limit_refresh_rect(void)
{
    PtcUiRect summary = ptc_ui_minute_editor_summary_rect();
    return (PtcUiRect){summary.x, summary.y + 286, summary.w, 44};
}

PtcUiRect ptc_ui_quota_refresh_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_CONFIRM);
    return (PtcUiRect){dialog.x + 54, dialog.y + 334, dialog.w - 108, 36};
}

PtcUiRect ptc_ui_shortcut_prefix_rect(int index)
{
    if (index < 0 || index >= 3) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){70 + index * 238, 212, 226, 46};
}

PtcUiRect ptc_ui_shortcut_option_rect(int index)
{
    PtcUiRect rect = {70 + (index / 7) * 358, 314 + (index % 7) * 44, 346, 38};
    if (index < 0 || index >= PTC_UI_SHORTCUT_PRESET_COUNT) {
        rect.w = 0;
        rect.h = 0;
    }
    return rect;
}

PtcUiRect ptc_ui_shortcut_disable_rect(void)
{
    return ptc_ui_shortcut_prefix_rect(0);
}

PtcUiRect ptc_ui_shortcut_hint_rect(void)
{
    return (PtcUiRect){810, 406, 416, 98};
}

PtcUiRect ptc_ui_grant_adjust_rect(int index)
{
    PtcUiRect rect = {518, 370, 382, 42};
    if (index != 0) {
        rect.w = 0;
        rect.h = 0;
    }
    return rect;
}

/* Left-aligned editor helper buttons for the weekly overlay. */
PtcUiRect ptc_ui_weekly_mode_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 34, dialog_button_top(dialog), 150, PTC_UI_DIALOG_BTN_H};
    return rect;
}

PtcUiRect ptc_ui_weekly_min_down_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 426, dialog.y + 464, 140, 32};
    return rect;
}

PtcUiRect ptc_ui_weekly_min_up_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 426, dialog.y + 350, 140, 32};
    return rect;
}

PtcUiRect ptc_ui_weekly_min_input_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 406, dialog.y + 390, 180, 66};
    return rect;
}

PtcUiRect ptc_ui_weekly_min_dec_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 310, dialog.y + 390, 80, 66};
    return rect;
}

PtcUiRect ptc_ui_weekly_min_inc_rect(void)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY);
    PtcUiRect rect = {dialog.x + 602, dialog.y + 390, 80, 66};
    return rect;
}

bool ptc_ui_rect_contains(PtcUiRect rect, int x, int y)
{
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}
PtcUiRect ptc_ui_weekly_editor_rect(void) { return (PtcUiRect){54, 344, 768, 284}; }
PtcUiRect ptc_ui_weekly_page_mode_rect(void) { return (PtcUiRect){540, 412, 264, 38}; }
PtcUiRect ptc_ui_weekly_page_mode_segment_rect(int index)
{
    PtcUiRect track = ptc_ui_weekly_page_mode_rect();
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    int seg_w = (track.w - 8) / 2;
    return (PtcUiRect){track.x + 4 + index * seg_w, track.y + 4, seg_w, track.h - 8};
}
PtcUiRect ptc_ui_weekly_step_rect(int index)
{
    if (index == 0) return (PtcUiRect){420, 466, 68, 48};
    if (index == 1) return (PtcUiRect){736, 466, 68, 48};
    return (PtcUiRect){0, 0, 0, 0};
}
PtcUiRect ptc_ui_weekly_page_minutes_rect(void) { return (PtcUiRect){496, 466, 232, 48}; }
PtcUiRect ptc_ui_weekly_preset_rect(int index)
{
    if (index < 0 || index >= 5) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){74 + index * 148, 532, 138, 42};
}
uint16_t ptc_ui_weekly_preset_minutes(int index)
{
    static const uint16_t PRESETS[5] = {30, 60, 90, 120, 180};
    return (index >= 0 && index < 5) ? PRESETS[index] : 60;
}

PtcUiRect ptc_ui_weekly_bulk_target_rect(int index)
{
    PtcUiRect dialog = ptc_ui_dialog_for(PTC_UI_OVERLAY_WEEKLY_BULK);
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){dialog.x + 40, dialog.y + 184 + index * 102, 410, 88};
}

PtcUiRect ptc_ui_album_action_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 594, 256, 578, 336};
}

PtcUiRect ptc_ui_album_refresh_rect(void)
{
    return (PtcUiRect){1000, 186, 210, 44};
}

PtcUiRect ptc_ui_theme_option_rect(int index)
{
    if (index < 0 || index >= 3) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 206, 202, 196, 96};
}

PtcUiRect ptc_ui_theme_style_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    int col = index % 2;
    int row = index / 2;
    return (PtcUiRect){54 + col * 310, 344 + row * 152, 298, 140};
}

PtcUiRect ptc_ui_language_option_rect(int index)
{
    /* Scheme B: 4 full-width vertical language cards side-by-side. */
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){54 + index * 297, 176, 281, 456};
}

PtcUiRect ptc_ui_dock_preset_rect(int index)
{
    if (index < 0 || index >= 4) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){164 + index * 64, 504, 58, 34};
}

PtcUiRect ptc_ui_dock_step_rect(int index)
{
    if (index == 0) return (PtcUiRect){484, 504, 36, 34};
    if (index == 1) return (PtcUiRect){650, 504, 36, 34};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_dock_value_rect(void)
{
    return (PtcUiRect){526, 504, 118, 34};
}

PtcUiRect ptc_ui_dock_field_rect(int index)
{
    /* Eden simulation buttons sit between the left card and the footer divider. */
    if (index == 7 || index == 8) return (PtcUiRect){54 + (index - 7) * 384, 602, 364, 40};
    /* Rules explained pill sits in the top-right corner of the exception card. */
    if (index == 5) return (PtcUiRect){1066, 460, 144, 32};
    /* Discard (9) and Save (3) sit in the right-column action row. */
    if (index == 9) return (PtcUiRect){814, 582, 188, 54};
    if (index == 3) return (PtcUiRect){1014, 582, 212, 54};
    /* Waive-today button lives inside the right-column exception card. */
    if (index == 4) return (PtcUiRect){830, 514, 380, 44};
    /* Three mode rows inside the left configuration card (Y=174..596). */
    if (index == 0) return (PtcUiRect){66, 250, 720, 82};
    if (index == 1) return (PtcUiRect){66, 340, 720, 82};
    if (index == 2) return (PtcUiRect){66, 430, 720, 122};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_today_status_rect(int index)
{
    PtcUiRect box = ptc_ui_home_summary_rect(true);
    if (index < 8 || index > 10) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){box.x + 18, box.y + 212 + (index - 8) * 62, box.w - 36, index == 10 ? 70 : 54};
}

PtcUiRect ptc_ui_config_backup_shoulder_rect(int index)
{
    if (index < 0 || index > 1) return (PtcUiRect){0, 0, 0, 0};
    return (PtcUiRect){index == 0 ? 794 : 1192, 125, 32, 28};
}

PtcUiRect ptc_ui_config_backup_field_rect(int index)
{
    if (index == 16) return (PtcUiRect){832, 120, 174, 38};
    if (index == 17) return (PtcUiRect){1012, 120, 174, 38};
    if (index == 18) return (PtcUiRect){840, 548, 370, 52};
    if (index >= 0 && index < 4) return (PtcUiRect){70 + (index % 2) * 364, 210 + (index / 2) * 44, 348, 38};
    if (index >= 4 && index < 9) return (PtcUiRect){70 + ((index - 4) % 2) * 364, 354 + ((index - 4) / 2) * 44, 348, 38};
    if (index == 20) return (PtcUiRect){434, 442, 348, 38};
    if (index == 9 || index == 10 || index == 21) {
        int col = (index == 21 ? 2 : index - 9);
        return (PtcUiRect){70 + col * 241, 542, 229, 38};
    }
    if (index == 19) return (PtcUiRect){54, 602, 170, 38};
    if (index == 11) return (PtcUiRect){236, 602, 170, 38};
    if (index == 12) return (PtcUiRect){418, 602, 170, 38};
    if (index == 13) return (PtcUiRect){54, 552, 744, 58};
    if (index == 14) return (PtcUiRect){824, 552, 402, 58};
    if (index == 15) return (PtcUiRect){54, 664, 170, 44};
    return (PtcUiRect){0, 0, 0, 0};
}

PtcUiRect ptc_ui_config_backup_group_rect(int group)
{
    if (group == 0) return (PtcUiRect){54, 172, 744, 132};
    if (group == 1) return (PtcUiRect){54, 316, 744, 176};
    if (group == 2) return (PtcUiRect){54, 504, 744, 88};
    if (group == 3) return (PtcUiRect){824, 172, 402, 272};
    return (PtcUiRect){0, 0, 0, 0};
}

