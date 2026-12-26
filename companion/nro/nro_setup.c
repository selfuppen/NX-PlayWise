#include "nro_app_internal.h"

void start_reconfirm_activation(UiState *ui, bool from_hot_reload)
{
    bool reconfirm_context;
    const char *wait_msg;
    if (!ui || ui->waiting) return;
    reconfirm_context = ui->model.setup_wizard_completed ||
        ui->model.disable_flag_present ||
        ptc_ui_runtime_fingerprint_reconfirmation_needed(&ui->model);
    wait_msg = ptc_ui_text(reconfirm_context
        ? PTC_UI_T_RECONFIRM_SUBMITTING : PTC_UI_T_COMPLETING_FIRST_TIME_SETUP);
    ptc_ui_upgrade_flow_open(&ui->model, PTC_UI_UPGRADE_FLOW_ACTIVATING,
        from_hot_reload, reconfirm_context, wait_msg);
    ui->upgrade_grace_started_at = 0;
    submit_transport_empty(ui, "complete_setup", wait_msg,
        ptc_ui_text(PTC_UI_T_FAILED_TO_ENABLE_AUTOMATIC_CONTROL));
    if (!ui->waiting) {
        ptc_ui_upgrade_flow_open(&ui->model, PTC_UI_UPGRADE_FLOW_FAILED,
            from_hot_reload, reconfirm_context, ui->model.message);
    }
}

void refresh_setup_activation(UiState *ui)
{
    int64_t now;
    bool grace_modal;
    if (!ui || ui->model.setup_review_active || ui->waiting) {
        return;
    }
    grace_modal = ui->model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
        ui->model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_GRACE_WAIT;
    if (ui->model.view != PTC_UI_SETUP &&
        !grace_modal &&
        !(ui->model.setup_wizard_completed && strcmp(ui->model.setup_phase, "released") == 0)) {
        return;
    }
    now = (int64_t)time(NULL);
    if (grace_modal) {
        if (ui->upgrade_grace_started_at <= 0) ui->upgrade_grace_started_at = now;
        if ((ui->model.setup_activate_after > 0 && now >= ui->model.setup_activate_after + 15) ||
            (now - ui->upgrade_grace_started_at >= 25)) {
            ptc_audio_play(PTC_SE_ERROR);
            ptc_ui_upgrade_flow_open(&ui->model, PTC_UI_UPGRADE_FLOW_FAILED,
                ui->model.upgrade_flow_from_hot_reload, ui->model.upgrade_flow_reconfirm_context,
                ptc_ui_text(PTC_UI_T_UPGRADE_FLOW_GRACE_TIMEOUT));
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                ptc_ui_text(PTC_UI_T_UPGRADE_FLOW_GRACE_TIMEOUT));
            return;
        }
    }
    if (ptc_ui_setup_grace_remaining(&ui->model, now) != 0 ||
        ui->last_setup_refresh_second == now) {
        return;
    }
    ui->last_setup_refresh_second = now;
    submit_status(ui);
}

static void enter_parent_area_unlocked(UiState *ui)
{
    clear_pending_today_action(ui);
    ui->model.today_quick_add_option = 0;
    if (!ui) {
        return;
    }
    ui->model.parent_support_only = false;
    refresh_disable_flag(ui);
    refresh_security_state(ui);
    ui->model.view = PTC_UI_PARENT;
    ui->model.parent_page = ui->model.disable_flag_present ||
        (ui->model.setup_phase[0] && strcmp(ui->model.setup_phase, "active") != 0)
        ? PTC_UI_PARENT_SUPPORT : PTC_UI_PARENT_TODAY;
    ui->model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    ui->model.header_language_focused = false;
    ui->model.selected_index = 0;
    snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PARENTAL_AREA_UNLOCKED_TO_ENTER_THE_KIDS));
