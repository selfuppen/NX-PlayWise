#include "nro_app_internal.h"

static void format_today_label(uint16_t day_index, char *out, size_t out_size)
{
    const char *WEEKDAYS[] = {ptc_ui_text(PTC_UI_T_SUNDAY), ptc_ui_text(PTC_UI_T_MONDAY), ptc_ui_text(PTC_UI_T_TUESDAY), ptc_ui_text(PTC_UI_T_WEDNESDAY), ptc_ui_text(PTC_UI_T_THURSDAY), ptc_ui_text(PTC_UI_T_FRIDAY), ptc_ui_text(PTC_UI_T_SATURDAY)};
    uint16_t year;
    uint8_t month;
    uint8_t day;
    if (ptc_date_from_day_index(day_index, &year, &month, &day)) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_U_U_S_TODAY), month, day, WEEKDAYS[ptc_weekday_from_day_index(day_index)]);
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_TODAY_6));
    }
}

static PtcDayRule effective_today_rule(const UiState *ui)
{
    uint8_t weekday = ptc_weekday_from_day_index(ui->model.day_index);
    if (ui->model.today_override_present) {
        return ui->model.today_override_rule;
    }
    if (strcmp(ui->model.rule_source, "statutory_holiday") == 0) {
        return ui->model.holiday_rule;
    }
    if (strcmp(ui->model.rule_source, "makeup_workday") == 0) {
        return ui->model.makeup_workday_rule;
    }
    return ui->model.current_week[weekday];
}

static uint16_t current_today_limit_value(const UiState *ui)
{
    PtcDayRule rule = effective_today_rule(ui);
    uint16_t fallback = 0;
    if (ui->model.unrestricted_today != 1 && rule.mode == PTC_RULE_MODE_LIMIT &&
        rule.minutes >= 1 && rule.minutes <= 1440) {
        fallback = rule.minutes;
    }
    return ptc_ui_today_limit_start_value(&ui->model, fallback);
}

void request_clear_bedtime_skip(UiState *ui)
{
    char body[256];
    bool current;
    if (ui->model.disable_flag_present || ui->waiting) return;
    if (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL)) ||
        !ptc_ui_bedtime_skip_matches_policy(&ui->model, &ui->model.bedtime_policy)) {
        snprintf(ui->model.message, sizeof(ui->model.message),
            "%s", ptc_ui_text(PTC_UI_T_THERE_IS_NO_RECOVERABLE_SKIP_FOR_THIS));
        return;
    }
    current = ui->model.bedtime_active && ui->model.bedtime_skipped &&
        ui->model.bedtime_window_instance_id == ui->model.bedtime_skipped_window_instance_id;
    ui->model.pending_bedtime_skip_instance_id = ui->model.bedtime_skipped_window_instance_id;
    ui->auth_retry_action = AUTH_RETRY_CLEAR_BEDTIME_SKIP;
    if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THIS_APPLICATION_PIN_AGAIN_BEFORE))) return;
    snprintf(body, sizeof(body),
        "%s", current ? ptc_ui_text(PTC_UI_T_IS_STILL_WITHIN_THE_SKIPPED_BEDTIME_WINDOW) :
                  ptc_ui_text(PTC_UI_T_WILL_CLEAR_THIS_BEDTIME_SKIP_LIMIT_USAGE));
    if (current)
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_BEDTIME_SKIP,
            ptc_ui_text(PTC_UI_T_RESTORE_THIS_BEDTIME_RESTRICTION_NOW), body);
    else
        open_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_BEDTIME_SKIP,
            ptc_ui_text(PTC_UI_T_RESTORE_BEDTIME_LIMIT), body);
}


static bool school_window_is_active_now(const PtcUiModel *model, PtcScheduleWindow window)
{
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!model || !window.active || !local || window.start_day_index != model->day_index) return false;
    uint16_t minute = (uint16_t)(local->tm_hour * 60 + local->tm_min);
    return window.start_minute <= minute && minute < window.end_minute;
}

void request_school_skip(UiState *ui, bool clear, bool retry)
{
    PtcUiModel *model = &ui->model;
    if (ui->waiting || (clear && model->disable_flag_present)) return;
    if (!ptc_ui_status_is_fresh(model, (int64_t)time(NULL)) || !model->school_status.available) {
        if (!retry) submit_status(ui);
        snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_SCHOOL_CHANGED));
        return;
    }
    PtcScheduleWindow window = clear ? model->school_status.skipped :
        (model->school_status.current.active ? model->school_status.current : model->school_status.next);
    if (!window.active || (retry && window.window_instance_id != model->school_pending_window.window_instance_id)) {
        snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_SCHOOL_CHANGED));
        return;
    }
    model->school_pending_window = window;
    ui->auth_retry_action = clear ? AUTH_RETRY_SCHOOL_UNSKIP : AUTH_RETRY_SCHOOL_SKIP;
    const char *title = ptc_ui_text(clear ? PTC_UI_T_SCHOOL_UNSKIP : PTC_UI_T_SCHOOL_SKIP);
    if (!verify_sensitive_pin(ui, title)) return;
    uint16_t year;
    uint8_t month, day;
    if (!ptc_date_from_day_index(window.start_day_index, &year, &month, &day)) return;
    char range[96], body[240];
    snprintf(range, sizeof(range), ptc_ui_text(PTC_UI_T_SCHOOL_CONFIRM_WINDOW),
        year, month, day, window.start_minute / 60u, window.start_minute % 60u,
        window.end_minute / 60u, window.end_minute % 60u);
    snprintf(body, sizeof(body), "%s\n%s", range, ptc_ui_text(PTC_UI_T_SCHOOL_EFFECT));
    if (clear && school_window_is_active_now(model, window))
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_SCHOOL_SKIP, title, body);
    else open_confirm_overlay(ui, clear ? PTC_UI_OPERATION_CLEAR_SCHOOL_SKIP : PTC_UI_OPERATION_SKIP_SCHOOL,
        title, body);
}

bool quick_add_context_valid(const UiState *ui)
{
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    uint16_t day;
    const PtcUiModel *model = &ui->model;
    return model->view == PTC_UI_PARENT && model->parent_page == PTC_UI_PARENT_TODAY &&
        !model->parent_support_only && !model->disable_flag_present && !model->recovery_active &&
        local && ptc_day_index_from_date(local->tm_year + 1900, local->tm_mon + 1, local->tm_mday, &day) &&
        day == ui->quick_add_day && day == model->day_index;
}

static void request_today_action(UiState *ui, int index)
{
    char prev_result_status[sizeof(ui->model.result_status)];
    if (ui->waiting) return;
    clear_pending_today_action(ui);
    ui->pending_today_action = ptc_ui_today_operation(index);
    if (index == 1) {
        ui->quick_add_day = ui->model.day_index;
        ui->pending_quick_add_option = ui->model.today_quick_add_option;
        memcpy(prev_result_status, ui->model.result_status, sizeof(prev_result_status));
    }
    submit_status(ui);
    if (!ui->waiting) {
        clear_pending_today_action(ui);
        return;
    }
    if (index == 1) {
        ui->model.quick_add_refresh_pending = true;
        snprintf(ui->quick_add_status_id, sizeof(ui->quick_add_status_id), "%s", ui->active_request_id);
        memcpy(ui->quick_add_prev_result_status, prev_result_status, sizeof(prev_result_status));
    }
    snprintf(ui->model.message, sizeof(ui->model.message), "%s",
        ptc_ui_text(PTC_UI_T_IS_REFRESHING_THE_CREDIT_CONSUMPTION_ESTIMATE_AND));
}

static void format_quick_add_result(PtcUiModel *model, char *body, size_t size)
{
    int effective = ptc_ui_preview_effective_add_minutes(model);
    int remaining = ptc_ui_preview_remaining_minutes(model);
    unsigned total = model->played_minutes + remaining;
    if (model->usage_present && model->usage_ns % UINT64_C(60000000000)) ++total;
    if (total > 1440) total = 1440;
    snprintf(body, size, ptc_ui_text(PTC_UI_T_TODAY_ADD_RESULT), effective, total, remaining);
}

