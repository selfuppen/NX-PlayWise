#include "nro_app_internal.h"

/* A child hit already passed the same freshness and eligibility checks for
   touch, shortcuts and focused A. The transport may also be busy inter-frame. */
static bool handle_child_hit(UiState *ui, PtcUiHit hit)
{
    if (ui->model.view != PTC_UI_CHILD || ui->model.overlay != PTC_UI_OVERLAY_NONE) return false;
    switch (hit.kind) {
    case PTC_UI_HIT_CHILD_SUBMIT_CODE:
        if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CONFIRM);
            open_offline_code_input(ui);
        }
        break;
    case PTC_UI_HIT_CHILD_BUFFER:
        if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CLAIM_BUFFER);
            submit_transport_empty(ui, "claim_daily_buffer",
                ptc_ui_text(PTC_UI_T_IS_RECEIVING_TODAY_S_INDEPENDENT_BUFFER),
                ptc_ui_text(PTC_UI_T_FAILED_TO_RECEIVE_TODAY_S_INDEPENDENT_BUFFERING));
        }
        break;
    case PTC_UI_HIT_CHILD_PARENT:
        if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CONFIRM);
            enter_parent_area(ui);
        }
        break;
    case PTC_UI_HIT_HOME_DETAILS:
        if (!ui->waiting && ptc_ui_open_home_details(&ui->model)) ptc_audio_play(PTC_SE_POPUP);
        break;
    case PTC_UI_HIT_CHILD_FORECAST:
        ui->model.header_language_focused = false;
        ui->model.child_actions_focused = false;
        ui->model.child_forecast_focus = hit.index + 1;
        ptc_audio_play(PTC_SE_FOCUS);
        break;
    default:
        return false;
    }
    return true;
}

void activate_child_control(UiState *ui, PtcUiRect rect)
{
    if (ui->model.view != PTC_UI_CHILD || ui->model.overlay != PTC_UI_OVERLAY_NONE) return;
    PtcUiHit hit = ptc_ui_hit_test(&ui->model, rect.x + rect.w / 2, rect.y + rect.h / 2);
    if (!handle_child_hit(ui, hit)) {
        ptc_audio_play(PTC_SE_ERROR);
        if (ptc_ui_rect_contains(ptc_ui_child_buffer_rect(), rect.x, rect.y) && !ui->waiting) {
            PtcUiTextId reason = ui->model.disable_flag_present ? PTC_UI_T_CONTROL_HAS_BEEN_DEACTIVATED_AND_AUTONOMOUS_BUFFERING :
                ptc_ui_child_forecast_source(&ui->model, 0, time(NULL)) == PTC_UI_CHILD_FORECAST_UNKNOWN ? PTC_UI_T_OVERVIEW_REFRESH :
                ui->model.daily_buffer_claimed ? PTC_UI_T_THE_BUFFER_HAS_BEEN_USED_TODAY_AND :
                PTC_UI_T_THERE_ARE_NO_AUTONOMOUS_BUFFERS_TO_CLAIM;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(reason));
        }
    }
}

/* A tap resolves to the renderer's control geometry, then drives the same
   shared action as its button shortcut so pointer and pad stay in lock-step. */