#ifndef PLAYWISE_EDEN
    if (ui->updater.status == PTC_UPDATE_RECOVERY_REQUIRED) { ui->update_open_after_parent_auth = false; open_online_update(ui); return; }
    ptc_hot_reload_inspect(&ui->hot_reload);
    sync_hot_reload_model(ui);
    if (ui->hot_reload.status == PTC_HOT_RELOAD_RECOVERY_REQUIRED) {
        ui->model.parent_page = PTC_UI_PARENT_SUPPORT;
        if (ui->hot_reload.detail[0]) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ui->hot_reload.detail);
        }
    }
#endif
    if (ui->update_open_after_parent_auth) {
        ui->update_open_after_parent_auth = false;
        open_online_update(ui); return;
    }
#ifndef PLAYWISE_EDEN
    if (ui->hot_reload.status == PTC_HOT_RELOAD_PENDING && !ui->hot_reload_prompted) {
        ui->hot_reload_prompted = true;
        open_hot_reload_confirmation(ui);
        return;
    }
#endif
    if (ui->model.parent_page == PTC_UI_PARENT_TODAY) {
        refresh_status_on_navigation(ui);
    }
}

void enter_parent_area(UiState *ui)
{
    char pin[PTC_AUTH_PIN_MAX_LEN + 1];
    char pin_confirm[PTC_AUTH_PIN_MAX_LEN + 1];
    PtcAuthStatus state = ptc_companion_auth_state(&ui->auth);
    ui->auth_retry_action = AUTH_RETRY_ENTER_PARENT;
    if (state == PTC_AUTH_EMPTY) {
        if (!pin_input(ui, ptc_ui_text(PTC_UI_T_SET_PLAYWISE_PIN), ptc_ui_text(PTC_UI_T_JOYSTICK_DIRECTION_INPUT_X_0_Y_9_2), pin, sizeof(pin)) ||
            !pin_input(ui, ptc_ui_text(PTC_UI_T_CONFIRM_PLAYWISE_PIN), ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THE_SAME_PIN_AGAIN_YOUR), pin_confirm, sizeof(pin_confirm))) {
            ui->auth_retry_action = AUTH_RETRY_NONE;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PIN_SETUP_CANCELED));
            ui->update_open_after_parent_auth = false;
            return;
        }
        if (strcmp(pin, pin_confirm) != 0) {
            show_auth_error(ui, ptc_ui_text(PTC_UI_T_TWO_PINS_ARE_INCONSISTENT), ptc_ui_text(PTC_UI_T_THE_PINS_ENTERED_TWICE_ARE_INCONSISTENT_AND), 0);
            return;
        }
        state = ptc_companion_auth_set_pin(&ui->auth, pin, time(NULL), switch_random, NULL);
        if (state != PTC_AUTH_OK) {
            show_auth_error(ui, ptc_ui_text(PTC_UI_T_PIN_SETTING_FAILED), auth_status_zh(state), 0);
            return;
        }
    } else if (state != PTC_AUTH_OK) {
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_UNABLE_TO_ENTER_PARENT_AREA), auth_status_zh(state), 0);
        return;
    }
    {
        int64_t retry_after = 0;
        state = ptc_companion_auth_check_cooldown_now(&ui->auth, &retry_after);
        if (state == PTC_AUTH_COOLDOWN && retry_after > 0) {
            show_parent_pin_error(ui, retry_after);
            return;
        }
    }
    if (!pin_input(ui, ptc_ui_text(PTC_UI_T_PLAYWISE_PIN), ptc_ui_text(PTC_UI_T_JOYSTICK_DIRECTION_INPUT_X_0_Y_9_2), pin, sizeof(pin))) {
        ui->auth_retry_action = AUTH_RETRY_NONE;
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_ACCESS_TO_THE_PARENT_AREA_HAS_BEEN));
        ui->update_open_after_parent_auth = false;
        return;
    }
    {
        int64_t retry_after = 0;
        state = ptc_companion_auth_verify_pin_now(&ui->auth, pin, &retry_after);
        if (state == PTC_AUTH_COOLDOWN && retry_after > 0) {
            show_parent_pin_error(ui, retry_after);
            return;
        }
    }
    if (state != PTC_AUTH_OK) {
        if (state == PTC_AUTH_DENIED) {
            show_parent_pin_error(ui, 0);
        } else {
            show_auth_error(ui, ptc_ui_text(PTC_UI_T_PIN_VERIFICATION_FAILED), auth_status_zh(state), 0);
        }
        return;
    }
    ui->auth_retry_action = AUTH_RETRY_NONE;
    ui->setup_parent_authorized = true;
    enter_parent_area_unlocked(ui);
    if (strlen(pin) < 4U) {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_PARENT_AREA_HAS_BEEN_UNLOCKED_THE));
    }
}