void open_quick_add_confirmation(UiState *ui, uint16_t minutes)
{
    PtcUiModel *model = &ui->model;
    char body[192];
    if (!quick_add_context_valid(ui) || ptc_ui_today_quick_add_preview(model, minutes, time(NULL)) < 0) {
        model->operation = PTC_UI_OPERATION_NONE;
        model->draft_minutes = 0;
        snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_REMAINING_PENDING_REFRESH));
        return;
    }
    model->operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
    model->draft_minutes = minutes;
    format_quick_add_result(model, body, sizeof(body));
    open_confirm_overlay(ui, model->operation, ptc_ui_text(PTC_UI_T_CONFIRM_RAPID_GRANT), body);
}

void handle_today_action_ready(UiState *ui, int index)
{
    char date[64];
    char body[320];
    char played[32];
    char remaining[32];
    bool clear_school;
    if (index == PTC_UI_OPERATION_SKIP_BEDTIME && ui->model.parent_page == PTC_UI_PARENT_TODAY &&
        ptc_ui_today_school_action(&ui->model, &clear_school).active) {
        request_school_skip(ui, clear_school, false);
        return;
    }
    const char *unavailable = ptc_ui_today_action_unavailable_reason(
        &ui->model, index == PTC_UI_OPERATION_ADD_TODAY_MINUTES ? 1 :
        (index == PTC_UI_OPERATION_SKIP_BEDTIME ? 4 :
         (index == PTC_UI_OPERATION_SKIP_EYE_CARE ? 6 :
          (index == PTC_UI_OPERATION_WAIVE_DOCK ? 7 : -1))), (int64_t)time(NULL));
    if (unavailable) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", unavailable);
        return;
    }
    format_today_label(ui->model.day_index, date, sizeof(date));
    if (ui->model.played_minutes_available) snprintf(played, sizeof(played), ptc_ui_text(PTC_UI_T_ABOUT_D_MIN), ui->model.played_minutes);
    else snprintf(played, sizeof(played), "%s", ptc_ui_text(PTC_UI_T_UNAVAILABLE));
    if (ui->model.unrestricted_today == 1) snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
    else if (ui->model.remaining_available) snprintf(remaining, sizeof(remaining), ptc_ui_text(PTC_UI_T_D_MIN), ui->model.remaining_minutes);
    else snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_UNAVAILABLE));
    switch (index) {
    case PTC_UI_OPERATION_SET_TODAY_LIMIT:
        ui->model.today_limit_unlimited_draft = ui->model.unrestricted_today == 1;
        ui->model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
            ptc_ui_text(PTC_UI_T_SET_TODAY_S_TOTAL_QUOTA),
            !ui->model.played_minutes_available || ui->model.played_minutes < 0
                ? ptc_ui_text(PTC_UI_T_THE_TOTAL_QUOTA_FOR_THE_WHOLE_DAY)
                : (ui->model.unrestricted_today == 1
                    ? ptc_ui_text(PTC_UI_T_THE_TOTAL_QUOTA_FOR_THE_WHOLE_DAY_2)
                    : ptc_ui_text(PTC_UI_T_THE_TOTAL_QUOTA_FOR_THE_WHOLE_DAY_3)),
            4, 1, 1440, current_today_limit_value(ui));
        if (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL)) ||
            !ui->model.played_minutes_available || ui->model.played_minutes < 0 ||
            (!ui->model.remaining_available && ui->model.unrestricted_today != 1))
            refresh_today_limit_editor(ui, false);
        break;
    case PTC_UI_OPERATION_ADD_TODAY_MINUTES:
        if (ui->model.today_quick_add_option == 3) {
            ui->model.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
            ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
                ptc_ui_text(PTC_UI_T_CUSTOMIZED_QUICK_GRANT), ptc_ui_text(PTC_UI_T_ENTER_1_TO_120_MINUTES_CONFIRMATION_WILL),
                3, 1, 120, 15);
        } else {
            open_quick_add_confirmation(ui, ptc_ui_quick_add_option_minutes(ui->model.today_quick_add_option));
        }
        break;
    case PTC_UI_OPERATION_DISABLE_TODAY_LIMIT:
        snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_S_ESTIMATED_USAGE_S_S_LEFT_TODAY),
                 date, played, remaining);
        open_confirm_overlay(ui, PTC_UI_OPERATION_DISABLE_TODAY_LIMIT, ptc_ui_text(PTC_UI_T_MAKE_TODAY_UNLIMITED), body);
        break;
    case PTC_UI_OPERATION_RESTORE_TODAY_POLICY: {
        PtcEffectiveRule restored = ptc_ui_rule_after_today_restore(&ui->model);
        char basis[256];
        ptc_ui_format_restore_today_basis(&ui->model, basis, sizeof(basis));
        snprintf(body, sizeof(body), "%s\n%s", date, basis);
        bool requires_hold = restored.rule.mode == PTC_RULE_MODE_LIMIT &&
            (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL)) ||
             !ui->model.played_minutes_available || ui->model.played_minutes < 0 ||
             (int)restored.rule.minutes - ui->model.played_minutes <= 0);
        if (requires_hold)
            open_danger_confirm_overlay(ui, PTC_UI_OPERATION_RESTORE_TODAY_POLICY, ptc_ui_text(PTC_UI_T_CLEAR_TODAY_S_QUOTA_ADJUSTMENT), body);
        else
            open_confirm_overlay(ui, PTC_UI_OPERATION_RESTORE_TODAY_POLICY, ptc_ui_text(PTC_UI_T_CLEAR_TODAY_S_QUOTA_ADJUSTMENT), body);
        break;
    }
    case PTC_UI_OPERATION_SKIP_BEDTIME: {
        uint64_t instance_id = 0;
        uint16_t start_day = 0, start_minute = 0, end_minute = 0;
        char start_date[64];
        if (ui->model.disable_flag_present || ui->waiting) break;
        if (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL))) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                "%s", ptc_ui_text(PTC_UI_T_THE_BEDTIME_STATUS_IS_STILL_TO_BE));
            break;
        }
        if (ui->model.bedtime_active) {
            if (!ui->model.bedtime_skipped) {
                instance_id = ui->model.bedtime_window_instance_id;
                start_day = ui->model.bedtime_start_day_index;
                start_minute = ui->model.bedtime_start_minute;
                end_minute = ui->model.bedtime_end_minute;
            }
        } else if (ui->model.bedtime_next_available) {
            instance_id = ui->model.bedtime_next_window_instance_id;
            start_day = ui->model.bedtime_next_start_day_index;
            start_minute = ui->model.bedtime_next_start_minute;
            end_minute = ui->model.bedtime_next_end_minute;
        }
        if (instance_id == 0) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                "%s", ui->model.bedtime_skipped_window_available
                    ? ptc_ui_text(PTC_UI_T_THE_MOST_RECENT_BEDTIME_WINDOW_HAS_BEEN) : ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_SKIPPABLE_BEDTIME_WINDOWS));
            break;
        }
        ui->model.pending_bedtime_skip_instance_id = instance_id;
        ui->model.pending_bedtime_skip_start_day_index = start_day;
        ui->model.pending_bedtime_skip_start_minute = start_minute;
        ui->model.pending_bedtime_skip_end_minute = end_minute;
        ui->auth_retry_action = AUTH_RETRY_SKIP_BEDTIME;
        if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_PLEASE_ENTER_YOUR_APP_PIN_AGAIN_BEFORE))) break;
        format_today_label(start_day, start_date, sizeof(start_date));
        snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_S_02U_02U_TO_NEXT_DAY_02U),
            start_date, (unsigned int)(start_minute / 60), (unsigned int)(start_minute % 60),
            (unsigned int)(end_minute / 60), (unsigned int)(end_minute % 60));
        open_confirm_overlay(ui, PTC_UI_OPERATION_SKIP_BEDTIME, ptc_ui_text(PTC_UI_T_SKIP_BEDTIME_THIS_TIME), body);
        break;
    }
    case PTC_UI_OPERATION_WAIVE_DOCK:
        request_dock_waiver(ui);
        break;
    case PTC_UI_OPERATION_SKIP_EYE_CARE:
        ui->model.pending_eye_care_break_id = ui->model.eye_care_break_id;
        ui->auth_retry_action = AUTH_RETRY_SKIP_EYE_CARE;
        if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP_VERIFY_PIN))) break;
        open_confirm_overlay(ui, PTC_UI_OPERATION_SKIP_EYE_CARE,
            ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP),
            ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP_CONFIRM_BODY));
        break;
    default:
        break;
    }
}