void handle_touch(UiState *ui, int x, int y)
{
    if (handle_parent_auth_error_touch(ui, x, y)) return;
    if (ptc_ui_busy_modal_blocks_input(&ui->model)) return;
    PtcUiHit hit = ptc_ui_hit_test(&ui->model, x, y);
    if (handle_child_hit(ui, hit)) return;
    if (hit.kind == PTC_UI_HIT_PARENT_BACK || hit.kind == PTC_UI_HIT_PARENT_TAB ||
        hit.kind == PTC_UI_HIT_LANGUAGE_SWITCH) cancel_today_precheck(ui);
    if (ui->waiting && ui->model.view == PTC_UI_PARENT &&
        ui->model.overlay == PTC_UI_OVERLAY_NONE &&
        hit.kind != PTC_UI_HIT_SUPPORT_GUIDE &&
        !(hit.kind == PTC_UI_HIT_PARENT_CARD && ptc_ui_parent_read_only_action(&ui->model, hit.index))) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PLEASE_WAIT_UNTIL_THE_CURRENT_OPERATION_IS_2));
        return;
    }
    if (ui->model.overlay == PTC_UI_OVERLAY_SUPPORT_GUIDE) {
        if (hit.kind == PTC_UI_HIT_HISTORY_PREV) handle_overlay_input(ui, HidNpadButton_ZL);
        else if (hit.kind == PTC_UI_HIT_HISTORY_NEXT) handle_overlay_input(ui, HidNpadButton_ZR);
        else if (hit.kind == PTC_UI_HIT_SUPPORT_GUIDE_STEP && hit.index >= 0 && hit.index < 4) {
            ptc_audio_play(PTC_SE_STEP);
            ui->model.support_guide_page = hit.index;
        } else if (hit.kind == PTC_UI_HIT_PARENT_REFRESH) {
            handle_overlay_input(ui, HidNpadButton_Y);
        } else if (hit.kind == PTC_UI_HIT_OVERLAY_CANCEL) handle_overlay_input(ui, HidNpadButton_B);
        return;
    }
    switch (hit.kind) {
    case PTC_UI_HIT_NOTIFICATION_PREVIEW:
        if (ui->model.notification_preview != hit.index) ptc_audio_play(PTC_SE_TAB);
        ui->model.notification_preview = hit.index;
        break;
    case PTC_UI_HIT_NOTIFICATION_PRELOAD:
        handle_overlay_input(ui, HidNpadButton_X);
        break;
    case PTC_UI_HIT_NOTIFICATION_OPTION:
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_SOFTWARE_INFO_QR_TAB:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.software_info_qr_tab = hit.index ? 1 : 0;
        break;
    case PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.software_info_repo_source = hit.index ? 1 : 0;
        break;
    case PTC_UI_HIT_SOFTWARE_INFO_AUTO_CHECK:
        ui->model.overlay_selection = 1;
        toggle_update_check_on_startup(ui);
        break;
    case PTC_UI_HIT_UPDATE_BADGE:
        ptc_audio_play(PTC_SE_CONFIRM);
        open_online_update_badge(ui);
        break;
    case PTC_UI_HIT_UPDATE_REPO_QR_OPEN:
        if (!ui->model.update_busy) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.overlay_selection = 4;
            ui->model.update_repo_qr_open = true;
        } else {
            ptc_audio_play(PTC_SE_ERROR);
        }
        break;
    case PTC_UI_HIT_UPDATE_REPO_QR_CLOSE:
        ptc_audio_play(PTC_SE_CANCEL);
        ui->model.update_repo_qr_open = false;
        break;
    case PTC_UI_HIT_VERSION_UPDATE_TAB:
        if (ui->model.update_busy) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UPDATE_TAB_LOCKED_BUSY));
        } else if (ui->model.overlay == PTC_UI_OVERLAY_SOFTWARE_INFO) {
            if (hit.index == 0) {
                ptc_audio_play(PTC_SE_TAB);
                open_version_update(ui, 0);
            }
        } else if (ui->model.update_hub_tab != (hit.index ? 1 : 0)) {
            ptc_audio_play(PTC_SE_TAB);
            ui->model.update_hub_tab = hit.index ? 1 : 0;
            ui->model.overlay_selection = 0;
        }
        break;
    case PTC_UI_HIT_UPDATE_TRACK_OPTION:
        ui->model.overlay_selection = 2;
        online_update_set_track(ui, hit.index == 0);
        break;
    case PTC_UI_HIT_UPDATE_CHECK_REFRESH:
        online_update_refresh_check(ui);
        break;
    case PTC_UI_HIT_UPDATE_ACTION:
        if (hit.index == 8) online_update_action(ui, 8);
        else if (hit.index == 13) handle_online_update_input(ui, HidNpadButton_A);
        else if (hit.index >= 9) {
            u64 buttons[] = {HidNpadButton_L, HidNpadButton_R, HidNpadButton_X, HidNpadButton_B};
            if (hit.index <= 12) handle_online_update_input(ui, buttons[hit.index - 9]);
        }
        else if (ui->model.overlay == PTC_UI_OVERLAY_UPDATE_BACKUPS &&
                 ui->model.overlay_selection != hit.index &&
                 ui->model.update_backup_index + hit.index < ui->model.update_backup_count) {
            ui->model.overlay_selection = hit.index;
            ptc_audio_play(PTC_SE_FOCUS);
        }
        else if (ui->model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE ||
                 ui->model.overlay == PTC_UI_OVERLAY_SOFTWARE_INFO) {
            if (hit.index >= 2 && hit.index <= 4) {
                ui->model.overlay_selection = hit.index - 1;
            } else {
                ui->model.overlay_selection = 0;
            }
            online_update_action(ui, hit.index);
        }
        else {
            ui->model.overlay_selection = hit.index;
            handle_online_update_input(ui, HidNpadButton_A);
        }
        break;
    case PTC_UI_HIT_SETUP_PCTL_STEP:
        if (ui->model.overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP && hit.index >= 0 && hit.index < 6) {
            ui->model.overlay_selection = hit.index;
            ptc_audio_play(PTC_SE_FOCUS);
        }
        break;
    case PTC_UI_HIT_CONFIG_BACKUP_FIELD:
        ui->model.overlay_selection = hit.index;
        if (hit.index == 15) ptc_audio_play(PTC_SE_CANCEL);
        else if (hit.index == 16 || hit.index == 17) ptc_audio_play(PTC_SE_TAB);
        else if (hit.index < 11) ptc_audio_play(PTC_SE_TOGGLE);
        else ptc_audio_play(PTC_SE_CONFIRM);
        config_backup_action(ui, hit.index);
        break;
    case PTC_UI_HIT_CHILD_REFRESH:
        ptc_audio_play(PTC_SE_CONFIRM);
        submit_status(ui);
        break;
    case PTC_UI_HIT_CHILD_EXIT:
        ptc_audio_play(PTC_SE_CANCEL);
        ui->exit_requested = true;
        break;
    case PTC_UI_HIT_ERROR_RETRY:
        ptc_audio_play(PTC_SE_CONFIRM);
        retry_error(ui);
        break;
    case PTC_UI_HIT_ERROR_BACK:
        ptc_audio_play(PTC_SE_CANCEL);
        enter_child_area(ui);
        break;
    case PTC_UI_HIT_SETUP_LANGUAGE:
    case PTC_UI_HIT_SETUP_TIME_HELP:
    case PTC_UI_HIT_SETUP_PCTL_HELP:
    case PTC_UI_HIT_SETUP_MORE:
    case PTC_UI_HIT_SETUP_SHORTCUT:
    case PTC_UI_HIT_SETUP_EYE_CARE:
    case PTC_UI_HIT_SETUP_BEDTIME:
    case PTC_UI_HIT_SETUP_NOTIFICATIONS:
    case PTC_UI_HIT_SETUP_LAN_REMOTE:
    case PTC_UI_HIT_SETUP_SKIP:
        setup_action(ui, hit.kind, hit.index);
        break;
    case PTC_UI_HIT_SETUP_PRIMARY:
        if (ui->model.setup_review_active) setup_review_action(ui, hit.index);
        else setup_primary(ui);
        break;
    case PTC_UI_HIT_SETUP_BACK:
        setup_previous(ui);
        break;
    case PTC_UI_HIT_SETUP_PIN:
        ptc_audio_play(PTC_SE_CONFIRM);
        setup_pin(ui);
        break;
    case PTC_UI_HIT_PARENT_PREV_PAGE:
        ptc_audio_play(PTC_SE_TAB);
        request_parent_navigation(ui,
            (ui->model.parent_page + PTC_UI_PARENT_PAGE_COUNT - 1) % PTC_UI_PARENT_PAGE_COUNT, false);
        break;
    case PTC_UI_HIT_PARENT_NEXT_PAGE:
        ptc_audio_play(PTC_SE_TAB);
        request_parent_navigation(ui, (ui->model.parent_page + 1) % PTC_UI_PARENT_PAGE_COUNT, false);
        break;
    case PTC_UI_HIT_PARENT_REFRESH:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.parent_footer_focused = true;
        ui->model.parent_footer_selection = 0;
        if (ui->model.parent_page == PTC_UI_PARENT_SETTINGS) refresh_lan_remote_state(ui);
        refresh_disable_flag(ui);
        submit_status(ui);
        break;
    case PTC_UI_HIT_PARENT_STATUS:
        if (!ptc_ui_parent_status_alert_visible(&ui->model)) break;
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.parent_footer_focused = true;
        ui->model.parent_footer_selection = 1;
        activate_parent_status(ui);
        break;
    case PTC_UI_HIT_PARENT_BACK:
        ptc_audio_play(PTC_SE_CANCEL);
        request_parent_navigation(ui, -1, true);
        break;
    case PTC_UI_HIT_PARENT_TAB:
        ptc_audio_play(PTC_SE_TAB);
        request_parent_navigation(ui, hit.index, false);
        break;
    case PTC_UI_HIT_PARENT_CARD:
        if (ui->waiting && !ptc_ui_parent_read_only_action(&ui->model, hit.index)) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PLEASE_WAIT_UNTIL_THE_CURRENT_OPERATION_IS));
        } else {
            ptc_audio_play(PTC_SE_CONFIRM);
            ui->model.header_language_focused = false;
            ui->model.parent_footer_focused = false;
            ui->model.selected_index = hit.index;
            if (ui->model.parent_page == PTC_UI_PARENT_PLAN &&
                ui->model.plan_page == PTC_UI_PLAN_PAGE_HOLIDAY &&
                (hit.index == 1 || hit.index == 2)) {
                ui->model.holiday_last_rule = hit.index - 1;
            } else {
                handle_parent_action(ui);
            }
        }
        break;
    case PTC_UI_HIT_HOLIDAY_CALENDAR:
    case PTC_UI_HIT_CALENDAR_MANAGER:
        ui->model.selected_index = 6;
        open_calendar_manager(ui);
        break;
    case PTC_UI_HIT_CALENDAR_MANAGER_TAB:
        calendar_manager_select_tab(ui, hit.index);
        break;
    case PTC_UI_HIT_CALENDAR_MANAGER_ROW:
        calendar_manager_select_row(ui, hit.index);
        break;
    case PTC_UI_HIT_CALENDAR_MANAGER_NAV:
        calendar_manager_nav(ui, hit.index);
        break;
    case PTC_UI_HIT_HOLIDAY_PAGE_ACTION:
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_SUPPORT_GUIDE:
        ptc_audio_play(PTC_SE_POPUP);
        ptc_ui_open_support_guide(&ui->model);
        return;
    case PTC_UI_HIT_SUPPORT_EVENT:
        if (hit.index >= 0 && hit.index < ui->model.recent_event_count) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.selected_index = 6 + (ui->model.recent_event_count - 1 - hit.index);
            open_support_event(ui, hit.index);
        }
        break;
    case PTC_UI_HIT_FORECAST_DAY:
        if (hit.index >= 0 && hit.index < 7 && ui->model.forecast_available) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.selected_index = 7 + hit.index;
            ui->model.forecast_detail_day_offset = hit.index;
            ui->model.overlay = PTC_UI_OVERLAY_DAY_DECISION;
            ui->model.overlay_selection = hit.index;
        }
        break;
    case PTC_UI_HIT_LANGUAGE_SWITCH:
        ptc_audio_play(PTC_SE_POPUP);
        open_language_overlay(ui);
        break;
    case PTC_UI_HIT_HOME_DETAILS:
        ptc_audio_play(PTC_SE_POPUP);
        ptc_ui_open_home_details(&ui->model);
        break;
    case PTC_UI_HIT_HOME_RULES:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.selected_index = 11;
        ptc_ui_open_home_details_page(&ui->model, 1);
        break;
    case PTC_UI_HIT_HOME_DETAILS_ACTION:
        ui->model.home_details_focus = hit.index;
        if (hit.index == 2) {
            ptc_audio_play(PTC_SE_CANCEL);
            ptc_ui_home_details_back(&ui->model);
        } else if (hit.index == 1) {
            if (!ui->waiting) {
                ptc_audio_play(PTC_SE_CONFIRM);
                submit_status(ui);
            }
        } else {
            ptc_audio_play(PTC_SE_POPUP);
            ptc_ui_home_details_activate(&ui->model, 0);
        }
        break;
    case PTC_UI_HIT_DAY_DECISION_REFRESH:
        if (hit.index == 1) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.rules_dialog_open = true;
        } else if (!ui->waiting) {
            ptc_audio_play(PTC_SE_CONFIRM);
            submit_status(ui);
        }
        break;
    case PTC_UI_HIT_DAY_DECISION_PREV:
        if (ui->model.forecast_detail_day_offset > 0) {
            ui->model.forecast_detail_day_offset--;
            ui->model.overlay_selection = ui->model.forecast_detail_day_offset;
            ptc_audio_play(PTC_SE_POPUP);
        }
        break;
    case PTC_UI_HIT_DAY_DECISION_NEXT:
        if (ui->model.forecast_detail_day_offset < (int)PTC_RESULT_FORECAST_DAYS - 1) {
            ui->model.forecast_detail_day_offset++;
            ui->model.overlay_selection = ui->model.forecast_detail_day_offset;
            ptc_audio_play(PTC_SE_POPUP);
        }
        break;
    case PTC_UI_HIT_LAN_REMOTE_ACTION:
        if (hit.index == PTC_UI_LAN_REMOTE_REFRESH) handle_lan_remote_input(ui, HidNpadButton_Y);
        else {
            ui->model.overlay_selection = hit.index;
            handle_lan_remote_input(ui, HidNpadButton_A);
        }
        break;
    case PTC_UI_HIT_OVERLAY_CANCEL:
        if (ui->model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW ||
            ui->model.overlay == PTC_UI_OVERLAY_LAN_REMOTE ||
            ui->model.overlay == PTC_UI_OVERLAY_HOME_DETAILS ||
            ui->model.overlay == PTC_UI_OVERLAY_NOTICE_DETAILS ||
            ui->model.overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP ||
            ui->model.overlay == PTC_UI_OVERLAY_DAY_DECISION ||
            ui->model.overlay == PTC_UI_OVERLAY_PARENT_EXPORT_RESULT) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_AUTH_ERROR) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_GRANT_LOCAL ||
            ui->model.overlay == PTC_UI_OVERLAY_CREDENTIAL ||
            ui->model.overlay == PTC_UI_OVERLAY_CREDENTIAL_LEAVE) {
            if (ui->model.overlay == PTC_UI_OVERLAY_GRANT_LOCAL) {
                ui->model.overlay_selection = PTC_UI_GRANT_LOCAL_BACK;
            }
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_CALENDAR_FORMAT) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_THEME) {
            /* 返回键放弃未提交的主题草稿并恢复已保存外观。 */
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_CODE_RESULT) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_CONFIRM &&
                   (ui->model.operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION ||
                    ui->model.operation == PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY ||
                    ui->model.operation == PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY)) {
            ui->model.overlay_selection = 0;
            handle_overlay_input(ui, HidNpadButton_A);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_HOLIDAY_LEAVE ||
                   ui->model.overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else if (ui->model.overlay == PTC_UI_OVERLAY_CONFIRM &&
                   (ui->model.operation == PTC_UI_OPERATION_SAVE_BEDTIME ||
                    ui->model.operation == PTC_UI_OPERATION_SAVE_WEEKLY)) {
            handle_overlay_input(ui, HidNpadButton_B);
        } else {
            ptc_audio_play(PTC_SE_CANCEL);
            ptc_ui_cancel_overlay(&ui->model);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_MODIFICATION_CANCELED));
        }
        break;
    case PTC_UI_HIT_OVERLAY_CONFIRM:
        if (ui->model.overlay == PTC_UI_OVERLAY_PASSCODE_EDITOR) {
            handle_overlay_input(ui, HidNpadButton_Plus);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW) {
            handle_overlay_input(ui, HidNpadButton_A);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY ||
            ui->model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY) {
            handle_overlay_input(ui, HidNpadButton_X);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_CODE_RESULT) {
            handle_overlay_input(ui, HidNpadButton_A);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_HOLIDAY_LEAVE ||
            ui->model.overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) {
            handle_overlay_input(ui, HidNpadButton_A);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_SUPPORT_EVENT) {
            handle_overlay_input(ui, HidNpadButton_A);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_HOLIDAY_CALENDAR) {
            handle_overlay_input(ui, HidNpadButton_A);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_CONFIRM &&
            (ui->model.operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION ||
             ui->model.operation == PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY ||
             ui->model.operation == PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY)) {
            ui->model.overlay_selection = 1;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_CREDENTIAL) {
            ui->model.overlay_selection = PTC_UI_CREDENTIAL_SAVE;
        } else if (ui->model.overlay == PTC_UI_OVERLAY_CREDENTIAL_LEAVE) {
            ui->model.overlay_selection = 1;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_CONFIRM && ui->model.confirm_hold_required) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_TO_AVOID_MISOPERATION_PLEASE_PRESS_AND_HOLD));
        } else {
            handle_overlay_input(ui, ptc_ui_overlay_primary_uses_plus(ui->model.overlay)
                ? HidNpadButton_Plus : HidNpadButton_A);
        }
        break;
    case PTC_UI_HIT_OVERLAY_DISCARD:
        ptc_audio_play(PTC_SE_CANCEL);
        if (ui->model.overlay == PTC_UI_OVERLAY_SCHEDULED) {
            if (!ui->waiting && ptc_ui_scheduled_dirty(&ui->model)) {
                ui->model.draft_scheduled_override = ui->model.scheduled_override;
                snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_MODIFICATION_CANCELED));
            }
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_AUTONOMY) {
            if (!ui->waiting &&
                ui->model.draft_autonomy_policy.daily_buffer_minutes !=
                    ui->model.autonomy_policy.daily_buffer_minutes) {
                ui->model.draft_autonomy_policy = ui->model.autonomy_policy;
                ui->model.overlay_selection = ui->model.draft_autonomy_policy.daily_buffer_minutes / 5;
                if (ui->model.overlay_selection < 0 || ui->model.overlay_selection > 3)
                    ui->model.overlay_selection = 0;
                snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_MODIFICATION_CANCELED));
            }
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_HOLIDAY_LEAVE ||
            ui->model.overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE) {
            handle_overlay_input(ui, HidNpadButton_X);
            break;
        }
        if (ui->model.overlay == PTC_UI_OVERLAY_CREDENTIAL_LEAVE) {
            ui->model.overlay_selection = 0;
        }
        handle_overlay_input(ui, HidNpadButton_X);
        break;
    case PTC_UI_HIT_HISTORY_PREV:
        handle_overlay_input(ui, HidNpadButton_ZL);
        break;
    case PTC_UI_HIT_HISTORY_NEXT:
        handle_overlay_input(ui, HidNpadButton_ZR);
        break;
    case PTC_UI_HIT_SCHEDULED_FIELD:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_SCHEDULED_QUICK:
        if (ui->waiting || ui->model.disable_flag_present) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        {
            PtcScheduledOverride *draft = &ui->model.draft_scheduled_override;
            uint32_t duration = draft->end_day_index >= draft->start_day_index
                ? (uint32_t)draft->end_day_index - draft->start_day_index + 1u : 1u;
            if (hit.index == 0 || hit.index == 2) {
                int delta = hit.index == 0 ? -1 : 1;
                int start = (int)draft->start_day_index + delta;
                if (start < (int)ui->model.day_index) start = ui->model.day_index;
                if (start > 65535 - (int)duration + 1) start = 65535 - (int)duration + 1;
                draft->start_day_index = (uint16_t)start;
                draft->end_day_index = (uint16_t)(start + (int)duration - 1);
                ui->model.overlay_selection = 1;
                ptc_audio_play(PTC_SE_STEP);
            } else if (hit.index == 1) {
                ui->model.overlay_selection = 1;
                ptc_audio_play(PTC_SE_POPUP);
                open_date_range_start_numpad(ui, PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE);
            } else if (hit.index >= 3 && hit.index <= 5) {
                static const uint32_t DAYS[] = {3, 7, 14};
                uint32_t next = DAYS[hit.index - 3];
                if ((uint32_t)draft->start_day_index + next - 1u > UINT16_MAX)
                    next = (uint32_t)(UINT16_MAX - draft->start_day_index + 1u);
                draft->end_day_index = (uint16_t)(draft->start_day_index + next - 1u);
                ui->model.overlay_selection = 2;
                ptc_audio_play(PTC_SE_STEP);
            } else if (hit.index == 6) {
                ui->model.overlay_selection = 2;
                ptc_audio_play(PTC_SE_POPUP);
                open_date_range_span_numpad(ui, PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE);
            } else if (hit.index == 7 || hit.index == 8) {
                ui->model.overlay_selection = 3;
                draft->rule.mode = hit.index == 7 ? PTC_RULE_MODE_LIMIT : PTC_RULE_MODE_UNLIMITED;
                ptc_audio_play(PTC_SE_TOGGLE);
            } else if (hit.index >= 9 && hit.index <= 12) {
                static const uint16_t QUOTA_PRESETS[] = {60, 90, 120, 180};
                ui->model.overlay_selection = 3;
                draft->rule.mode = PTC_RULE_MODE_LIMIT;
                draft->rule.minutes = QUOTA_PRESETS[hit.index - 9];
                ptc_audio_play(PTC_SE_STEP);
            } else if (hit.index == 13) {
                ui->model.overlay_selection = 3;
                draft->rule.mode = PTC_RULE_MODE_LIMIT;
                ptc_audio_play(PTC_SE_POPUP);
                edit_scheduled_minutes(ui);
            }
        }
        break;
    case PTC_UI_HIT_AUTONOMY_OPTION:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.overlay_selection = hit.index;
        ui->model.draft_autonomy_policy.daily_buffer_minutes = (uint16_t)(hit.index * 5);
        break;
    case PTC_UI_HIT_EYE_CARE_FIELD:
        ptc_audio_play(PTC_SE_STEP);
        if (hit.index == 0) {
            ui->model.overlay_selection = 0;
            ui->model.draft_eye_care_policy.enabled = !ui->model.draft_eye_care_policy.enabled;
        } else {
            static const int deltas[] = {-10, -1, 1, 10};
            uint16_t *value = hit.index <= 4 ? &ui->model.draft_eye_care_policy.play_minutes
                : &ui->model.draft_eye_care_policy.rest_minutes;
            ui->model.overlay_selection = hit.index <= 4 ? 1 : 2;
            *value = ptc_ui_adjust_minutes(*value, deltas[(hit.index - 1) % 4],
                1u, hit.index <= 4 ? 240u : 60u);
        }
        break;
    case PTC_UI_HIT_DOCK_FIELD:
        dock_page_action(ui, hit.index, 0);
        break;
    case PTC_UI_HIT_DOCK_PRESET:
        if (!ui->waiting && !ui->model.disable_flag_present && hit.index >= 0 && hit.index < 4) {
            static const uint16_t DOCK_PRESETS[] = {15, 30, 45, 60};
            ptc_audio_play(PTC_SE_STEP);
            ui->model.dock_field_focus = 2;
            ui->model.draft_dock_policy.force_docked = false;
            ui->model.draft_dock_policy.undocked_limit_enabled = true;
            ui->model.draft_dock_policy.undocked_daily_minutes = DOCK_PRESETS[hit.index];
            ui->model.dock_dirty = ptc_ui_dock_dirty(&ui->model);
        }
        break;
    case PTC_UI_HIT_DOCK_STEP:
        dock_page_action(ui, 2, hit.index == 0 ? -5 : 5);
        break;
    case PTC_UI_HIT_DOCK_VALUE:
        dock_page_action(ui, 2, 0);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_MASTER:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.draft_eye_care_policy.enabled = !ui->model.draft_eye_care_policy.enabled;
        ui->model.eye_care_field_focus = 0;
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_PLAY_PRESET:
        {
            static const uint16_t PLAY_PRESETS[] = {20, 30, 40, 60};
            if (hit.index >= 0 && hit.index < 4) {
                ptc_audio_play(PTC_SE_STEP);
                ui->model.draft_eye_care_policy.play_minutes = PLAY_PRESETS[hit.index];
                ui->model.eye_care_field_focus = 1;
                ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
            }
        }
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_PLAY_DEC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_eye_care_policy.play_minutes = ptc_ui_adjust_minutes(
            ui->model.draft_eye_care_policy.play_minutes, -1, 1, 240);
        ui->model.eye_care_field_focus = 1;
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_PLAY_INC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_eye_care_policy.play_minutes = ptc_ui_adjust_minutes(
            ui->model.draft_eye_care_policy.play_minutes, 1, 1, 240);
        ui->model.eye_care_field_focus = 1;
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_PLAY_VAL:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.eye_care_field_focus = 1;
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_EYE_CARE_PLAY, PTC_UI_OVERLAY_NONE,
                           ptc_ui_text(PTC_UI_T_EYE_CARE_PLAY),
                           ptc_ui_text(PTC_UI_T_EYE_CARE_PLAY_SUBTITLE),
                           3, 1, 240, ui->model.draft_eye_care_policy.play_minutes);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_REST_PRESET:
        {
            static const uint16_t REST_PRESETS[] = {5, 10, 15, 20};
            if (hit.index >= 0 && hit.index < 4) {
                ptc_audio_play(PTC_SE_STEP);
                ui->model.draft_eye_care_policy.rest_minutes = REST_PRESETS[hit.index];
                ui->model.eye_care_field_focus = 2;
                ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
            }
        }
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_REST_DEC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_eye_care_policy.rest_minutes = ptc_ui_adjust_minutes(
            ui->model.draft_eye_care_policy.rest_minutes, -1, 1, 60);
        ui->model.eye_care_field_focus = 2;
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_REST_INC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_eye_care_policy.rest_minutes = ptc_ui_adjust_minutes(
            ui->model.draft_eye_care_policy.rest_minutes, 1, 1, 60);
        ui->model.eye_care_field_focus = 2;
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_REST_VAL:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.eye_care_field_focus = 2;
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_EYE_CARE_REST, PTC_UI_OVERLAY_NONE,
                           ptc_ui_text(PTC_UI_T_EYE_CARE_REST),
                           ptc_ui_text(PTC_UI_T_EYE_CARE_REST_SUBTITLE),
                           2, 1, 60, ui->model.draft_eye_care_policy.rest_minutes);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_SAVE:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.eye_care_field_focus = 3;
        submit_eye_care_policy(ui);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_SKIP:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.eye_care_field_focus = 4;
        submit_eye_care_skip(ui);
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_RULES:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.eye_care_field_focus = 5;
        ui->model.overlay = PTC_UI_OVERLAY_EYE_CARE_RULES;
        break;
    case PTC_UI_HIT_EYE_CARE_PAGE_DISCARD:
        ui->model.eye_care_field_focus = 6;
        if (ui->model.eye_care_dirty) {
            ptc_audio_play(PTC_SE_CANCEL);
            ui->model.draft_eye_care_policy = ui->model.eye_care_policy;
            ui->model.eye_care_dirty = false;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                     ptc_ui_text(PTC_UI_T_MODIFICATION_CANCELED));
        }
        break;
    case PTC_UI_HIT_QUICK_ADD_OPTION:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 1;
        ui->model.today_quick_add_option = hit.index;
        handle_parent_action(ui);
        break;
    case PTC_UI_HIT_BEDTIME_SECTION:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.bedtime_master_focused = false;
        select_bedtime_section(ui, hit.index);
        break;
    case PTC_UI_HIT_BEDTIME_MANAGE:
        ptc_audio_play(PTC_SE_CONFIRM);
        if (hit.index == 0) handle_today_action_ready(ui, PTC_UI_OPERATION_SKIP_BEDTIME);
        else request_clear_bedtime_skip(ui);
        break;
    case PTC_UI_HIT_BEDTIME_MASTER_SWITCH:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.bedtime_master_focused = true;
        ui->model.bedtime_section_focused = false;
        if (!ui->model.disable_flag_present) {
            ui->model.draft_bedtime_policy.enabled = !ui->model.draft_bedtime_policy.enabled;
            update_bedtime_dirty(ui);
            snprintf(ui->model.message, sizeof(ui->model.message), ptc_ui_text(PTC_UI_T_BEDTIME_MASTER_SWITCH_DRAFT_IS_S_SAVE),
                     ui->model.draft_bedtime_policy.enabled ? ptc_ui_text(PTC_UI_T_ON) : ptc_ui_text(PTC_UI_T_OFF));
        }
        break;
    case PTC_UI_HIT_BEDTIME_FIELD:
        if (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHOOL) {
            ui->model.bedtime_master_focused = false;
            ui->model.bedtime_section_focused = false;
            if (hit.index == PTC_UI_SCHOOL_DATE_MODE) {
                static const PtcBedtimeOverrideMode S_MODES[3] = {
                    PTC_BEDTIME_OVERRIDE_INHERIT,
                    PTC_BEDTIME_OVERRIDE_DISABLED,
                    PTC_BEDTIME_OVERRIDE_CUSTOM
                };
                PtcUiRect r = ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_SCHOOL, PTC_UI_SCHOOL_DATE_MODE);
                int seg = (r.w > 0) ? ((x - r.x) * 3 / r.w) : 0;
                if (seg < 0) seg = 0;
                if (seg > 2) seg = 2;
                ptc_audio_play(PTC_SE_TOGGLE);
                school_set_date_mode(ui, S_MODES[seg]);
            } else {
                school_page_action(ui, hit.index);
            }
            break;
        }
        ui->model.bedtime_master_focused = false;
        ui->model.bedtime_section_focused = false;
        ui->model.selected_index = hit.index;
        if (ui->model.parent_page == PTC_UI_PARENT_PLAN &&
            ui->model.plan_page == PTC_UI_PLAN_PAGE_BEDTIME) {
            if (ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY && hit.index < 7) {
                int day = ptc_ui_weekday_for_display_slot(hit.index);
                ui->model.bedtime_editor_day = day;
                ptc_audio_play(PTC_SE_FOCUS);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY && hit.index == 11) {
                if (!ui->model.disable_flag_present) {
                    int day = ui->model.bedtime_editor_day;
                    if (day < 0 || day >= 7) day = 1;
                    ptc_audio_play(PTC_SE_TOGGLE);
                    ui->model.draft_bedtime_policy.week[day].enabled =
                        !ui->model.draft_bedtime_policy.week[day].enabled;
                    update_bedtime_dirty(ui);
                } else {
                    ptc_audio_play(PTC_SE_ERROR);
                }
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY &&
                       (hit.index == 12 || hit.index == 13)) {
                int day = ui->model.bedtime_editor_day;
                if (day < 0 || day >= 7) day = 1;
                if (!ui->model.disable_flag_present && ui->model.draft_bedtime_policy.week[day].enabled) {
                    ptc_audio_play(PTC_SE_POPUP);
                    open_bedtime_time_editor(ui, hit.index == 12
                        ? PTC_UI_BEDTIME_TIME_START : PTC_UI_BEDTIME_TIME_END);
                } else {
                    ptc_audio_play(PTC_SE_ERROR);
                }
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY &&
                       hit.index >= 14 && hit.index <= 18) {
                if (!ui->model.disable_flag_present) {
                    ptc_audio_play(PTC_SE_STEP);
                    apply_bedtime_preset(ui, hit.index - 14);
                } else {
                    ptc_audio_play(PTC_SE_ERROR);
                }
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY &&
                       (hit.index == 7 || hit.index == 8)) {
                ptc_audio_play(PTC_SE_POPUP);
                ui->model.overlay = PTC_UI_OVERLAY_BEDTIME_BULK;
                ui->model.overlay_selection = hit.index - 7;
                snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_COPY_WEEKLY_BEDTIME_WINDOW));
                snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
                    "%s", ptc_ui_text(PTC_UI_T_COPIES_THE_COMPLETE_SWITCHES_AND_TIME_OF));
            } else if ((ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY && hit.index == 9) ||
                       (ui->model.bedtime_section == PTC_UI_BEDTIME_CALENDAR && hit.index == 3) ||
                       (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 4)) {
                ptc_audio_play(PTC_SE_CANCEL);
                discard_bedtime_draft(ui);
            } else if ((ui->model.bedtime_section == PTC_UI_BEDTIME_WEEKLY && hit.index == 10) ||
                       (ui->model.bedtime_section == PTC_UI_BEDTIME_CALENDAR && hit.index == 4) ||
                       (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 5)) {
                ptc_audio_play(PTC_SE_CONFIRM);
                save_bedtime_from_page(ui);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_CALENDAR &&
                       hit.index == PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD) {
                ui->model.parent_footer_focused = false;
                open_calendar_manager(ui);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_CALENDAR && hit.index == 0) {
                ptc_audio_play(PTC_SE_TOGGLE);
                ui->model.draft_bedtime_policy.calendar_enabled =
                    !ui->model.draft_bedtime_policy.calendar_enabled;
                update_bedtime_dirty(ui);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_CALENDAR && hit.index <= 2) {
                ptc_audio_play(PTC_SE_POPUP);
                open_bedtime_special_editor(ui, hit.index - 1);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 0) {
                ptc_audio_play(PTC_SE_TOGGLE);
                ui->model.draft_bedtime_policy.scheduled_override.present =
                    !ui->model.draft_bedtime_policy.scheduled_override.present;
                update_bedtime_dirty(ui);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 1) {
                ptc_audio_play(PTC_SE_POPUP);
                open_date_range_start_numpad(ui, PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 2) {
                ptc_audio_play(PTC_SE_POPUP);
                open_date_range_span_numpad(ui, PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED);
            } else if (ui->model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && hit.index == 3) {
                ptc_audio_play(PTC_SE_POPUP);
                open_bedtime_special_editor(ui, 2);
            }
        }
        break;
    case PTC_UI_HIT_BEDTIME_OVERLAY_FIELD:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_BEDTIME_PRESET:
        ptc_audio_play(PTC_SE_STEP);
        apply_bedtime_preset(ui, hit.index);
        break;
    case PTC_UI_HIT_MINUTES_INC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_minutes = ptc_ui_adjust_minutes(ui->model.draft_minutes, 5, ui->model.minimum_minutes, ui->model.maximum_minutes);
        break;
    case PTC_UI_HIT_MINUTES_DEC:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_minutes = ptc_ui_adjust_minutes(ui->model.draft_minutes, -5, ui->model.minimum_minutes, ui->model.maximum_minutes);
        break;
    case PTC_UI_HIT_MINUTES_INC_LARGE:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_minutes = ptc_ui_adjust_minutes(ui->model.draft_minutes, 15, ui->model.minimum_minutes, ui->model.maximum_minutes);
        break;
    case PTC_UI_HIT_MINUTES_DEC_LARGE:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.draft_minutes = ptc_ui_adjust_minutes(ui->model.draft_minutes, -15, ui->model.minimum_minutes, ui->model.maximum_minutes);
        break;
    case PTC_UI_HIT_MINUTES_VALUE:
        ptc_audio_play(PTC_SE_POPUP);
        edit_overlay_minutes(ui);
        break;
    case PTC_UI_HIT_WEEKLY_DAY:
        ptc_audio_play(PTC_SE_FOCUS);
        ui->model.editor_index = hit.index;
        for (int slot = 0; slot < 7; ++slot) {
            if (ptc_ui_weekday_for_display_slot(slot) == hit.index) {
                ui->model.weekly_grid_slot = slot;
                ui->model.weekly_last_day_slot = slot;
                break;
            }
        }
        ui->model.selected_index = 0;
        break;
    case PTC_UI_HIT_WEEKLY_BULK:
        ui->model.selected_index = 2;
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_IS_IN_EMERGENCY_DEACTIVATION_BATCH_OPERATIONS_ARE));
        } else {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.overlay = PTC_UI_OVERLAY_WEEKLY_BULK;
            ui->model.overlay_selection = 0;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_BATCH_QUICK_OPERATIONS));
            snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_COPIES_THE_COMPLETE_DRAFT_RULE_FOR_THE));
        }
        break;
    case PTC_UI_HIT_WEEKLY_BULK_TARGET:
        ptc_audio_play(PTC_SE_FOCUS);
        ui->model.overlay_selection = hit.index;
        break;
    case PTC_UI_HIT_ALBUM_ACTION:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_ALBUM_REFRESH:
        ptc_audio_play(PTC_SE_CONFIRM);
        handle_overlay_input(ui, HidNpadButton_Y);
        break;
    case PTC_UI_HIT_WEEKLY_MODE_SEG:
        ui->model.selected_index = 1;
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
        } else {
            PtcRuleMode want = (hit.index == 1) ? PTC_RULE_MODE_UNLIMITED : PTC_RULE_MODE_LIMIT;
            PtcDayRule *day = &ui->model.draft_week[ui->model.editor_index];
            if (day->mode != want) {
                ptc_audio_play(PTC_SE_TOGGLE);
                day->mode = want;
                update_weekly_dirty(ui);
                if (want == PTC_RULE_MODE_LIMIT) {
                    snprintf(ui->model.message, sizeof(ui->model.message),
                             ptc_ui_text(PTC_UI_T_PREVIOUS_DAILY_LIMIT_RESTORED_U_MIN), (unsigned int)day->minutes);
                }
            }
        }
        break;
    case PTC_UI_HIT_WEEKLY_STEP:
        ui->model.selected_index = (hit.index == 0) ? 11 : 12;
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
        } else if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            int delta = (hit.index == 0) ? -15 : 15;
            uint16_t next = ptc_ui_adjust_minutes(ui->model.draft_week[ui->model.editor_index].minutes, delta, 1, 1440);
            if (next != ui->model.draft_week[ui->model.editor_index].minutes) {
                ptc_audio_play(PTC_SE_STEP);
                ui->model.draft_week[ui->model.editor_index].minutes = next;
                update_weekly_dirty(ui);
            } else {
                ptc_audio_play(PTC_SE_ERROR);
            }
        } else {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THIS_DAY_IS_UNLIMITED_SELECT_CHANGE_MODE));
        }
        break;
    case PTC_UI_HIT_WEEKLY_PRESET:
        if (hit.index >= 0 && hit.index < 5) {
            ui->model.selected_index = 6 + hit.index;
            if (weekly_editing_blocked(ui)) {
                ptc_audio_play(PTC_SE_ERROR);
            } else {
                ptc_audio_play(PTC_SE_STEP);
                ui->model.draft_week[ui->model.editor_index].mode = PTC_RULE_MODE_LIMIT;
                ui->model.draft_week[ui->model.editor_index].minutes = ptc_ui_weekly_preset_minutes(hit.index);
                update_weekly_dirty(ui);
            }
        }
        break;
    case PTC_UI_HIT_WEEKLY_MODE:
        if (hit.index >= 0 && hit.index < 7) {
            ui->model.editor_index = hit.index;
            for (int slot = 0; slot < 7; ++slot) {
                if (ptc_ui_weekday_for_display_slot(slot) == hit.index) {
                    ui->model.weekly_grid_slot = slot;
                    ui->model.weekly_last_day_slot = slot;
                    break;
                }
            }
        }
        ui->model.selected_index = ui->model.overlay == PTC_UI_OVERLAY_NONE ? 1 : 0;
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.draft_week[ui->model.editor_index].mode =
            ptc_ui_next_rule_mode(ui->model.draft_week[ui->model.editor_index].mode);
        update_weekly_dirty(ui);
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            snprintf(ui->model.message, sizeof(ui->model.message), ptc_ui_text(PTC_UI_T_PREVIOUS_DAILY_LIMIT_RESTORED_U_MIN),
                     (unsigned int)ui->model.draft_week[ui->model.editor_index].minutes);
        }
        break;
    case PTC_UI_HIT_WEEKLY_MIN_UP:
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            ptc_audio_play(PTC_SE_STEP);
            ui->model.draft_week[ui->model.editor_index].minutes =
                ptc_ui_adjust_minutes(ui->model.draft_week[ui->model.editor_index].minutes, 15, 1, 1440);
            update_weekly_dirty(ui);
        }
        break;
    case PTC_UI_HIT_WEEKLY_MIN_DOWN:
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            ptc_audio_play(PTC_SE_STEP);
            ui->model.draft_week[ui->model.editor_index].minutes =
                ptc_ui_adjust_minutes(ui->model.draft_week[ui->model.editor_index].minutes, -15, 1, 1440);
            update_weekly_dirty(ui);
        }
        break;
    case PTC_UI_HIT_WEEKLY_MIN_DEC:
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            ptc_audio_play(PTC_SE_STEP);
            ui->model.draft_week[ui->model.editor_index].minutes =
                ptc_ui_adjust_minutes(ui->model.draft_week[ui->model.editor_index].minutes, -5, 1, 1440);
            update_weekly_dirty(ui);
        }
        break;
    case PTC_UI_HIT_WEEKLY_MIN_INC:
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            ptc_audio_play(PTC_SE_STEP);
            ui->model.draft_week[ui->model.editor_index].minutes =
                ptc_ui_adjust_minutes(ui->model.draft_week[ui->model.editor_index].minutes, 5, 1, 1440);
            update_weekly_dirty(ui);
        }
        break;
    case PTC_UI_HIT_WEEKLY_MIN_INPUT:
        if (hit.index >= 0 && hit.index < 7) {
            ui->model.editor_index = hit.index;
            for (int slot = 0; slot < 7; ++slot) {
                if (ptc_ui_weekday_for_display_slot(slot) == hit.index) {
                    ui->model.weekly_grid_slot = slot;
                    ui->model.weekly_last_day_slot = slot;
                    break;
                }
            }
        }
        ui->model.selected_index = ui->model.overlay == PTC_UI_OVERLAY_NONE ? 5 : 0;
        if (weekly_editing_blocked(ui)) {
            ptc_audio_play(PTC_SE_ERROR);
            break;
        }
        if (ui->model.draft_week[ui->model.editor_index].mode == PTC_RULE_MODE_LIMIT) {
            ptc_audio_play(PTC_SE_POPUP);
            edit_weekly_minutes(ui);
        } else {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_MODE_IS_UNLIMITED_PLEASE_SWITCH));
        }
        break;
    case PTC_UI_HIT_HOLIDAY_ENABLE:
        ui->model.selected_index = 0;
        if (ui->model.disable_flag_present) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_IN_EMERGENCY_DEACTIVATION_THE_RULES_ARE_TEMPORARILY));
        } else {
            ptc_audio_play(PTC_SE_TOGGLE);
            ui->model.draft_holiday_enabled = !ui->model.draft_holiday_enabled;
            update_holiday_dirty(ui);
        }
        break;
    case PTC_UI_HIT_HOLIDAY_MODE:
        ui->model.selected_index = hit.index + 1;
        ui->model.holiday_last_rule = hit.index;
        if (ui->model.disable_flag_present) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_IN_EMERGENCY_DEACTIVATION_THE_RULES_ARE_TEMPORARILY));
        } else if (hit.index == 0) {
            ptc_audio_play(PTC_SE_TOGGLE);
            ui->model.draft_holiday_rule.mode = ptc_ui_next_rule_mode(ui->model.draft_holiday_rule.mode);
            update_holiday_dirty(ui);
        } else if (hit.index == 1) {
            ptc_audio_play(PTC_SE_TOGGLE);
            ui->model.draft_makeup_workday_rule.mode = ptc_ui_next_rule_mode(ui->model.draft_makeup_workday_rule.mode);
            update_holiday_dirty(ui);
        }
        break;
    case PTC_UI_HIT_HOLIDAY_MINUTES:
        ui->model.selected_index = hit.index + 1;
        ui->model.holiday_last_rule = hit.index;
        if (ui->model.disable_flag_present) {
            ptc_audio_play(PTC_SE_ERROR);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_IN_EMERGENCY_DEACTIVATION_THE_RULES_ARE_TEMPORARILY));
        } else {
            ptc_audio_play(PTC_SE_POPUP);
            handle_parent_action(ui);
        }
        break;
    case PTC_UI_HIT_WEEKLY_SAVE:
        ui->model.selected_index = 4;
        ptc_audio_play(PTC_SE_CONFIRM);
        save_weekly_from_page(ui);
        break;
    case PTC_UI_HIT_WEEKLY_DISCARD:
        ui->model.selected_index = 3;
        ptc_audio_play(PTC_SE_CANCEL);
        if (ui->model.weekly_dirty) {
            memcpy(ui->model.draft_week, ui->model.current_week, sizeof(ui->model.draft_week));
            ui->model.weekly_dirty = false;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UNSAVED_WEEKLY_SCHEDULE_MODIFICATIONS_ABANDONED));
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_WEEKLY_PLAN_HAS_NOT_BEEN_MODIFIED));
        }
        break;
    case PTC_UI_HIT_CREDENTIAL_INPUT:
        ptc_audio_play(PTC_SE_KEYSTROKE);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_INPUT;
        handle_overlay_input(ui, HidNpadButton_X);
        break;
    case PTC_UI_HIT_CREDENTIAL_RANDOM:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_RANDOM;
        handle_overlay_input(ui, HidNpadButton_Y);
        break;
    case PTC_UI_HIT_CREDENTIAL_REVEAL:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_REVEAL;
        handle_overlay_input(ui, HidNpadButton_ZR);
        break;
    case PTC_UI_HIT_CREDENTIAL_DEMO:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = PTC_UI_CREDENTIAL_DEMO;
        handle_overlay_input(ui, HidNpadButton_R);
        break;
    case PTC_UI_HIT_GRANT_MANAGER_CARD:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_GRANT_GENERATE:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 6;
        generate_local_grant_code(ui);
        break;
    case PTC_UI_HIT_SHORTCUT_OPTION:
        ptc_audio_play(PTC_SE_FOCUS);
        select_setup_shortcut(ui, hit.index);
        break;
    case PTC_UI_HIT_SHORTCUT_PREFIX:
        ptc_audio_play(PTC_SE_FOCUS);
        if (hit.index == 1) {
            int idx = ui->model.setup_shortcut_index % 7;
            select_setup_shortcut(ui, idx);
        } else if (hit.index == 2) {
            int idx = 7 + (ui->model.setup_shortcut_index % 7);
            select_setup_shortcut(ui, idx);
        }
        break;
    case PTC_UI_HIT_SHORTCUT_DISABLE:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.shortcut_draft_enabled = false;
        break;
    case PTC_UI_HIT_SHORTCUT_HINT:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.shortcut_draft_show_hint = !ui->model.shortcut_draft_show_hint;
        break;
    case PTC_UI_HIT_ACTIVITY_FILTER:
        if (hit.index >= 0 && hit.index < PTC_UI_ACTIVITY_FILTER_COUNT) {
            ptc_audio_play(PTC_SE_FOCUS);
            ui->model.activity_detail_open = false;
            ui->model.activity_history_filter = hit.index;
            ui->model.activity_history_page = 0;
            ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_FILTER;
            ui->model.activity_focus_index = hit.index;
        }
        break;
    case PTC_UI_HIT_ACTIVITY_TAB:
        if (hit.index == 0 || hit.index == 1) {
            ptc_audio_play(PTC_SE_TAB);
            ui->model.activity_detail_open = false;
            ui->model.activity_overlay_tab = hit.index;
            ui->model.activity_focus_zone = hit.index == 0
                ? PTC_UI_ACTIVITY_FOCUS_MAIN : PTC_UI_ACTIVITY_FOCUS_FILTER;
            ui->model.activity_focus_index = hit.index == 0
                ? 0 : ui->model.activity_history_filter;
        }
        break;
    case PTC_UI_HIT_USAGE_RANGE:
        if (hit.index == 0 || hit.index == 1) {
            ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_RANGE;
            ui->model.activity_focus_index = hit.index;
            if (ui->model.usage_history_range != hit.index) {
                ptc_audio_play(PTC_SE_TAB);
                ui->model.usage_history_range = hit.index;
                ptc_ui_select_usage_day(&ui->model, ui->model.usage_history_selected_offset);
            }
        }
        break;
    case PTC_UI_HIT_USAGE_DAY:
        ptc_audio_play(PTC_SE_FOCUS);
        ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
        ptc_ui_select_usage_day(&ui->model, hit.index);
        break;
    case PTC_UI_HIT_USAGE_TIMELINE_SLOT:
        if (hit.index >= 0 && hit.index < (int)PTC_USAGE_TIMELINE_SLOTS) {
            ptc_audio_play(PTC_SE_FOCUS);
            ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_TIMELINE;
            ui->model.usage_timeline_selected_slot = hit.index;
        }
        break;
    case PTC_UI_HIT_ACTIVITY_ROW: {
        int rec_idx = ptc_ui_activity_record_index_for_row(&ui->model, hit.index);
        if (rec_idx >= 0) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_LIST;
            ui->model.activity_focus_index = hit.index;
            ui->model.activity_detail_record_index = rec_idx;
            ui->model.activity_detail_open = true;
        }
        break;
    }
    case PTC_UI_HIT_REDEMPTION_ROW: {
        int rec_idx = ptc_ui_redemption_record_index_for_row(&ui->model, hit.index);
        if (rec_idx >= 0) {
            ptc_audio_play(PTC_SE_POPUP);
            ui->model.redemption_focus_zone = 0;
            ui->model.redemption_focus_index = hit.index;
            ui->model.redemption_detail_record_index = rec_idx;
            ui->model.redemption_detail_open = true;
        }
        break;
    }
    case PTC_UI_HIT_HISTORY_DETAIL_PREV:
        ptc_audio_play(PTC_SE_STEP);
        if (ui->model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY)
            (void)ptc_ui_activity_step_detail(&ui->model, -1);
        else if (ui->model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY)
            (void)ptc_ui_redemption_step_detail(&ui->model, -1);
        break;
    case PTC_UI_HIT_HISTORY_DETAIL_NEXT:
        ptc_audio_play(PTC_SE_STEP);
        if (ui->model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY)
            (void)ptc_ui_activity_step_detail(&ui->model, 1);
        else if (ui->model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY)
            (void)ptc_ui_redemption_step_detail(&ui->model, 1);
        break;
    case PTC_UI_HIT_HISTORY_DETAIL_CLOSE:
        ptc_audio_play(PTC_SE_CANCEL);
        ui->model.activity_detail_open = false;
        ui->model.redemption_detail_open = false;
        break;
    case PTC_UI_HIT_THEME_OPTION:
        /* 点选只更新草稿并即时预览；保存仍走底栏主按钮或 A。 */
        ptc_audio_play(PTC_SE_FOCUS);
        if (hit.index < 3) theme_draft_select_mode(ui, (PtcUiThemePreference)hit.index);
        else theme_draft_select_style(ui, (PtcUiThemeStyle)(hit.index - 3));
        break;
    case PTC_UI_HIT_LANGUAGE_OPTION:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.overlay_selection = hit.index;
        handle_overlay_input(ui, HidNpadButton_A);
        break;
    case PTC_UI_HIT_QR_EXPORT:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 5;
        export_parent_import(ui);
        break;
    case PTC_UI_HIT_QR_REVEAL:
        ptc_audio_play(PTC_SE_CONFIRM);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 5;
        toggle_pairing_qr(ui);
        break;
    case PTC_UI_HIT_GRANT_OFFLINE_SOURCE:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.header_language_focused = false;
        ui->model.grant_offline_html_source = (hit.index == 1) ? 2u : 1u;
        break;
    case PTC_UI_HIT_GRANT_TYPE_TAB:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        if (hit.index == 1) {
            ui->model.selected_index = 12;
            select_grant_hub_mode(ui, 3);
        } else {
            int back_mode = ui->model.grant_last_onetime_mode;
            if (back_mode < 0 || back_mode > 2) back_mode = 0;
            ui->model.selected_index = back_mode;
            select_grant_hub_mode(ui, back_mode);
        }
        break;
    case PTC_UI_HIT_GRANT_LOCAL_DATE:
        ptc_audio_play(PTC_SE_STEP);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 24 + hit.index;
        select_grant_local_date_mode(ui, hit.index);
        break;
    case PTC_UI_HIT_GRANT_HUB_MODE:
        ptc_audio_play(PTC_SE_TAB);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = (hit.index == 3) ? 12 : hit.index;
        select_grant_hub_mode(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_ACTION:
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        if (hit.index == 0) {
            ui->model.selected_index = 13;
            ptc_audio_play(PTC_SE_TOGGLE);
            toggle_passcode_reveal(ui);
        } else if (hit.index == 1) {
            ui->model.selected_index = 14;
            ptc_audio_play(PTC_SE_POPUP);
            open_passcode_editor(ui, -1);
        } else if (hit.index == 2) {
            ui->model.selected_index = 27;
            ptc_audio_play(PTC_SE_POPUP);
            open_redemption_history(ui);
        }
        break;
    case PTC_UI_HIT_PASSCODE_ROW:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 15 + hit.index;
        ui->model.passcode_selected_index = hit.index;
        open_passcode_editor(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_EDITOR_FIELD:
        ptc_audio_play(PTC_SE_CONFIRM);
        handle_passcode_editor_field(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_EDITOR_PRESET:
        ptc_audio_play(PTC_SE_STEP);
        handle_passcode_editor_preset(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_EDITOR_PERIOD:
        ptc_audio_play(PTC_SE_STEP);
        handle_passcode_editor_period(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_EDITOR_DAY_FILTER:
        ptc_audio_play(PTC_SE_STEP);
        handle_passcode_editor_day_filter(ui, hit.index);
        break;
    case PTC_UI_HIT_PASSCODE_EDITOR_MINUTE:
        ptc_audio_play(PTC_SE_STEP);
        handle_passcode_editor_minute_chip(ui, hit.index);
        break;
    case PTC_UI_HIT_NUMPAD_MODE_TOGGLE:
        ptc_audio_play(PTC_SE_TOGGLE);
        if (hit.index == 0) toggle_numpad_code_mask(ui);
        else toggle_numpad_code_stick_mode(ui);
        break;
    case PTC_UI_HIT_GRANT_AUX:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        if (hit.index == 0) {
            ui->model.selected_index = 3;
            open_redemption_history(ui);
        } else {
            ui->model.selected_index = 4;
            open_grant_manager(ui);
        }
        break;
    case PTC_UI_HIT_GRANT_PRESET:
        if (!ui->waiting && hit.index >= 0 && hit.index < 5) {
            uint16_t minutes = ptc_ui_grant_preset_minutes(hit.index);
            if (ui->model.grant_max_minutes > 0 && minutes > ui->model.grant_max_minutes)
                minutes = ui->model.grant_max_minutes;
            ui->model.grant_minutes = minutes;
            ui->model.header_language_focused = false;
            ui->model.parent_footer_focused = false;
            ui->model.selected_index = 7 + hit.index;
            ptc_audio_play(PTC_SE_STEP);
        }
        break;
    case PTC_UI_HIT_TODAY_QUOTA_PRESET:
        if (hit.index >= 0 && hit.index < 5) {
            ptc_audio_play(PTC_SE_STEP);
            ptc_ui_duration_set_minutes(&ui->model, ptc_ui_today_quota_preset_minutes(hit.index));
        }
        break;
    case PTC_UI_HIT_SETUP_THEME_OPTION:
        setup_action(ui, hit.kind, hit.index);
        break;
    case PTC_UI_HIT_GRANT_ADJUST:
        ptc_audio_play(PTC_SE_POPUP);
        ui->model.header_language_focused = false;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = 5;
        edit_grant_minutes(ui);
        break;
    case PTC_UI_HIT_NUMPAD_KEY:
        ptc_audio_play(PTC_SE_KEYSTROKE);
        ui->model.numpad_cursor = hit.index;
        ptc_ui_numpad_activate(&ui->model);
        break;
    case PTC_UI_HIT_NUMPAD_QUICK:
        if (ui->model.overlay == PTC_UI_OVERLAY_NUMPAD &&
            (ptc_ui_numpad_is_date(ui->model.numpad_purpose) ||
             ptc_ui_numpad_is_integer(ui->model.numpad_purpose))) {
            int delta = ptc_ui_numpad_quick_delta(ui->model.numpad_purpose, hit.index);
            if (delta != 0) {
                ptc_audio_play(PTC_SE_STEP);
                ptc_ui_numpad_step_value(&ui->model, delta);
            }
        } else if (hit.index >= 0 && hit.index < 2) {
            static const int DELTAS[] = {-15, 15};
            ptc_audio_play(PTC_SE_STEP);
            ptc_ui_numpad_adjust(&ui->model, DELTAS[hit.index]);
        }
        break;
    case PTC_UI_HIT_DURATION_FIELD:
        ptc_audio_play(PTC_SE_FOCUS);
        ptc_ui_duration_select_field(&ui->model, (PtcUiDurationField)hit.index);
        break;
    case PTC_UI_HIT_TODAY_MODE:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.today_limit_unlimited_draft = hit.index == 1;
        break;
    case PTC_UI_HIT_QUOTA_REFRESH:
        ptc_audio_play(PTC_SE_CONFIRM);
        start_quota_recheck(ui, true);
        break;
    case PTC_UI_HIT_TODAY_LIMIT_REFRESH:
        ptc_audio_play(PTC_SE_CONFIRM);
        refresh_today_limit_editor(ui, false);
        break;
    case PTC_UI_HIT_NOTICE_DETAILS:
        ptc_audio_play(PTC_SE_POPUP);
        ptc_ui_open_notice_details(&ui->model);
        break;
    case PTC_UI_HIT_NONE:
    default:
        break;
    }
}