void select_setup_shortcut(UiState *ui, int index)
{
    if (!ui || index < 0 || index >= PTC_UI_SHORTCUT_PRESET_COUNT) {
        return;
    }
    ui->model.setup_shortcut_index = index;
    ui->model.shortcut_draft_mask = shortcut_preset_mask(index);
    ui->model.shortcut_draft_enabled = true;
    refresh_shortcut_draft_label(ui);
    snprintf(ui->model.message, sizeof(ui->model.message), ptc_ui_text(PTC_UI_T_SHORTCUT_TO_CONFIRM_S_PRESS_TO_APPLY),
             ui->model.shortcut_draft_label);
}

bool commit_shortcut_preferences(UiState *ui)
{
    u64 old_mask;
    bool old_enabled;
    bool old_hint;
    if (!ui || !shortcut_mask_valid(ui->model.shortcut_draft_mask)) return false;
    old_mask = ui->model.custom_shortcut_mask;
    old_enabled = ui->model.custom_shortcut_enabled;
    old_hint = ui->model.show_parent_shortcut_hint;
    ui->model.custom_shortcut_mask = ui->model.shortcut_draft_mask;
    ui->model.custom_shortcut_enabled = ui->model.shortcut_draft_enabled;
    ui->model.show_parent_shortcut_hint = ui->model.shortcut_draft_show_hint;
    refresh_custom_shortcut_label(ui);
    if (save_ui_preferences(ui)) {
        complete_setup_option(ui, PTC_UI_SETUP_OPTION_SHORTCUT);
        return true;
    }
    if (ui->model.view == PTC_UI_SETUP) {
        ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_SHORTCUT, PTC_ERR_STORAGE_WRITE_FAILED);
        ui->model.overlay = PTC_UI_OVERLAY_NONE;
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_SAVE_SESSION_ONLY));
        return false;
    }
    ui->model.custom_shortcut_mask = old_mask;
    ui->model.custom_shortcut_enabled = old_enabled;
    ui->model.show_parent_shortcut_hint = old_hint;
    refresh_custom_shortcut_label(ui);
    return false;
}

void open_shortcut_manager(UiState *ui)
{
    if (!ui) return;
    ui->model.shortcut_draft_mask = ui->model.custom_shortcut_mask;
    ui->model.shortcut_draft_enabled = ui->model.custom_shortcut_enabled;
    ui->model.shortcut_draft_show_hint = ui->model.show_parent_shortcut_hint;
    refresh_shortcut_draft_label(ui);
    ui->model.overlay = PTC_UI_OVERLAY_SHORTCUT_MANAGER;
    ui->model.overlay_selection = ui->model.shortcut_draft_enabled
        ? (3 + ui->model.setup_shortcut_index) : 0;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_PARENT_AREA_SHORTCUT_KEY_MANAGEMENT));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
             "%s", ptc_ui_text(PTC_UI_T_THE_CUSTOM_COMBINATION_REQUIRES_LONG_PRESSING_FOR));
}