void handle_parent_action(UiState *ui)
{
    int index = ui->model.selected_index;
    if (ui->model.parent_support_only && !ptc_ui_parent_read_only_action(&ui->model, index)) {
        enter_parent_area(ui);
        return;
    }
    if (ptc_ui_open_today_settings(&ui->model, index)) return;
    if (ui->model.disable_flag_present && ui->model.parent_page == PTC_UI_PARENT_TODAY && index != 6 && index != 7) {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_IS_ENABLED_THIS_CONTROL_WRITE));
        return;
    }
    if (ui->model.parent_page == PTC_UI_PARENT_TODAY) {
        if (ui->waiting) return;
        const char *unavailable = ptc_ui_today_action_unavailable_reason(
            &ui->model, index, (int64_t)time(NULL));
        if (unavailable) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", unavailable);
            return;
        }
        if (index == 3 && ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL)) &&
            !ui->model.today_override_present) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THERE_ARE_NO_CREDIT_ADJUSTMENTS_TO_CLEAR));
            return;
        }
        if (index == 0) {
            handle_today_action_ready(ui, PTC_UI_OPERATION_SET_TODAY_LIMIT);
        } else if (ptc_ui_today_operation(index) != PTC_UI_OPERATION_NONE) {
            request_today_action(ui, index);
        } else if (index == 5) {
            if (ui->model.daily_buffer_minutes == 0) {
                snprintf(ui->model.message, sizeof(ui->model.message),
                    "%s", ptc_ui_text(PTC_UI_T_AUTONOMOUS_BUFFERING_IS_CURRENTLY_CLOSED_IT_CAN));
            } else if (ui->model.daily_buffer_claimed) {
                snprintf(ui->model.message, sizeof(ui->model.message),
                    "%s", ptc_ui_text(PTC_UI_T_THE_CHILD_HAS_RECEIVED_INDEPENDENT_BUFFER_TODAY));
            } else {
                snprintf(ui->model.message, sizeof(ui->model.message),
                    "%s", ptc_ui_text(PTC_UI_T_THE_AUTONOMOUS_BUFFER_IS_READ_ONLY_THE));
            }
        }
        return;
    }
    if (ui->model.parent_page == PTC_UI_PARENT_PLAN && ui->model.plan_page == PTC_UI_PLAN_PAGE_ROOT) {
        switch (index) {
        case 0:
            if (!ptc_ui_scheduled_dirty(&ui->model))
                ui->model.draft_scheduled_override = ui->model.scheduled_override;
            if (!ptc_ui_scheduled_dirty(&ui->model) && !ui->model.draft_scheduled_override.enabled) {
                ui->model.draft_scheduled_override.start_day_index = ui->model.day_index;
                ui->model.draft_scheduled_override.end_day_index = ui->model.day_index;
                ui->model.draft_scheduled_override.rule.mode = PTC_RULE_MODE_LIMIT;
                ui->model.draft_scheduled_override.rule.minutes = 60;
            }
            ui->model.overlay = PTC_UI_OVERLAY_SCHEDULED;
            ui->model.overlay_selection = 0;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_SPECIFIED_DATE_QUOTA));
            snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
                "%s", ptc_ui_text(PTC_UI_T_REPLACES_THE_TOTAL_DAILY_QUOTA_WITHIN_THE));
            break;
        case 1:
            ui->model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
            ui->model.selected_index = 0;
            break;
        case 2:
            open_weekly_page(ui);
            break;
        case 3:
            ui->model.draft_bedtime_policy = ui->model.bedtime_policy;
            ui->model.bedtime_dirty = false;
            ui->model.bedtime_switch_pending = false;
            ui->model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
            ui->model.last_bedtime_sub_section = PTC_UI_BEDTIME_WEEKLY;
            ui->model.bedtime_editor_day = ptc_ui_weekday_for_display_slot(0);
            ui->model.school_editor_day = ui->model.day_index
                ? ptc_weekday_from_day_index(ui->model.day_index) : 1;
            ui->model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
            ui->model.selected_index = 0;
            break;
        case 4:
            ui->model.draft_eye_care_policy = ui->model.eye_care_policy;
            ui->model.eye_care_dirty = false;
            ui->model.eye_care_field_focus = 0;
            ui->model.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE;
            ui->model.selected_index = 0;
            break;
        case 6:
            ui->model.draft_autonomy_policy = ui->model.autonomy_policy;
            ui->model.overlay = PTC_UI_OVERLAY_AUTONOMY;
            ui->model.overlay_selection = ui->model.draft_autonomy_policy.daily_buffer_minutes / 5;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_TODAY_S_INDEPENDENT_BUFFERING));
            ui->model.overlay_body[0] = '\0';
            break;
        case 5:
            if (!ui->model.dock_dirty) ui->model.draft_dock_policy = ui->model.dock_policy;
            ui->model.dock_field_focus = 0;
            ui->model.plan_page = PTC_UI_PLAN_PAGE_DOCK;
            ui->model.parent_footer_focused = false;
            break;
        case 7:
        case 8:
        case 9:
        case 10:
        case 11:
        case 12:
        case 13:
            if (ui->model.forecast_available) {
                ui->model.forecast_detail_day_offset = index - 7;
                ui->model.overlay = PTC_UI_OVERLAY_DAY_DECISION;
                ui->model.overlay_selection = index - 7;
                ui->model.day_decision_focus = 2;
            }
            break;
        default:
            break;
        }
        return;
    }
    if (ui->model.parent_page == PTC_UI_PARENT_PLAN && ui->model.plan_page == PTC_UI_PLAN_PAGE_HOLIDAY) {
        if (ui->model.disable_flag_present && index != 4 && index != 6 && index != 7) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_NATIONAL_HOLIDAY_SETTINGS_ARE_TEMPORARI));
            return;
        }
        switch (index) {
        case 0:
            ui->model.draft_holiday_enabled = !ui->model.draft_holiday_enabled;
            update_holiday_dirty(ui);
            break;
        case 1:
            ui->model.holiday_last_rule = 0;
            if (ui->model.draft_holiday_rule.mode == PTC_RULE_MODE_UNLIMITED) {
                snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_MODE_IS_UNLIMITED_PLEASE_SWITCH));
            } else {
                ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_HOLIDAY_MINUTES, PTC_UI_OVERLAY_NONE,
                    ptc_ui_text(PTC_UI_T_SET_LEGAL_HOLIDAY_QUOTA), ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY_TOTALING_1), 4, 1, 1440, ui->model.draft_holiday_rule.minutes);
            }
            break;
        case 2:
            ui->model.holiday_last_rule = 1;
            if (ui->model.draft_makeup_workday_rule.mode == PTC_RULE_MODE_UNLIMITED) {
                snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_MODE_IS_UNLIMITED_PLEASE_SWITCH));
            } else {
                ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_MAKEUP_MINUTES, PTC_UI_OVERLAY_NONE,
                    ptc_ui_text(PTC_UI_T_SET_THE_AMOUNT_OF_REST_WORK_DAYS), ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY_TOTALING_1), 4, 1, 1440,
                    ui->model.draft_makeup_workday_rule.minutes);
            }
            break;
        case 3: {
            PtcDayRule *rule = ui->model.holiday_last_rule == 1
                ? &ui->model.draft_makeup_workday_rule : &ui->model.draft_holiday_rule;
            rule->mode = ptc_ui_next_rule_mode(rule->mode);
            update_holiday_dirty(ui);
            break;
        }
        case 4:
            discard_holiday_draft(ui);
            break;
        case 6:
        case 7:
            open_calendar_manager(ui);
            break;
        case 5:
            save_holiday_from_page(ui);
            break;
        default:
            break;
        }
        return;
    }
    if (ui->model.parent_page == PTC_UI_PARENT_GRANT) {
        int active_mode = ptc_ui_grant_hub_active_mode(&ui->model);
        switch (index) {
        case 0:
            select_grant_hub_mode(ui, 0);
            toggle_pairing_qr(ui);
            break;
        case 1:
            select_grant_hub_mode(ui, 1);
            ui->model.selected_index = 5;
            break;
        case 2:
            select_grant_hub_mode(ui, 2);
            ui->model.selected_index = 6;
            break;
        case 12:
            select_grant_hub_mode(ui, 3);
            ui->model.selected_index = 14;
            break;
        case 23: {
            int back_mode = ui->model.grant_last_onetime_mode;
            if (back_mode < 0 || back_mode > 2) back_mode = 0;
            select_grant_hub_mode(ui, back_mode);
            ui->model.selected_index = back_mode;
            break;
        }
        case 24:
        case 25:
        case 26:
            if (active_mode == 2) select_grant_local_date_mode(ui, index - 24);
            break;
        case 27:
            if (active_mode == 3) open_redemption_history(ui);
            break;
        case 28:
            if (active_mode == 1) {
                ptc_audio_play(PTC_SE_TAB);
                ui->model.grant_offline_html_source = 1u;
            }
            break;
        case 29:
            if (active_mode == 1) {
                ptc_audio_play(PTC_SE_TAB);
                ui->model.grant_offline_html_source = 2u;
            }
            break;
        case 13:
            if (active_mode == 3) toggle_passcode_reveal(ui);
            break;
        case 14:
            if (active_mode == 3) open_passcode_editor(ui, -1);
            break;
        case 15: case 16: case 17: case 18:
        case 19: case 20: case 21: case 22:
            if (active_mode == 3) {
                int p_idx = index - 15;
                if (p_idx >= 0 && p_idx < (int)ui->model.passcodes.count) {
                    ui->model.passcode_selected_index = p_idx;
                    open_passcode_editor(ui, p_idx);
                }
            }
            break;
        case 3:
            open_redemption_history(ui);
            break;
        case 4:
            open_grant_manager(ui);
            break;
        case 5:
            if (active_mode == 0) toggle_pairing_qr(ui);
            else if (active_mode == 1) export_parent_import(ui);
            else edit_grant_minutes(ui);
            break;
        case 6:
            if (active_mode == 2) generate_local_grant_code(ui);
            break;
        case 7:
        case 8:
        case 9:
        case 10:
        case 11:
            if (active_mode == 2 && !ui->waiting) {
                uint16_t minutes = ptc_ui_grant_preset_minutes(index - 7);
                if (ui->model.grant_max_minutes > 0 && minutes > ui->model.grant_max_minutes)
                    minutes = ui->model.grant_max_minutes;
                ui->model.grant_minutes = minutes;
                ptc_audio_play(PTC_SE_STEP);
            }
            break;
        default:
            break;
        }
        return;
    }
    if (ui->model.parent_page == PTC_UI_PARENT_SETTINGS) {
        switch (index) {
        case 0: change_parent_pin(ui); break;
        case 1: open_notification_preferences(ui); break;
        case 2: open_shortcut_manager(ui); break;
        case 3: open_activity_history(ui); break;
        case 4:
            refresh_album_restriction(ui);
            ui->model.overlay = PTC_UI_OVERLAY_ALBUM_MANAGER;
            ui->model.overlay_selection = ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_OFF ? 0 : 1;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_HOMEBREW_ACCESS));
            snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
                     "%s", ptc_ui_text(PTC_UI_T_THIS_FUNCTION_ONLY_CHANGES_THE_HBMENU_STARTUP));
            break;
        case 5: open_theme_overlay(ui); break;
        case 6: open_language_overlay(ui); break;
        case 7: open_lan_remote_overlay(ui); break;
        default: break;
        }
        return;
    }
    if (ui->model.parent_page != PTC_UI_PARENT_SUPPORT) return;
    if (ptc_ui_safety_action_available(&ui->model, index) == PTC_UI_ACTION_DISABLED) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                 ptc_ui_safety_action_hint(&ui->model, index));
        return;
    }
    switch (index) {
    case 0:
        if (ptc_ui_runtime_fingerprint_reconfirmation_needed(&ui->model)) {
            open_confirm_overlay(ui, PTC_UI_OPERATION_COMPLETE_SETUP, ptc_ui_text(PTC_UI_T_THE_SYSTEM_ENVIRONMENT_HAS_CHANGED_PLEASE_RECHECK),
                                 ptc_ui_text(PTC_UI_T_THE_SYSTEM_VERSION_OR_OPERATING_ENVIRONMENT_IS));
        } else if (ui->model.disable_flag_present) {
            open_confirm_overlay(ui, PTC_UI_OPERATION_COMPLETE_SETUP, ptc_ui_text(PTC_UI_T_RE_ENABLE_CONTROLS),
                                 ptc_ui_text(PTC_UI_T_RECHECK_SYSTEM_COMPATIBILITY_ONLY_AFTER_PASSING_IT));
        } else {
            open_confirm_overlay(ui, PTC_UI_OPERATION_COMPLETE_SETUP, ptc_ui_text(PTC_UI_T_CONFIRM_ENABLE_CONTROLS),
                                 ptc_ui_text(PTC_UI_T_FIRST_CHECK_SYSTEM_COMPATIBILITY_AFTER_PASSING_SAVE));
        }
        break;
    case 1:
        open_confirm_overlay(ui, PTC_UI_OPERATION_RETRY_SETUP_RELEASE, ptc_ui_text(PTC_UI_T_RETRY_REPAIR),
                             ptc_ui_text(PTC_UI_T_RERUN_THE_SECURITY_CHECK_AND_CONTINUE_FIRST));
        break;
    case 2:
        refresh_disable_flag(ui);
        if (ui->model.disable_flag_present) {
            open_confirm_overlay(ui, PTC_UI_OPERATION_COMPLETE_SETUP, ptc_ui_text(PTC_UI_T_RE_ENABLE_CONTROLS),
                                 ptc_ui_text(PTC_UI_T_RERUNS_SAFETY_CHECKS_THEN_RESUMES_QUOTA_CONTROL));
        } else {
            open_confirm_overlay(ui, PTC_UI_OPERATION_EMERGENCY_DISABLE, ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_CONTROL),
                                 ptc_ui_text(PTC_UI_T_CREATES_DISABLE_FLAG_AND_STOPS_NORMAL_CONTROL));
        }
        break;
    case 3:
        ui->config_backup_selected_path[0] = '\0';
        open_config_backup(ui);
        break;
    case 4:
        open_confirm_overlay(ui, PTC_UI_OPERATION_EXPORT_DIAGNOSTICS, ptc_ui_text(PTC_UI_T_EXPORT_DIAGNOSTIC_PACKAGE),
            ptc_ui_text(PTC_UI_T_DIAGNOSTICS_MAY_CONTAIN_DEVICE_IDS_AND_FILE));
        break;
    case 5:
#ifndef PLAYWISE_EDEN
        if (ptc_ui_support_can_load_backend(&ui->model)) {
            open_hot_reload_confirmation(ui);
            break;
        }
#endif
        open_version_update(ui, 0);
        break;
    default:
        break;
    }
}

bool quota_operation_needs_recheck(PtcUiOperation operation)
{
    return operation == PTC_UI_OPERATION_SET_TODAY_LIMIT ||
        operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES ||
        operation == PTC_UI_OPERATION_DISABLE_TODAY_LIMIT ||
        operation == PTC_UI_OPERATION_RESTORE_TODAY_POLICY;
}

void refresh_today_limit_editor(UiState *ui, bool save_after_refresh)
{
    if (!ui || ui->waiting || ui->model.overlay != PTC_UI_OVERLAY_MINUTE_EDITOR ||
        ui->model.operation != PTC_UI_OPERATION_SET_TODAY_LIMIT) return;
    ui->today_limit_refresh_pending = true;
    ui->today_limit_save_pending = save_after_refresh;
    ui->model.quota_refresh_failed = false;
    submit_status(ui);
    if (!ui->waiting) finish_today_limit_refresh(ui, false);
}

void finish_today_limit_refresh(UiState *ui, bool success)
{
    PtcUiModel *model = &ui->model;
    bool save;
    if (!ui->today_limit_refresh_pending) return;
    save = ui->today_limit_save_pending;
    ui->today_limit_refresh_pending = false;
    ui->today_limit_save_pending = false;
    if (model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR ||
        model->operation != PTC_UI_OPERATION_SET_TODAY_LIMIT) return;
    if (!success || !ptc_ui_status_is_fresh(model, (int64_t)time(NULL)) ||
        !model->played_minutes_available || model->played_minutes < 0) {
        model->quota_refresh_failed = true;
        snprintf(model->message, sizeof(model->message),
                 "%s", ptc_ui_text(PTC_UI_T_STATUS_REFRESH_FAILED_OR_THE_PLAYED_TIME));
        return;
    }
    model->quota_refresh_failed = false;
    if (!save) return;
    if (ptc_ui_limit_minutes_would_restrict(model, model->draft_minutes)) {
        char body[192];
        snprintf(body, sizeof(body),
                 ptc_ui_text(PTC_UI_T_ESTIMATED_USAGE_ABOUT_D_MIN_NEW_QUOTA),
                 model->played_minutes, (unsigned int)model->draft_minutes);
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_SET_TODAY_LIMIT,
                                    ptc_ui_text(PTC_UI_T_MAY_BE_RESTRICTED_IMMEDIATELY_AFTER_SETTING), body);
        return;
    }
    if (model->unrestricted_today == 1) {
        char body[192];
        snprintf(body, sizeof(body),
                 ptc_ui_text(PTC_UI_T_TODAY_IS_UNLIMITED_A_U_MIN_TOTAL),
                 (unsigned int)model->draft_minutes,
                 (int)model->draft_minutes - model->played_minutes);
        open_confirm_overlay(ui, PTC_UI_OPERATION_SET_TODAY_LIMIT,
                             ptc_ui_text(PTC_UI_T_UNLIMITED_TIME_WILL_BE_CHANGED_TO_LIMITED_2), body);
        return;
    }
    ptc_ui_numpad_finish(model);
    model->operation = PTC_UI_OPERATION_NONE;
    submit_minutes(ui, PTC_UI_OPERATION_SET_TODAY_LIMIT, model->draft_minutes);
}