void setup_pin(UiState *ui)
{
    char pin[PTC_AUTH_PIN_MAX_LEN + 1];
    char pin_confirm[PTC_AUTH_PIN_MAX_LEN + 1];
    PtcAuthStatus state;
    if (!ui) {
        return;
    }
    ui->auth_retry_action = AUTH_RETRY_SETUP_PIN;
    state = ptc_companion_auth_state(&ui->auth);
    ui->model.setup_pin_ready = state == PTC_AUTH_OK;
    if (state == PTC_AUTH_OK) {
        if (!ui->setup_parent_authorized &&
            !verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_BEFORE_CHANGING_YOUR_PIN_PLEASE_ENTER_YOUR))) return;
        ui->setup_parent_authorized = true;
        if (!pin_input(ui, ptc_ui_text(PTC_UI_T_MODIFY_DEFAULT_PIN), ptc_ui_text(PTC_UI_T_ENTER_NEW_1_TO_64_DIGIT_NUMBER),
                       pin, sizeof(pin)) ||
            !pin_input(ui, ptc_ui_text(PTC_UI_T_CONFIRM_NEW_PIN), ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THE_SAME_PIN_AGAIN_YOUR),
                       pin_confirm, sizeof(pin_confirm))) {
            ui->auth_retry_action = AUTH_RETRY_NONE;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_CURRENT_PIN_RESERVED));
            return;
        }
        if (strcmp(pin, pin_confirm) != 0) {
            show_auth_error(ui, ptc_ui_text(PTC_UI_T_TWO_PINS_ARE_INCONSISTENT), ptc_ui_text(PTC_UI_T_THE_NEW_PINS_ENTERED_TWICE_ARE_INCONSISTENT_2), 0);
            return;
        }
        state = ptc_companion_auth_set_pin(&ui->auth, pin, time(NULL), switch_random, NULL);
        if (state != PTC_AUTH_OK) {
            show_auth_error(ui, ptc_ui_text(PTC_UI_T_PIN_MODIFICATION_FAILED), auth_status_zh(state), 0);
            return;
        }
        ui->model.setup_pin_ready = true;
        ui->auth_retry_action = AUTH_RETRY_NONE;
        snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                 strlen(pin) < 4U ? ptc_ui_text(PTC_UI_T_PIN_HAS_BEEN_MODIFIED_CURRENTLY_STILL_WEAK) : ptc_ui_text(PTC_UI_T_PIN_HAS_BEEN_MODIFIED));
        return;
    }
    if (state != PTC_AUTH_EMPTY) {
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_UNABLE_TO_SET_PLAYWISE_PIN), auth_status_zh(state), 0);
        return;
    }
    if (!pin_input(ui, ptc_ui_text(PTC_UI_T_SET_PLAYWISE_PIN), ptc_ui_text(PTC_UI_T_ENTER_A_NUMBER_FROM_1_TO_64),
                   pin, sizeof(pin)) ||
        !pin_input(ui, ptc_ui_text(PTC_UI_T_CONFIRM_PLAYWISE_PIN), ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THE_SAME_PIN_AGAIN_YOUR),
                   pin_confirm, sizeof(pin_confirm))) {
        ui->auth_retry_action = AUTH_RETRY_NONE;
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PIN_SETUP_CANCELED));
        return;
    }
    if (strcmp(pin, pin_confirm) != 0) {
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_TWO_PINS_ARE_INCONSISTENT), ptc_ui_text(PTC_UI_T_THE_PINS_ENTERED_TWICE_ARE_INCONSISTENT_AND), 0);
        return;
    }
    state = ptc_companion_auth_set_pin(&ui->auth, pin, time(NULL), switch_random, NULL);
    if (state != PTC_AUTH_OK) {
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_PIN_SETTING_FAILED), auth_status_zh(state), 0);
        return;
    }
    ui->auth_retry_action = AUTH_RETRY_NONE;
    ui->model.setup_pin_ready = true;
    ui->setup_parent_authorized = true;
    snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_PIN_HAS_BEEN_MODIFIED));
}

bool ensure_default_setup_pin(UiState *ui)
{
    PtcAuthStatus state;
    if (!ui) return false;
    state = ptc_companion_auth_state(&ui->auth);
    ui->model.setup_pin_ready = state == PTC_AUTH_OK;
    if (state == PTC_AUTH_OK) {
        ui->auth_retry_action = AUTH_RETRY_NONE;
        return true;
    }
    if (state != PTC_AUTH_EMPTY) {
        ui->auth_retry_action = AUTH_RETRY_DEFAULT_SETUP_PIN;
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_UNABLE_TO_CREATE_DEFAULT_PIN), auth_status_zh(state), 0);
        return false;
    }
    state = ptc_companion_auth_set_pin(&ui->auth, "110", time(NULL), switch_random, NULL);
    if (state != PTC_AUTH_OK) {
        ui->auth_retry_action = AUTH_RETRY_DEFAULT_SETUP_PIN;
        show_auth_error(ui, ptc_ui_text(PTC_UI_T_DEFAULT_PIN_SETUP_FAILED), auth_status_zh(state), 0);
        return false;
    }
    ui->auth_retry_action = AUTH_RETRY_NONE;
    ui->model.setup_pin_ready = true;
    ui->setup_parent_authorized = true;
    snprintf(ui->model.message, sizeof(ui->model.message),
             "%s", ptc_ui_text(PTC_UI_T_DEFAULT_PIN_110_HAS_BEEN_CREATED_THIS));
    return true;
}

void enter_support_area(UiState *ui)
{
    if (!ui) return;
    ui->update_open_after_parent_auth = false;
    ui->model.view = PTC_UI_PARENT;
    ui->model.parent_page = PTC_UI_PARENT_SUPPORT;
    ui->model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    ui->model.selected_index = 4;
    ui->model.parent_footer_focused = false;
    ui->model.overlay = PTC_UI_OVERLAY_NONE;
    snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_DIAGNOSTIC_GUIDE));
}

void finish_setup(UiState *ui, bool activated)
{
    if (!ui) return;
    ui->model.setup_wizard_completed = true;
    ui->model.setup_completion_known = true;
    (void)save_setup_step(ui, 0);
    /* An unreadable/missing PIN opens diagnostics only, never privileged pages. */
    ui->model.setup_pin_ready = ptc_companion_auth_state(&ui->auth) == PTC_AUTH_OK;
    ui->model.parent_support_only = !ui->setup_parent_authorized || !ui->model.setup_pin_ready;
    if (activated && !ui->model.parent_support_only) {
        if (ui->model.setup_eye_care_enabled) {
            ui->model.draft_eye_care_policy.enabled = true;
            if (ui->model.draft_eye_care_policy.play_minutes == 0) ui->model.draft_eye_care_policy.play_minutes = 40;
            if (ui->model.draft_eye_care_policy.rest_minutes == 0) ui->model.draft_eye_care_policy.rest_minutes = 10;
        }
        if (ui->model.setup_bedtime_enabled) {
            ui->model.draft_bedtime_policy.enabled = true;
        }
        enter_parent_area_unlocked(ui);
    }
    else enter_support_area(ui);
    if (activated && ptc_ui_setup_next_option(&ui->model) >= 0) {
        ui->model.view = PTC_UI_CHILD;
        ptc_ui_setup_sync(&ui->model);
    }
}

void setup_previous(UiState *ui)
{
    if (!ui) return;
    ptc_audio_play(PTC_SE_CANCEL);
    if (ui->model.setup_step <= PTC_UI_SETUP_PREPARE) ui->exit_requested = true;
    else (void)save_setup_step(ui, ui->model.setup_step - 1);
    ui->model.setup_focus = 0;
}

void setup_primary(UiState *ui)
{
    if (!ui) return;
    ptc_audio_play(PTC_SE_CONFIRM);
    if (ui->model.setup_step == PTC_UI_SETUP_PREPARE) {
        (void)save_setup_step(ui, PTC_UI_SETUP_PARENT);
        (void)ensure_default_setup_pin(ui);
    } else if (ui->model.setup_step == PTC_UI_SETUP_PARENT) {
        (void)save_setup_step(ui, PTC_UI_SETUP_CONFIRM);
    } else if (ui->model.setup_step == PTC_UI_SETUP_CONFIRM) {
        if (ui->model.setup_activation_pending) return;
        if (!ui->waiting && ptc_companion_auth_state(&ui->auth) != PTC_AUTH_OK) {
            ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_PIN, PTC_ERR_SETUP_PENDING);
            finish_setup(ui, false);
            return;
        }
        if (!ui->waiting && !ui->setup_parent_authorized) {
            if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_SETUP_ACTIVATE))) {
                ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_PIN, PTC_ERR_SETUP_PENDING);
                finish_setup(ui, false);
                return;
            }
            ui->setup_parent_authorized = true;
        }
        if (strcmp(ui->model.setup_phase, "active") == 0 && !ui->model.disable_flag_present) {
            finish_setup(ui, true);
        } else if (!ui->waiting) {
            ui->model.setup_activation_pending = true;
            submit_transport_empty(ui, "complete_setup", ptc_ui_text(PTC_UI_T_SETUP_ACTIVATING),
                ptc_ui_text(PTC_UI_T_FAILED_TO_ENABLE_AUTOMATIC_CONTROL));
            if (!ui->waiting) {
                ui->model.setup_activation_pending = false;
                ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_ACTIVATION, PTC_ERR_SETUP_PENDING);
                finish_setup(ui, false);
            }
        }
    }
    ui->model.setup_focus = 0;
}