void start_quota_recheck(UiState *ui, bool manual)
{
    const PtcUiModel *model = &ui->model;
    if (ui->waiting || model->overlay != PTC_UI_OVERLAY_CONFIRM ||
        !quota_operation_needs_recheck(model->operation)) return;
    ui->quota_recheck_pending = true;
    ui->quota_recheck_manual = manual;
    ui->quota_recheck_ready = false;
    ui->model.quota_refresh_failed = false;
    ptc_ui_quota_recheck_snapshot(model, &ui->quota_before);
    if (model->operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES) {
        ui->quick_add_remaining = ptc_ui_preview_remaining_minutes(model);
        ui->quick_add_effective = ptc_ui_preview_effective_add_minutes(model);
        ui->quick_add_quota = model->forecast[0].minutes;
        ui->quick_add_resting = strcmp(model->eye_care_phase, "resting") == 0;
    }
    ptc_ui_confirm_hold_update(&ui->confirm_hold, false, ptc_ui_anim_now_ms(), DANGER_CONFIRM_HOLD_MS);
    ui->model.confirm_hold_progress = 0;
    submit_status(ui);
    if (!ui->waiting) finish_quota_recheck(ui, false);
}

void finish_quota_recheck(UiState *ui, bool success)
{
    PtcUiModel *model = &ui->model;
    PtcUiQuotaRecheckDecision decision;
    bool hold;
    if (!ui->quota_recheck_pending) return;
    ui->quota_recheck_pending = false;
    if (model->overlay != PTC_UI_OVERLAY_CONFIRM ||
        model->operation != ui->quota_before.operation) return;
    decision = ptc_ui_quota_recheck_decide(&ui->quota_before, model, success,
        ui->quota_recheck_manual, (int64_t)time(NULL), &hold);
    if (model->operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES) {
        if (decision == PTC_UI_QUOTA_RECHECK_BLOCK || !quick_add_context_valid(ui) ||
            ptc_ui_today_quick_add_preview(model, model->draft_minutes, time(NULL)) < 0) {
            ptc_ui_cancel_overlay(model);
            snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_REMAINING_PENDING_REFRESH));
            return;
        }
        if (ui->quick_add_remaining != ptc_ui_preview_remaining_minutes(model) ||
            ui->quick_add_effective != ptc_ui_preview_effective_add_minutes(model) ||
            ui->quick_add_quota != model->forecast[0].minutes ||
            ui->quick_add_resting != (strcmp(model->eye_care_phase, "resting") == 0))
            decision = PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN;
        format_quick_add_result(model, model->overlay_body, sizeof(model->overlay_body));
    }
    if (decision == PTC_UI_QUOTA_RECHECK_BLOCK) {
        ui->quota_recheck_ready = false;
        model->quota_refresh_failed = true;
        snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_REFRESH_FAILED_AND_WAS_NOT_SUBMITTED_PRESS));
        return;
    }
    model->quota_refresh_failed = false;
    model->confirm_hold_required = hold;
    if (decision == PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN) {
        ui->quota_recheck_ready = false;
        snprintf(model->overlay_title, sizeof(model->overlay_title),
                 "%s", ui->quota_recheck_manual ? ptc_ui_text(PTC_UI_T_THE_ESTIMATE_HAS_BEEN_REFRESHED_PLEASE_CONFIRM) : ptc_ui_text(PTC_UI_T_THE_STATUS_HAS_CHANGED_PLEASE_RECONFIRM));
        snprintf(model->message, sizeof(model->message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_REMAINING_VALUE_HAS_BEEN_RECALCULATED_USING));
        return;
    }
    ui->quota_recheck_ready = true;
    confirm_operation(ui);
}