void setup_action(UiState *ui, int action, int index)
{
    if (!ui) return;
    switch (action) {
    case PTC_UI_HIT_SETUP_NOTIFICATIONS:
        ptc_audio_play(PTC_SE_POPUP);
        open_notification_preferences(ui);
        break;
    case PTC_UI_HIT_SETUP_LAN_REMOTE:
        if (ptc_companion_auth_state(&ui->auth) == PTC_AUTH_OK && !ui->setup_parent_authorized) {
            if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_LAN_TITLE))) break;
            ui->setup_parent_authorized = true;
            ui->model.parent_support_only = false;
        }
        ptc_audio_play(PTC_SE_POPUP);
        open_lan_remote_overlay(ui);
        break;
    case PTC_UI_HIT_SETUP_PCTL_HELP:
        ptc_audio_play(PTC_SE_POPUP);
        ptc_ui_open_setup_pctl_help(&ui->model);
        break;
    case PTC_UI_HIT_SETUP_LANGUAGE:
        if (index >= 0 && index <= PTC_UI_LANGUAGE_ENGLISH) {
            ptc_audio_play(PTC_SE_TOGGLE);
            (void)apply_language_preference(ui, (PtcUiLanguagePreference)index);
        }
        break;
    case PTC_UI_HIT_SETUP_TIME_HELP:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.setup_time_help = !ui->model.setup_time_help;
        break;
    case PTC_UI_HIT_SETUP_MORE:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.setup_more = !ui->model.setup_more;
        break;
    case PTC_UI_HIT_SETUP_SHORTCUT:
        ptc_audio_play(PTC_SE_POPUP);
        open_shortcut_manager(ui);
        break;
    case PTC_UI_HIT_SETUP_THEME_OPTION:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.setup_theme_index = index;
        (void)apply_theme_preference(ui, (PtcUiThemePreference)index);
        break;
    case PTC_UI_HIT_SETUP_EYE_CARE:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.setup_eye_care_enabled = !ui->model.setup_eye_care_enabled;
        ui->model.draft_eye_care_policy.enabled = ui->model.setup_eye_care_enabled;
        if (ui->model.setup_eye_care_enabled) {
            if (ui->model.draft_eye_care_policy.play_minutes == 0) ui->model.draft_eye_care_policy.play_minutes = 40;
            if (ui->model.draft_eye_care_policy.rest_minutes == 0) ui->model.draft_eye_care_policy.rest_minutes = 10;
        }
        break;
    case PTC_UI_HIT_SETUP_BEDTIME:
        ptc_audio_play(PTC_SE_TOGGLE);
        ui->model.setup_bedtime_enabled = !ui->model.setup_bedtime_enabled;
        ui->model.draft_bedtime_policy.enabled = ui->model.setup_bedtime_enabled;
        if (ui->model.setup_bedtime_enabled) {
            for (int d = 0; d < 7; ++d) {
                if (ui->model.draft_bedtime_policy.week[d].start_minute == 0 &&
                    ui->model.draft_bedtime_policy.week[d].end_minute == 0) {
                    ui->model.draft_bedtime_policy.week[d].enabled = true;
                    ui->model.draft_bedtime_policy.week[d].start_minute = (d == 5 || d == 6) ? 1320 : 1260;
                    ui->model.draft_bedtime_policy.week[d].end_minute = (d == 5 || d == 6) ? 480 : 420;
                }
            }
        }
        break;
    case PTC_UI_HIT_SETUP_SKIP:
        ptc_audio_play(PTC_SE_CANCEL);
        finish_setup(ui, false);
        break;
    default:
        break;
    }
}

void handle_setup_input(UiState *ui, u64 down, u64 held)
{
    int max_focus;
    (void)held;
    if (!ui || ui->model.view != PTC_UI_SETUP) return;
    if (ui->model.setup_review_active) {
        if (down & HidNpadButton_B) setup_review_action(ui, 2);
        else if (down & HidNpadButton_X) setup_review_action(ui, 3);
        else if (down & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right)) {
            if (down & HidNpadButton_Up) ui->model.setup_review_selection = (ui->model.setup_review_selection + 3) % 4;
            else if (down & HidNpadButton_Down) ui->model.setup_review_selection = (ui->model.setup_review_selection + 1) % 4;
            else ui->model.setup_review_selection ^= 1;
            ptc_audio_play(PTC_SE_FOCUS);
        } else if (down & HidNpadButton_A) setup_review_action(ui, ui->model.setup_review_selection);
        return;
    }
    if (down & HidNpadButton_B) { setup_previous(ui); return; }
    max_focus = ui->model.setup_step == PTC_UI_SETUP_PREPARE ? 3 :
        ui->model.setup_step == PTC_UI_SETUP_CONFIRM ? 1 : 7;
    if (down & (HidNpadButton_Down | HidNpadButton_Up)) {
        int step = down & HidNpadButton_Down ? 1 : max_focus;
        ui->model.setup_focus = (ui->model.setup_focus + step) % (max_focus + 1);
        ptc_audio_play(PTC_SE_FOCUS);
    } else if (down & HidNpadButton_X) {
        if (ui->model.setup_step == PTC_UI_SETUP_PARENT) {
            ptc_audio_play(PTC_SE_CONFIRM);
            setup_pin(ui);
        } else if (ui->model.setup_step == PTC_UI_SETUP_CONFIRM) setup_action(ui, PTC_UI_HIT_SETUP_SKIP, 0);
        else setup_action(ui, PTC_UI_HIT_SETUP_TIME_HELP, 0);
    } else if (down & (HidNpadButton_Left | HidNpadButton_Right)) {
        int previous = ui->model.setup_focus;
        int direction = down & HidNpadButton_Right ? 1 : -1;
        if (ui->model.setup_step == PTC_UI_SETUP_PREPARE) {
            ui->model.setup_focus = 1;
            setup_action(ui, PTC_UI_HIT_SETUP_LANGUAGE, ((int)ui->language_preference + direction + 4) % 4);
            return;
        } else if (ui->model.setup_step == PTC_UI_SETUP_PARENT) {
            if (ui->model.setup_focus == 2) {
                int next_theme = (int)ui->theme_preference + direction;
                if (next_theme > 2) ui->model.setup_focus = 5;
                else if (next_theme >= 0) setup_action(ui, PTC_UI_HIT_SETUP_THEME_OPTION, next_theme);
            } else if (ui->model.setup_focus >= 1 && ui->model.setup_focus <= 3 && direction > 0) {
                ui->model.setup_focus += 3;
            } else if (ui->model.setup_focus == 7 && direction < 0) {
                ui->model.setup_focus = 3;
            } else if (ui->model.setup_focus >= 4 && ui->model.setup_focus <= 6 && direction < 0) {
                ui->model.setup_focus -= 3;
            }
        } else if (ui->model.setup_step == PTC_UI_SETUP_CONFIRM) ui->model.setup_focus ^= 1;
        if (ui->model.setup_focus != previous) ptc_audio_play(PTC_SE_FOCUS);
    } else if (down & (HidNpadButton_A | HidNpadButton_Plus)) {
        int focus = down & HidNpadButton_Plus ? 0 : ui->model.setup_focus;
        if (focus == 0) setup_primary(ui);
        else if (ui->model.setup_step == PTC_UI_SETUP_PREPARE) {
            if (focus == 2) setup_action(ui, PTC_UI_HIT_SETUP_PCTL_HELP, 0);
            else if (focus == 3) setup_action(ui, PTC_UI_HIT_SETUP_TIME_HELP, 0);
        } else if (ui->model.setup_step == PTC_UI_SETUP_PARENT) {
            if (focus == 1) {
                ptc_audio_play(PTC_SE_CONFIRM);
                setup_pin(ui);
            } else if (focus == 2) setup_action(ui, PTC_UI_HIT_SETUP_THEME_OPTION, ((int)ui->theme_preference + 1) % 3);
            else if (focus == 3) setup_action(ui, PTC_UI_HIT_SETUP_SHORTCUT, 0);
            else if (focus == 4) setup_action(ui, PTC_UI_HIT_SETUP_EYE_CARE, 0);
            else if (focus == 5) setup_action(ui, PTC_UI_HIT_SETUP_BEDTIME, 0);
            else if (focus == 6) setup_action(ui, PTC_UI_HIT_SETUP_NOTIFICATIONS, 0);
            else if (focus == 7) setup_action(ui, PTC_UI_HIT_SETUP_LAN_REMOTE, 0);
        } else setup_action(ui, PTC_UI_HIT_SETUP_SKIP, 0);
    }
}