void confirm_operation(UiState *ui)
{
    PtcCompanionStatus status;
    if (ui->model.parent_support_only && ui->model.operation != PTC_UI_OPERATION_EXPORT_DIAGNOSTICS) {
        ptc_ui_cancel_overlay(&ui->model);
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_READ_ONLY_SUPPORT));
        return;
    }
    if (ui->model.overlay == PTC_UI_OVERLAY_CONFIRM &&
        quota_operation_needs_recheck(ui->model.operation)) {
        if (ui->quota_recheck_pending || ui->waiting) return;
        if (!ui->quota_recheck_ready) {
            start_quota_recheck(ui, false);
            return;
        }
        ui->quota_recheck_ready = false;
    }
    PtcUiOverlay return_overlay = ui->model.confirm_return_overlay;
    bool held_danger_confirmation = ui->model.confirm_hold_required;
    PtcUiOperation operation = ptc_ui_take_confirmed_operation(&ui->model);
    switch (operation) {
    case PTC_UI_OPERATION_ROTATE_LAN_SECRET:
        if (return_overlay == PTC_UI_OVERLAY_LAN_REMOTE &&
            ((ui->model.view == PTC_UI_PARENT && !ui->model.parent_support_only) ||
             (ui->model.view == PTC_UI_SETUP && ui->setup_parent_authorized)))
            confirm_lan_remote_rotation(ui);
        break;
    case PTC_UI_OPERATION_DELETE_PASSCODE:
        confirm_delete_passcode(ui);
        break;
    case PTC_UI_OPERATION_ONLINE_UPDATE:
    case PTC_UI_OPERATION_UPDATE_RECOVER:
    case PTC_UI_OPERATION_UPDATE_CLEANUP:
        confirm_online_update(ui, operation);
        break;
    case PTC_UI_OPERATION_IMPORT_CALENDAR:
    case PTC_UI_OPERATION_ACTIVATE_CALENDAR:
        submit_calendar_operation(ui, operation);
        break;
#ifndef PLAYWISE_EDEN
    case PTC_UI_OPERATION_HOT_RELOAD:
        if (ui->waiting || ui->recovering_redemption || ui->model.recovery_active ||
            ui->updater.worker_live || ui->updater.status == PTC_UPDATE_RECOVERY_REQUIRED) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_OPERATION_OR_RECOVERY_HAS_NOT));
        } else if (ptc_hot_reload_begin(&ui->hot_reload)) {
            ptc_companion_transport_set_suspended(&ui->transport, true);
            ui->hot_reload_terminal_handled = false;
            ui->waiting = true;
            ui->model.waiting = true;
            sync_hot_reload_model(ui);
            ptc_ui_upgrade_flow_open(&ui->model, PTC_UI_UPGRADE_FLOW_HOT_RELOAD,
                true, !ui->model.hot_reload_capture_restart, ui->hot_reload.detail);
            ui->model.upgrade_flow_substep = 1;
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ui->hot_reload.detail);
        } else {
            sync_hot_reload_model(ui);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                ui->hot_reload.detail[0] ? ui->hot_reload.detail : ptc_ui_text(PTC_UI_T_THE_CHECK_BEFORE_LOADING_THE_NEW_VERSION));
        }
        break;
#endif
    case PTC_UI_OPERATION_EXPORT_DIAGNOSTICS:
        export_diagnostics(ui);
        break;
    case PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION:
    case PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY:
    case PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY: {
        char error[160] = {0};
        bool ok = operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION
            ? ptc_album_restriction_enable(ui->client.storage, error, sizeof(error))
            : ptc_album_restriction_restore(ui->client.storage,
                operation == PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY, error, sizeof(error));
        refresh_album_restriction(ui);
        refresh_recovery_state(ui);
        if (return_overlay == PTC_UI_OVERLAY_ALBUM_MANAGER) {
            ui->model.overlay = PTC_UI_OVERLAY_ALBUM_MANAGER;
            ui->model.overlay_selection = ui->model.album_restriction_state == PTC_ALBUM_RESTRICTION_OFF ? 0 : 1;
            snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_ADVANCED_ENTRY_TO_HOMEBREW_MENU));
            snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_THE_STATUS_HAS_BEEN_RECHECKED_CONFIGURATION_CHANGES));
        }
        if (ok) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                     operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION
                       ? ptc_ui_text(PTC_UI_T_PROTECTION_HAS_BEEN_TURNED_ON_AFTER_RESTARTING)
                       : ptc_ui_text(PTC_UI_T_THE_ORIGINAL_HOMEBREW_MENU_ENTRY_METHOD_HAS));
        } else {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     ptc_ui_text(PTC_UI_T_NO_SETTING_CHANGED_S), error[0] ? error : ptc_ui_text(PTC_UI_T_PLEASE_TRY_AGAIN_LATER));
        }
        break;
    }
    case PTC_UI_OPERATION_SET_TODAY_LIMIT:
        if (!held_danger_confirmation &&
            ptc_ui_limit_minutes_would_restrict(&ui->model, ui->model.draft_minutes)) {
            open_danger_confirm_overlay(ui, operation, ptc_ui_text(PTC_UI_T_WILL_BE_RESTRICTED_IMMEDIATELY_AFTER_SETTING),
                ptc_ui_text(PTC_UI_T_THE_NEW_AMOUNT_IS_NOT_HIGHER_THAN));
            break;
        }
        submit_minutes(ui, operation, ui->model.draft_minutes);
        break;
    case PTC_UI_OPERATION_ADD_TODAY_MINUTES:
        submit_minutes(ui, operation, ui->model.draft_minutes);
        ui->quick_add_submitted = ui->waiting;
        break;
    case PTC_UI_OPERATION_SAVE_WEEKLY:
        submit_weekly(ui);
        break;
    case PTC_UI_OPERATION_SAVE_HOLIDAY:
        submit_holiday_policy(ui);
        break;
    case PTC_UI_OPERATION_SAVE_SCHEDULED:
        if (ptc_scheduled_override_is_valid(&ui->model.draft_scheduled_override))
            submit_scheduled_override(ui);
        break;
    case PTC_UI_OPERATION_SAVE_BEDTIME:
        {
        PtcBedtimePolicy policy = ptc_ui_bedtime_section_policy(&ui->model,
            ui->model.bedtime_section);
        time_t raw_now = time(NULL);
        struct tm *tm_now = localtime(&raw_now);
        uint16_t minute_of_day = tm_now ? (uint16_t)(tm_now->tm_hour * 60 + tm_now->tm_min) : 0;
        /* Re-evaluate the current window after the hold and environment check. */
        PtcUiBedtimeImpact impact = ptc_ui_bedtime_save_impact(&ui->model,
            minute_of_day, (int64_t)raw_now);
        if (!held_danger_confirmation &&
            (impact == PTC_UI_BEDTIME_IMPACT_RESTRICT ||
             impact == PTC_UI_BEDTIME_IMPACT_UNKNOWN)) {
            open_danger_confirm_overlay(ui, operation, ptc_ui_text(PTC_UI_T_POSSIBLY_ENTER_BEDTIME_RESTRICTION_IMMEDIATELY),
                ptc_ui_text(PTC_UI_T_THE_CURRENT_BEDTIME_WINDOW_OR_STATUS_HAS));
            break;
        }
        if (ptc_bedtime_policy_is_valid(&policy))
            submit_bedtime_policy(ui);
        else {
            cancel_bedtime_navigation(ui);
            snprintf(ui->model.message, sizeof(ui->model.message),
                "%s", ptc_ui_text(PTC_UI_T_THE_BEDTIME_DRAFT_HAS_CHANGED_PLEASE_CHECK));
        }
        }
        break;
    case PTC_UI_OPERATION_DISABLE_TODAY_LIMIT:
        submit_transport_empty(ui, "disable_today_limit", ptc_ui_text(PTC_UI_T_LIFTING_CURRENT_RESTRICTIONS), ptc_ui_text(PTC_UI_T_FAILED_TO_LIFT_CURRENT_RESTRICTION));
        break;
    case PTC_UI_OPERATION_RESTORE_TODAY_POLICY:
        {
        PtcEffectiveRule restored = ptc_ui_rule_after_today_restore(&ui->model);
        bool restricts = restored.rule.mode == PTC_RULE_MODE_LIMIT &&
            (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL)) ||
             !ui->model.played_minutes_available || ui->model.played_minutes < 0 ||
             (int)restored.rule.minutes <= ui->model.played_minutes);
        if (restricts && !held_danger_confirmation) {
            open_danger_confirm_overlay(ui, operation, ptc_ui_text(PTC_UI_T_MAY_BE_RESTRICTED_IMMEDIATELY_AFTER_CLEARING),
                ptc_ui_text(PTC_UI_T_THE_CURRENT_STATUS_HAS_CHANGED_PLEASE_CHECK));
            break;
        }
        submit_transport_empty(ui, "restore_today_policy", ptc_ui_text(PTC_UI_T_CLEARING_TODAY_S_QUOTA_ADJUSTMENT), ptc_ui_text(PTC_UI_T_FAILED_TO_CLEAR_TODAY_S_QUOTA_ADJUSTMENT));
        }
        break;
    case PTC_UI_OPERATION_SKIP_BEDTIME:
        submit_bedtime_skip(ui);
        break;
    case PTC_UI_OPERATION_SAVE_SCHOOL:
        submit_school_policy(ui);
        break;
    case PTC_UI_OPERATION_CONFIRM_SCHOOL:
        ui->pending_school_save = true;
        submit_bedtime_confirmation(ui);
        break;
    case PTC_UI_OPERATION_SKIP_SCHOOL:
        submit_school_skip(ui, false);
        break;
    case PTC_UI_OPERATION_CLEAR_SCHOOL_SKIP:
        if (!held_danger_confirmation &&
            school_window_is_active_now(&ui->model, ui->model.school_pending_window)) {
            char body[sizeof(ui->model.overlay_body)];
            snprintf(body, sizeof(body), "%s", ui->model.overlay_body);
            open_danger_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_SCHOOL_SKIP,
                ptc_ui_text(PTC_UI_T_SCHOOL_UNSKIP), body);
            break;
        }
        submit_school_skip(ui, true);
        break;
    case PTC_UI_OPERATION_CREATE_CONFIG_BACKUP: submit_config_backup(ui, false); break;
    case PTC_UI_OPERATION_RESTORE_CONFIG_BACKUP: submit_config_backup(ui, true); break;
    case PTC_UI_OPERATION_CONFIG_REQUIREMENTS:
        ui->pending_config_restore = true; submit_bedtime_confirmation(ui); break;
    case PTC_UI_OPERATION_SAVE_DOCK:
        submit_dock_policy(ui);
        break;
    case PTC_UI_OPERATION_WAIVE_DOCK:
        submit_dock_waiver(ui);
        break;
    case PTC_UI_OPERATION_CONFIRM_DOCK:
        ui->pending_dock_save = true;
        submit_bedtime_confirmation(ui);
        break;
    case PTC_UI_OPERATION_LEAVE_DOCK:
        ui->model.draft_dock_policy = ui->model.dock_policy;
        ui->model.dock_dirty = false;
        if (!ptc_ui_return_today_settings(&ui->model)) {
            ui->model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
            ui->model.selected_index = 5;
        }
        break;
    case PTC_UI_OPERATION_SKIP_EYE_CARE:
        submit_eye_care_skip(ui);
        break;
    case PTC_UI_OPERATION_CLEAR_BEDTIME_SKIP:
        submit_clear_bedtime_skip(ui);
        break;
    case PTC_UI_OPERATION_CLEAR_REDEMPTION_HISTORY:
        submit_transport_empty(ui, "clear_redemption_history", ptc_ui_text(PTC_UI_T_CLEARING_GRANT_CODE_USAGE_RECORDS), ptc_ui_text(PTC_UI_T_FAILED_TO_CLEAR_USAGE_RECORDS));
        break;
    case PTC_UI_OPERATION_CLEAR_ACTIVITY_HISTORY:
        submit_transport_empty(ui, "clear_activity_history", ptc_ui_text(PTC_UI_T_CLEARING_FAMILY_ACTIVITY_RECORDS), ptc_ui_text(PTC_UI_T_FAILED_TO_CLEAR_FAMILY_ACTIVITY_RECORDS));
        break;
    case PTC_UI_OPERATION_REDEEM_OFFLINE_CODE:
        ui->code_previous_after_available = ui->model.code_preview_after_available;
        ui->code_previous_after_zero = ui->model.code_preview_after_available &&
            ui->model.code_preview_after_minutes == 0;
        ui->code_previous_capped = ui->model.code_preview_capped;
        ui->code_previous_converts_unlimited = ui->model.code_preview_converts_unlimited;
        ui->code_preview_recheck = true;
        submit_preview_offline_code(ui, ui->model.pending_code);
        break;
    case PTC_UI_OPERATION_SAVE_CREDENTIAL:
        if (!commit_credential(ui)) snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_EXTRA_TIME_CODE_KEY));
        break;
    case PTC_UI_OPERATION_RESET_PAIRING_URL:
        apply_default_pairing_base_url(ui);
        break;
    case PTC_UI_OPERATION_SAVE_PAIRING_URL:
        (void)commit_pairing_base_url(ui);
        break;
    case PTC_UI_OPERATION_COMPLETE_SETUP:
        start_reconfirm_activation(ui, false);
        break;
    case PTC_UI_OPERATION_RETRY_SETUP_RELEASE:
        submit_transport_empty(ui, "retry_setup_release", ptc_ui_text(PTC_UI_T_RETRYING_TO_LIFT_CURRENT_RESTRICTIONS), ptc_ui_text(PTC_UI_T_RETRY_PRE_DELIMITATION_FAILED));
        break;
    case PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT:
        submit_transport_empty(ui, "restore_install_snapshot", ptc_ui_text(PTC_UI_T_RESTORING_TO_PRE_INSTALLATION_STATE), ptc_ui_text(PTC_UI_T_FAILED_TO_RESTORE_PRE_INSTALLATION_STATE));
        break;
    case PTC_UI_OPERATION_EMERGENCY_DISABLE:
        set_local_sd_command(ui, ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_CONTROL));
        status = ptc_companion_set_disable_flag(&ui->client, true);
        (void)ptc_companion_transport_notify_storage_changed(&ui->transport);
        ui->model.feedback_detail[0] = '\0';
        if (status == PTC_COMPANION_OK) {
            ui->model.disable_flag_present = true;
            snprintf(ui->model.result_status, sizeof(ui->model.result_status), "ok");
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_BACKGROUND_CONTROL_HAS_BEEN_EMERGENCY_DEACTIVATED));
        } else {
            set_message(ui, ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_FAILED), status);
        }
        break;
    case PTC_UI_OPERATION_RESUME_CONTROL:
        set_local_sd_command(ui, ptc_ui_text(PTC_UI_T_RELEASE_EMERGENCY_DISABLE));
        status = ptc_companion_set_disable_flag(&ui->client, false);
        (void)ptc_companion_transport_notify_storage_changed(&ui->transport);
        ui->model.feedback_detail[0] = '\0';
        if (status == PTC_COMPANION_OK) {
            ui->model.disable_flag_present = false;
            snprintf(ui->model.result_status, sizeof(ui->model.result_status), "ok");
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DISABLEMENT_HAS_BEEN_LIFTED_AND_BACKGROUND));
        } else {
            set_message(ui, ptc_ui_text(PTC_UI_T_FAILED_TO_RELEASE_EMERGENCY_DEACTIVATION), status);
        }
        break;
    default:
        break;
    }
}

void accept_numpad(UiState *ui)
{
    PtcUiNumpadPurpose purpose = ui->model.numpad_purpose;
    uint16_t value = 0;
    char code[9];
    if (purpose == PTC_UI_NUMPAD_WEEKLY_MINUTES && weekly_editing_blocked(ui)) {
        return;
    }
    if (!ptc_ui_numpad_validate(&ui->model, &value)) {
        return;
    }
    if (purpose == PTC_UI_NUMPAD_OFFLINE_CODE) {
        snprintf(code, sizeof(code), "%s", ui->model.numpad_text);
        snprintf(ui->model.pending_code, sizeof(ui->model.pending_code), "%s", code);
        ptc_ui_numpad_finish(&ui->model);
        ui->code_preview_recheck = false;
        submit_preview_offline_code(ui, code);
        return;
    }
    if (purpose == PTC_UI_NUMPAD_WEEKLY_MINUTES) {
        ui->model.draft_week[ui->model.editor_index].minutes = value;
        ui->model.weekly_dirty = memcmp(ui->model.draft_week, ui->model.current_week, sizeof(ui->model.draft_week)) != 0;
    } else if (purpose == PTC_UI_NUMPAD_HOLIDAY_MINUTES) {
        ui->model.draft_holiday_rule.minutes = value;
        update_holiday_dirty(ui);
    } else if (purpose == PTC_UI_NUMPAD_MAKEUP_MINUTES) {
        ui->model.draft_makeup_workday_rule.minutes = value;
        update_holiday_dirty(ui);
    } else if (purpose == PTC_UI_NUMPAD_SCHEDULED_MINUTES) {
        ui->model.draft_scheduled_override.rule.minutes = value;
    } else if (purpose == PTC_UI_NUMPAD_GRANT_MINUTES) {
        ui->model.grant_minutes = value;
    } else if (purpose == PTC_UI_NUMPAD_DOCK_MINUTES) {
        ui->model.draft_dock_policy.undocked_daily_minutes = value;
        ui->model.dock_dirty = ptc_ui_dock_dirty(&ui->model);
    } else if (purpose == PTC_UI_NUMPAD_EYE_CARE_PLAY) {
        ui->model.draft_eye_care_policy.play_minutes = value > 240 ? 240 : (value < 1 ? 1 : value);
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
    } else if (purpose == PTC_UI_NUMPAD_EYE_CARE_REST) {
        ui->model.draft_eye_care_policy.rest_minutes = value > 60 ? 60 : (value < 1 ? 1 : value);
        ui->model.eye_care_dirty = ptc_ui_eye_care_dirty(&ui->model);
    } else if (purpose == PTC_UI_NUMPAD_SCHOOL_TIME) {
        school_accept_time(ui, value);
    } else if (purpose == PTC_UI_NUMPAD_BEDTIME_TIME) {
        PtcBedtimeWindow *window;
        if (ui->model.numpad_return_overlay == PTC_UI_OVERLAY_BEDTIME_WINDOW ||
            ui->model.numpad_return_overlay == PTC_UI_OVERLAY_NONE) {
            int day = ui->model.bedtime_editor_day;
            if (day < 0 || day >= 7) day = 1;
            window = &ui->model.draft_bedtime_policy.week[day];
        } else if (ui->model.numpad_return_overlay == PTC_UI_OVERLAY_BEDTIME) {
            window = &ui->model.draft_bedtime_policy.week[0];
        } else {
            PtcBedtimeSpecialRule *rule = ui->model.bedtime_special_kind == 0
                ? &ui->model.draft_bedtime_policy.holiday_rule
                : (ui->model.bedtime_special_kind == 1
                    ? &ui->model.draft_bedtime_policy.makeup_workday_rule
                    : &ui->model.draft_bedtime_policy.scheduled_override.rule);
            rule->mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
            rule->window.enabled = true;
            window = &rule->window;
        }
        if (ui->model.bedtime_editor_time_target == PTC_UI_BEDTIME_TIME_START)
            window->start_minute = value;
        else
            window->end_minute = value;
        if (ui->model.numpad_return_overlay == PTC_UI_OVERLAY_BEDTIME) {
            for (int day = 1; day < 7; ++day) {
                if (ui->model.bedtime_editor_time_target == PTC_UI_BEDTIME_TIME_START)
                    ui->model.draft_bedtime_policy.week[day].start_minute = value;
                else
                    ui->model.draft_bedtime_policy.week[day].end_minute = value;
            }
        }
        update_bedtime_dirty(ui);
    } else if (purpose == PTC_UI_NUMPAD_GRANT_DATE) {
        ui->model.grant_date_mode = 2;
        ui->model.grant_target_day_index = value;
        ui->model.grant_notice[0] = '\0';
    } else if (purpose == PTC_UI_NUMPAD_DATE_START) {
        PtcUiDateRangeTarget target = ui->model.numpad_date_target;
        uint16_t *start = NULL;
        uint16_t *end = NULL;
        if (target == PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE) {
            start = &ui->model.draft_scheduled_override.start_day_index;
            end = &ui->model.draft_scheduled_override.end_day_index;
        } else if (target == PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED) {
            start = &ui->model.draft_bedtime_policy.scheduled_override.start_day_index;
            end = &ui->model.draft_bedtime_policy.scheduled_override.end_day_index;
        } else if (target == PTC_UI_DATE_TARGET_SCHOOL_DATE) {
            start = &ui->model.draft_school_policy.date_start;
            end = &ui->model.draft_school_policy.date_end;
        } else if (target == PTC_UI_DATE_TARGET_PASSCODE) {
            start = &ui->model.passcode_draft.start_day_index;
            end = &ui->model.passcode_draft.end_day_index;
        }
        if (start && end) {
            uint32_t duration = *end >= *start ? (uint32_t)*end - *start + 1u : 1u;
            *start = value;
            if (target != PTC_UI_DATE_TARGET_PASSCODE || ui->model.passcode_validity_preset != 0) {
                uint32_t next_end = (uint32_t)value + duration - 1u;
                *end = next_end <= UINT16_MAX ? (uint16_t)next_end : UINT16_MAX;
            }
            if (target == PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED) update_bedtime_dirty(ui);
            else if (target == PTC_UI_DATE_TARGET_SCHOOL_DATE) school_mark_dirty(ui);
            else if (target == PTC_UI_DATE_TARGET_PASSCODE) ui->model.passcode_editor_error[0] = '\0';
        }
    } else if (purpose == PTC_UI_NUMPAD_DATE_SPAN) {
        PtcUiDateRangeTarget target = ui->model.numpad_date_target;
        uint16_t *start = NULL;
        uint16_t *end = NULL;
        if (target == PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE) {
            start = &ui->model.draft_scheduled_override.start_day_index;
            end = &ui->model.draft_scheduled_override.end_day_index;
        } else if (target == PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED) {
            start = &ui->model.draft_bedtime_policy.scheduled_override.start_day_index;
            end = &ui->model.draft_bedtime_policy.scheduled_override.end_day_index;
        } else if (target == PTC_UI_DATE_TARGET_SCHOOL_DATE) {
            start = &ui->model.draft_school_policy.date_start;
            end = &ui->model.draft_school_policy.date_end;
        } else if (target == PTC_UI_DATE_TARGET_PASSCODE) {
            start = &ui->model.passcode_draft.start_day_index;
            end = &ui->model.passcode_draft.end_day_index;
        }
        if (start && end) {
            uint32_t next_end = (uint32_t)(*start) + (uint32_t)value - 1u;
            *end = next_end <= UINT16_MAX ? (uint16_t)next_end : UINT16_MAX;
            if (target == PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED) update_bedtime_dirty(ui);
            else if (target == PTC_UI_DATE_TARGET_SCHOOL_DATE) school_mark_dirty(ui);
            else if (target == PTC_UI_DATE_TARGET_PASSCODE) ui->model.passcode_editor_error[0] = '\0';
        }
    } else if (purpose == PTC_UI_NUMPAD_PASSCODE_CODE) {
        snprintf(ui->model.passcode_draft.code, sizeof(ui->model.passcode_draft.code), "%s", ui->model.numpad_text);
        ui->model.passcode_editor_error[0] = '\0';
    } else if (purpose == PTC_UI_NUMPAD_PASSCODE_MINUTES) {
        ui->model.passcode_draft.minutes = value;
        ui->model.passcode_editor_error[0] = '\0';
    } else if (purpose == PTC_UI_NUMPAD_PASSCODE_MAX_USES) {
        ui->model.passcode_draft.max_uses = (uint8_t)value;
        ui->model.passcode_editor_error[0] = '\0';
    } else if (purpose == PTC_UI_NUMPAD_PASSCODE_INTERVAL) {
        ui->model.passcode_draft.interval_days = value;
        ui->model.passcode_editor_error[0] = '\0';
    } else if (purpose == PTC_UI_NUMPAD_MINUTES) {
        ui->model.draft_minutes = value;
    }
    ptc_ui_numpad_finish(&ui->model);
}


void close_code_result(UiState *ui)
{
    bool terminal;
    if (!ui || ui->model.overlay != PTC_UI_OVERLAY_CODE_RESULT) return;
    terminal = !ui->model.code_result_pending;
    ptc_ui_cancel_overlay(&ui->model);
    if (terminal) {
        if (ptc_companion_pending_redemption_clear(&ui->client) != PTC_COMPANION_OK) {
            snprintf(ui->model.message, sizeof(ui->model.message),
                     "%s", ptc_ui_text(PTC_UI_T_THE_REDEMPTION_RESULT_HAS_BEEN_DISPLAYED_BUT));
        }
        memset(&ui->pending_redemption, 0, sizeof(ui->pending_redemption));
        ui->model.code_result_failed = false;
    } else {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_GRANT_RESULT_IS_STILL_BEING_CONFIRMED));
    }
}