static void open_confirm_overlay_internal(UiState *ui, PtcUiOperation operation,
                                         const char *title, const char *body, bool is_danger)
{
    clear_pending_today_action(ui);
    ui->quota_recheck_ready = false;
    ui->model.confirm_return_overlay = ui->model.overlay;
    snprintf(ui->model.confirm_return_title, sizeof(ui->model.confirm_return_title), "%s", ui->model.overlay_title);
    snprintf(ui->model.confirm_return_body, sizeof(ui->model.confirm_return_body), "%s", ui->model.overlay_body);
    ui->model.overlay = PTC_UI_OVERLAY_CONFIRM;
    ui->model.operation = operation;
    ui->model.confirm_hold_required = is_danger;
    ui->model.quota_refresh_failed = false;
    ui->model.overlay_selection = 1;
    if (operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION ||
        operation == PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY ||
        operation == PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY) {
        ui->model.overlay_selection = 0;
    }
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", title);
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s", body);
    ptc_audio_play(is_danger ? PTC_SE_DANGER : PTC_SE_POPUP);
}

void open_confirm_overlay(UiState *ui, PtcUiOperation operation, const char *title, const char *body)
{
    open_confirm_overlay_internal(ui, operation, title, body, false);
}

void open_danger_confirm_overlay(UiState *ui, PtcUiOperation operation, const char *title, const char *body)
{
    open_confirm_overlay_internal(ui, operation, title, body, true);
}

void open_weekly_page(UiState *ui)
{
    PtcDayRule saved_draft[7];
    int saved_editor = ui->model.editor_index;
    bool preserve_draft = ui->model.weekly_dirty;
    if (preserve_draft) {
        memcpy(saved_draft, ui->model.draft_week, sizeof(saved_draft));
    }
    load_rule_drafts(ui);
    if (preserve_draft) {
        memcpy(ui->model.draft_week, saved_draft, sizeof(saved_draft));
        update_weekly_dirty(ui);
        ui->model.editor_index = saved_editor;
    } else {
        ui->model.editor_index = ptc_weekday_from_day_index(ui->model.day_index);
    }
    ui->model.parent_page = PTC_UI_PARENT_PLAN;
    ui->model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    ui->model.selected_index = 0;
    for (int slot = 0; slot < 7; ++slot) {
        if (ptc_ui_weekday_for_display_slot(slot) == ui->model.editor_index) {
            ui->model.weekly_grid_slot = slot;
            ui->model.weekly_last_day_slot = slot;
            break;
        }
    }
    submit_status(ui);
    snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_REFRESHING_WEEKLY_PLANNER_PRESS_A_AFTER_SELECTING));
}
