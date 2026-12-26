#include "ui_render_internal.h"
#include "../../common/protocol/error_code.h"

static void masked_value(const char *value, bool revealed, char *out, size_t out_size)
{
    size_t length;
    if (revealed) {
        snprintf(out, out_size, "%s", value && value[0] ? value : "--");
        return;
    }
    length = value ? strlen(value) : 0U;
    snprintf(out, out_size, "%s", length ? "************************" : "--");
}

static void draw_credential_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    UiRect current_box;
    UiRect input_box = to_uirect(ptc_ui_credential_input_rect());
    char current[96];
    char next[96];
    bool valid;
    bool dirty;
    draw_dialog_shell(pixels, stride, model, &dialog, 900, 500);
    current_box = (UiRect){dialog.x + 42, dialog.y + 132, 600, 56};
    masked_value(model->credential_current, model->credential_kind == 1 || model->credential_revealed, current, sizeof(current));
    masked_value(model->credential_new, model->credential_kind == 1 || model->credential_new_revealed, next, sizeof(next));
    draw_text(pixels, stride, dialog.x + 42, dialog.y + 122, ptc_ui_text(PTC_UI_T_CURRENT_VALUE), 17, UI_MUTED);
    fill_round_rect(pixels, stride, current_box, 16, UI_PAGE);
    if (model->credential_kind == 2 && model->credential_revealed) {
        if (strlen(current) > 32U) {
            char first[33];
            memcpy(first, current, 32U);
            first[32] = '\0';
            draw_text(pixels, stride, current_box.x + 16, current_box.y + 23, first, 14, UI_INK);
            draw_text(pixels, stride, current_box.x + 16, current_box.y + 44, current + 32, 14, UI_INK);
        } else {
            draw_text(pixels, stride, current_box.x + 16, current_box.y + 36, current, 14, UI_INK);
        }
    } else {
        draw_text(pixels, stride, current_box.x + 16, current_box.y + 36, current, 18, UI_INK);
    }
    if (model->credential_kind == 2) {
        draw_candidate_button(pixels, stride, ptc_ui_credential_reveal_rect(),
                              model->credential_revealed ? ptc_ui_text(PTC_UI_T_ZR_HIDE_CURRENT_KEY) : ptc_ui_text(PTC_UI_T_ZR_DISPLAYS_THE_CURRENT_KEY),
                              UI_PAGE, UI_ACCENT,
                              model->overlay_selection == PTC_UI_CREDENTIAL_REVEAL, false);
    }
    draw_text(pixels, stride, dialog.x + 42, dialog.y + 215, ptc_ui_text(PTC_UI_T_NEW_VALUE), 17, UI_MUTED);
    fill_round_rect(pixels, stride, input_box, 12, UI_ACCENT_SOFT);
    draw_rect_outline(pixels, stride, input_box, 12, model->overlay_selection == PTC_UI_CREDENTIAL_INPUT ? 3 : 1, model->overlay_selection == PTC_UI_CREDENTIAL_INPUT ? UI_ACCENT : UI_CONTROL);
    if (model->overlay_selection == PTC_UI_CREDENTIAL_INPUT) {
        draw_text(pixels, stride, input_box.x + input_box.width - 72, input_box.y + 20, "A / X", 14, UI_ACCENT);
    }
    if (model->credential_kind == 2 && model->credential_new_revealed) {
        if (strlen(next) > 32U) {
            char first[33];
            memcpy(first, next, 32U);
            first[32] = '\0';
            draw_text(pixels, stride, input_box.x + 16, input_box.y + 25, first, 14, UI_INK);
            draw_text(pixels, stride, input_box.x + 16, input_box.y + 48, next + 32, 14, UI_INK);
        } else {
            draw_text(pixels, stride, input_box.x + 16, input_box.y + 40, next, 14, UI_INK);
        }
    } else {
        draw_text(pixels, stride, input_box.x + 16, input_box.y + 40, next, 18, UI_INK);
    }
    draw_candidate_button(pixels, stride, ptc_ui_credential_random_rect(), ptc_ui_text(PTC_UI_T_Y_RANDOMLY_GENERATED),
                          UI_PAGE, UI_ACCENT,
                          model->overlay_selection == PTC_UI_CREDENTIAL_RANDOM, false);
    if (model->credential_kind == 2) {
        draw_candidate_button(pixels, stride, ptc_ui_credential_demo_rect(),
                              model->demo_secret_enabled ? ptc_ui_text(PTC_UI_T_R_EXIT_THE_DEMO_AND_CHANGE_THE) : ptc_ui_text(PTC_UI_T_R_USE_PUBLIC_DEMO_KEY),
                              model->demo_secret_enabled ? UI_PAGE : UI_DANGER_SOFT,
                              model->demo_secret_enabled ? UI_ACCENT : UI_DANGER,
                              model->overlay_selection == PTC_UI_CREDENTIAL_DEMO, false);
        draw_text(pixels, stride, dialog.x + 332, dialog.y + 350,
                  ptc_ui_text(PTC_UI_T_IT_IS_RECOMMENDED_TO_USE_RANDOM_GENERATION), 17, UI_MUTED);
    }
    valid = model->credential_kind == 1
        ? ptc_device_id_valid(model->credential_new)
        : ptc_grant_secret_valid(model->credential_new);
    dirty = strcmp(model->credential_current, model->credential_new) != 0;
    draw_candidate_button(pixels, stride, ptc_ui_confirm_rect(model->overlay),
                          dirty ? ptc_ui_text(PTC_UI_T_SAVE) : ptc_ui_text(PTC_UI_T_NO_MODIFICATION),
                          UI_ACCENT, UI_ON_ACCENT,
                          model->overlay_selection == PTC_UI_CREDENTIAL_SAVE, !valid || !dirty);
    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay), ptc_ui_text(PTC_UI_T_B_BACK),
                       UI_RAISED, UI_INK, true);
    draw_text(pixels, stride, dialog.x + 42, dialog.y + 406,
              ptc_ui_text(PTC_UI_T_DIRECTION_KEY_SELECTION_A_OK_X_MANUAL), 16, UI_MUTED);
}

static void draw_code_result_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    PtcUiModel shell_model = *model;
    char before_value[48];
    char after_value[48];
    char actual_value[48];
    char fitted[160];
    bool pending = model->code_result_pending;
    bool failed = model->code_result_failed;
    bool already_used = failed && model->error_code == PTC_ERR_USED_TOKEN;
    bool can_confirm_balance = !pending && !failed && ptc_ui_status_is_fresh(model, ptc_ui_render_now());
    format_duration(model->code_actual_add_minutes, actual_value, sizeof(actual_value));
    if (model->code_result_pending) {
        snprintf(shell_model.overlay_title, sizeof(shell_model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRMING_GRANT_RESULT));
        snprintf(shell_model.overlay_body, sizeof(shell_model.overlay_body),
                 "%s", ptc_ui_text(PTC_UI_T_THE_LAST_CONFIRMED_REDEMPTION_REQUEST_HAS_BEEN));
    } else if (model->code_result_failed) {
        snprintf(shell_model.overlay_title, sizeof(shell_model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_GRANT_FAILED));
        snprintf(shell_model.overlay_body, sizeof(shell_model.overlay_body),
                 "%s", ptc_ui_code_failure_guidance(model->error_code));
    } else {
        snprintf(shell_model.overlay_title, sizeof(shell_model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_GRANT_SUCCESSFUL));
        snprintf(shell_model.overlay_body, sizeof(shell_model.overlay_body),
                 "%s", ptc_ui_text(PTC_UI_T_THIS_GRANT_CODE_HAS_BEEN_USED_AND));
    }
    draw_dialog_shell(pixels, stride, &shell_model, &dialog, 860, 476);

    /* Top-right semantic status badge */
    {
        const char *badge_txt = model->code_result_pending ? ptc_ui_text(PTC_UI_T_REDEEM_PENDING_BADGE)
            : (already_used ? ptc_ui_text(PTC_UI_T_GRANT_FAILED)
                : ptc_ui_text(failed ? PTC_UI_T_REDEEM_NOT_CONSUMED_BADGE : PTC_UI_T_REDEEM_SUCCESS_BADGE));
        uint32_t bbg = model->code_result_pending ? UI_WARNING_SOFT
            : (model->code_result_failed ? UI_DANGER_SOFT : UI_SUCCESS_SOFT);
        uint32_t bbd = model->code_result_pending ? UI_WARNING_BORDER
            : (model->code_result_failed ? UI_DANGER_BORDER : UI_SUCCESS_BORDER);
        uint32_t bfg = model->code_result_pending ? UI_WARNING_TEXT
            : (model->code_result_failed ? UI_DANGER : UI_SUCCESS);
        int bw = measure_text(badge_txt, 13) + 24;
        if (bw > 240) bw = 240;
        UiRect bpill = {dialog.x + dialog.width - 34 - bw, dialog.y + 26, bw, 28};
        fill_round_rect(pixels, stride, bpill, 14, bbg);
        draw_rect_outline(pixels, stride, bpill, 14, 1, bbd);
        fit_text(fitted, sizeof(fitted), badge_txt, 13, bpill.width - 14);
        draw_text_center(pixels, stride, bpill, fitted, 13, bfg);
    }

    draw_redeem_step_bar(pixels, stride,
                         (UiRect){dialog.x + 54, dialog.y + 72, dialog.width - 108, 30}, 2);

    /* Concise body guidance line */
    draw_wrapped_text(pixels, stride, dialog.x + 54, dialog.y + 123,
                      shell_model.overlay_body, 15, dialog.width - 108, 18, 2, UI_MUTED);

    if (model->code_before_unlimited) snprintf(before_value, sizeof(before_value), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
    else format_duration(model->code_before_remaining_available ? model->code_before_remaining_minutes : -1,
                         before_value, sizeof(before_value));
    if (model->code_result_pending) {
        format_duration(model->code_preview_after_available ? model->code_preview_after_minutes : -1,
                        after_value, sizeof(after_value));
    } else if (!can_confirm_balance) snprintf(after_value, sizeof(after_value), "%s", ptc_ui_text(PTC_UI_T_STATUS_UNCONFIRMED));
    else if (model->unrestricted_today == 1) snprintf(after_value, sizeof(after_value), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
    else format_duration(model->remaining_available ? model->remaining_minutes : -1,
                         after_value, sizeof(after_value));

    int card_w = (dialog.width - 108 - 24) / 2;
    draw_time_state_card(pixels, stride, (UiRect){dialog.x + 54, dialog.y + 158, card_w, 96},
                         model->code_result_pending || model->code_result_failed ? ptc_ui_text(PTC_UI_T_BEFORE_GRANT) : ptc_ui_text(PTC_UI_T_ACTUAL_INCREASE),
                         model->code_result_pending || model->code_result_failed ? before_value :
                         (model->code_actual_add_available ? actual_value : ptc_ui_text(PTC_UI_T_UNAVAILABLE)),
                         model->code_result_failed ? UI_INK : (model->code_result_pending ? UI_INK : UI_SUCCESS));
    draw_time_state_card(pixels, stride, (UiRect){dialog.x + 54 + card_w + 24, dialog.y + 158, card_w, 96},
                         model->code_result_pending ? ptc_ui_text(PTC_UI_T_PREVIEW_AFTER_GRANT) : (model->code_result_failed ? ptc_ui_text(PTC_UI_T_LAST_REMAINING_READING) : ptc_ui_text(PTC_UI_T_REMAINING_AFTER_REDEMPTION)), after_value,
                         time_state_accent(model->code_result_pending ? model->code_preview_after_available :
                                           (can_confirm_balance && (model->unrestricted_today == 1 || model->remaining_available)),
                                           model->code_result_pending ? false : model->unrestricted_today == 1,
                                           model->code_result_pending ? model->code_preview_after_minutes : model->remaining_minutes));

    {
        UiRect status_strip = {dialog.x + 54, dialog.y + 268, dialog.width - 108, 60};
        uint32_t sbg = model->code_result_pending ? UI_WARNING_SOFT
            : (model->code_result_failed ? UI_DANGER_SOFT : UI_SUCCESS_SOFT);
        uint32_t sbd = model->code_result_pending ? UI_WARNING_BORDER
            : (model->code_result_failed ? UI_DANGER_BORDER : UI_SUCCESS_BORDER);
        uint32_t sfg = model->code_result_pending ? UI_WARNING_TEXT
            : (model->code_result_failed ? UI_DANGER : UI_SUCCESS);
        draw_control_surface(pixels, stride, status_strip, 12, sbg, sbd, false, false);
        const char *msg = model->code_result_pending
            ? ptc_ui_text(PTC_UI_T_CAN_BE_CLOSED_DURING_RESULT_CONFIRMATION_IT)
            : (model->code_result_failed
                ? ptc_ui_text(already_used ? PTC_UI_T_THIS_GRANT_CODE_HAS_ALREADY_BEEN_USED
                    : (model->error_code == PTC_ERR_PASSCODE_USED_TODAY ? PTC_UI_T_PASSCODE_ERR_USED_TODAY
                    : (model->error_code == PTC_ERR_PASSCODE_DISABLED ? PTC_UI_T_PASSCODE_ERR_DISABLED
                    : (model->error_code == PTC_ERR_PASSCODE_EXPIRED ? PTC_UI_T_PASSCODE_ERR_EXPIRED
                    : (model->error_code == PTC_ERR_PASSCODE_DAY_NOT_ALLOWED ? PTC_UI_T_PASSCODE_ERR_DAY_NOT_ALLOWED
                    : PTC_UI_T_NO_CODES_WERE_CONSUMED_THIS_TIME_USED)))))
                : (model->code_is_passcode
                    ? ptc_ui_text(PTC_UI_T_PASSCODE_REDEEM_SUCCESS_MSG)
                    : (model->code_actual_add_available && model->code_actual_add_minutes < model->code_grant_minutes
                        ? ptc_ui_text(PTC_UI_T_HAS_REACHED_THE_DAILY_LIMIT_AND_THE)
                        : (model->code_actual_add_available
                            ? ptc_ui_text(PTC_UI_T_THE_EXCHANGE_RESULT_HAS_BEEN_CONFIRMED_AND)
                            : ptc_ui_text(PTC_UI_T_SUCCESS_HAS_BEEN_CONFIRMED_GRANT_DETAILS_CANNOT)))));
        int width = status_strip.width - 24;
        int lines = count_wrapped_lines(msg, 16, width, 2);
        draw_wrapped_text_centered(pixels, stride, status_strip.x + status_strip.width / 2,
                                   status_strip.y + (lines > 1 ? 25 : 35), msg, 16, width, 20, 2, sfg);
    }

    if (!pending) {
        char age[80], completed[64], timestamp[96] = "";
        const int edge = dialog.x + dialog.width - 54;
        format_status_age(model, age, sizeof(age));
        if (!failed && model->code_completed_at > 0) {
            format_event_time(model->code_completed_at, true, completed, sizeof(completed));
            snprintf(timestamp, sizeof(timestamp), ptc_ui_text(PTC_UI_T_TIME_S), completed);
        }
        int time_width = measure_text(timestamp, 15);
        fit_text(fitted, sizeof(fitted), age, 15, ui_leading_width(dialog.width - 108, time_width, 16));
        draw_text(pixels, stride, dialog.x + 54, dialog.y + 363, fitted, 15, status_age_color(model));
        if (time_width > 0)
            draw_text(pixels, stride, edge - time_width, dialog.y + 363, timestamp, 15, UI_MUTED);
    }

    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay), ptc_ui_text(PTC_UI_T_B_RETURN_TO_CHILD_AREA),
                       UI_RAISED, UI_INK, true);
    draw_dialog_button(pixels, stride, ptc_ui_confirm_rect(model->overlay), model->code_result_pending ? ptc_ui_text(PTC_UI_T_A_CLOSE) : ptc_ui_text(PTC_UI_T_A_COMPLETE),
                       UI_ACCENT, UI_ON_ACCENT, false);
}

static void draw_auth_error_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    PtcUiModel shell_model = *model;
    char retry_label[64];
    char fitted[160];
    bool cooldown = model->auth_cooldown_seconds > 0;
    snprintf(shell_model.overlay_title, sizeof(shell_model.overlay_title), "%s",
             model->auth_error_title[0] ? model->auth_error_title : ptc_ui_text(PTC_UI_T_PIN_VERIFICATION_FAILED));
    const char *message = model->auth_error_message[0] ? model->auth_error_message
        : ptc_ui_text(PTC_UI_T_PIN_IS_INCORRECT_PLEASE_TRY_AGAIN);
    shell_model.overlay_body[0] = '\0';
    draw_dialog_shell(pixels, stride, &shell_model, &dialog, 820, 400);
    draw_wrapped_text(pixels, stride, dialog.x + 36, dialog.y + 88, message, 18,
                      dialog.width - 72, 23, 3, UI_INK);

    /* Top-right status badge */
    {
        const char *btxt = ptc_ui_text(cooldown ? PTC_UI_T_PIN_COOLDOWN_BADGE : PTC_UI_T_PIN_ERROR_BADGE);
        int bw = measure_text(btxt, 13) + 24;
        if (bw > 220) bw = 220;
        UiRect bpill = {dialog.x + dialog.width - 34 - bw, dialog.y + 26, bw, 28};
        fill_round_rect(pixels, stride, bpill, 14, UI_DANGER_SOFT);
        draw_rect_outline(pixels, stride, bpill, 14, 1, UI_DANGER_BORDER);
        fit_text(fitted, sizeof(fitted), btxt, 13, bpill.width - 14);
        draw_text_center(pixels, stride, bpill, fitted, 13, UI_DANGER);
    }

    UiRect alert_box = {dialog.x + 36, dialog.y + 148, dialog.width - 72, 114};
    draw_control_surface(pixels, stride, alert_box, 14, UI_DANGER_SOFT, UI_DANGER_BORDER, false, false);
    {
        UiRect cd_box = {alert_box.x + alert_box.width - 124, alert_box.y + 20, 106, 74};
        int text_w = ui_leading_width(alert_box.width - 36, cooldown ? cd_box.width : 0, 14);
        fit_text(fitted, sizeof(fitted),
                 cooldown ? ptc_ui_text(PTC_UI_T_TOO_MANY_ERRORS_YOU_CAN_TRY_AGAIN)
                          : ptc_ui_text(PTC_UI_T_ERROR_PIN_WILL_NOT_BE_RETAINED_INPUT),
                 17, text_w);
        draw_text_bold(pixels, stride, alert_box.x + 18, alert_box.y + 38, fitted, 17, UI_DANGER);
        draw_wrapped_text(pixels, stride, alert_box.x + 18, alert_box.y + 66,
                          ptc_ui_text(model->auth_error_parent_entry
                              ? PTC_UI_T_PARENT_PIN_SUPPORT_READ_ONLY
                              : PTC_UI_T_PLEASE_GO_TO_SUPPORT_AND_RECOVERY_TO),
                          14, text_w, 20, 2, UI_MUTED);
        if (cooldown) {
            char sec_text[32];
            snprintf(sec_text, sizeof(sec_text), ptc_ui_text(PTC_UI_T_PIN_COOLDOWN_SEC_FMT), model->auth_cooldown_seconds);
            draw_control_surface(pixels, stride, cd_box, 12, UI_DANGER_SOFT, UI_DANGER_BORDER, false, false);
            int size = 28;
            while (size > 14 && measure_text(sec_text, size) > cd_box.width - 16) --size;
            draw_button_label(pixels, stride, cd_box, sec_text, size, UI_DANGER);
        }
    }

    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PIN_SECURITY_RULE_LINE), 13, dialog.width - 72);
    draw_text_center(pixels, stride, (UiRect){dialog.x + 36, dialog.y + 276, dialog.width - 72, 24},
                     fitted, 13, UI_MUTED);

    if (cooldown) {
        snprintf(retry_label, sizeof(retry_label), ptc_ui_text(PTC_UI_T_WAIT_D_SECONDS), model->auth_cooldown_seconds);
    } else {
        snprintf(retry_label, sizeof(retry_label), "%s", ptc_ui_text(PTC_UI_T_A_RE_ENTER));
    }
    draw_candidate_button(pixels, stride, ptc_ui_cancel_rect(model->overlay),
                          ptc_ui_text(model->auth_error_parent_entry ? PTC_UI_T_B_BACK : PTC_UI_T_B_CANCEL),
                          UI_RAISED, UI_INK, model->overlay_selection == 0, false);
    UiRect guide = to_uirect(ptc_ui_auth_error_guide_rect());
    bool guide_focus = (model->overlay_selection == 1);
    draw_control_surface(pixels, stride, guide, 12, UI_WARNING_SOFT, UI_WARNING_BORDER, guide_focus, false);
    draw_button_label(pixels, stride, guide,
                      ptc_ui_text(model->auth_error_parent_entry ? PTC_UI_T_X_SUPPORT_RECOVERY : PTC_UI_T_X_SUPPORT_GUIDE),
                      18, UI_WARNING_TEXT);
    UiRect retry = to_uirect(ptc_ui_confirm_rect(model->overlay));
    bool retry_focus = (!cooldown && model->overlay_selection == 2);
    draw_control_surface(pixels, stride, retry, 12, UI_ACCENT, UI_ACCENT, retry_focus, cooldown);
    draw_button_label(pixels, stride, retry, retry_label, 18, cooldown ? UI_MUTED : UI_ON_ACCENT);
}

static void draw_grant_manager_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    char path[128];
    int index;
    PtcUiTextArg args[] = {PTC_UI_TEXT_STRING("name", ptc_ui_text(PTC_UI_T_GRANT_SETTINGS))};
    (void)ptc_ui_text_format(PTC_UI_T_OFFLINE_GRANTS_S, path, sizeof(path), args, 1);
    draw_subpage_shell(pixels, stride, model, ptc_ui_text(PTC_UI_T_GRANT_SETTINGS),
                       ptc_ui_text(PTC_UI_T_MANAGES_THE_DEVICE_INFORMATION_EXPORT_CONFIGURATION_AND),
                       ptc_ui_text(PTC_UI_T_B_BACK_TO_OFFLINE_GRANTS), path);

    for (index = 0; index < PTC_UI_GRANT_MANAGER_COUNT; ++index) {
        draw_action_card(
            pixels,
            stride,
            to_uirect(ptc_ui_grant_manager_card_rect(index)),
            &GRANT_MANAGER_ACTIONS[index],
            model->overlay_selection == index,
            PTC_UI_ACTION_AVAILABLE,
            0, (UiRect){0});
    }
}

static void draw_history_stat_card(
    uint32_t *pixels, uint32_t stride, UiRect rect,
    const char *label, const char *value, uint32_t accent)
{
    char fitted[128];
    draw_plan_card(pixels, stride, rect, false);
    fill_round_rect(pixels, stride, (UiRect){rect.x + 12, rect.y + 14, 4, rect.height - 28}, 2, accent);
    fit_text(fitted, sizeof(fitted), label, 12, rect.width - 36);
    draw_text(pixels, stride, rect.x + 24, rect.y + 23, fitted, 12, UI_MUTED);
    fit_text(fitted, sizeof(fitted), value, 17, rect.width - 36);
    draw_text_bold(pixels, stride, rect.x + 24, rect.y + 49, fitted, 17, accent);
}

static void draw_history_detail_kv_row(
    uint32_t *pixels, uint32_t stride, UiRect box, int y,
    const char *label, const char *value, uint32_t value_color, bool bold)
{
    char fitted[192];
    int lbl_w = measure_text(label, 14);
    int max_val_w = box.width - 36 - lbl_w - 20;
    if (max_val_w < 80) max_val_w = 80;
    draw_text(pixels, stride, box.x + 18, y, label, 14, UI_MUTED);
    fit_text(fitted, sizeof(fitted), value, 15, max_val_w);
    int vw = measure_text(fitted, 15);
    if (bold) draw_text_bold(pixels, stride, box.x + box.width - 18 - vw, y, fitted, 15, value_color);
    else draw_text(pixels, stride, box.x + box.width - 18 - vw, y, fitted, 15, value_color);
}

static void draw_history_detail_footer(
    uint32_t *pixels, uint32_t stride, bool can_prev, bool can_next)
{
    home_button(pixels, stride, ptc_ui_history_detail_prev_rect(),
                ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_PREV), false, false, !can_prev);
    home_button(pixels, stride, ptc_ui_history_detail_next_rect(),
                ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_NEXT), false, false, !can_next);
    home_button(pixels, stride, ptc_ui_history_detail_close_rect(),
                ptc_ui_text(PTC_UI_T_A_B_RETURN), true, true, false);
}

static void draw_redemption_detail_modal(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    int idx = model->redemption_detail_record_index;
    if (idx < 0 || idx >= model->redemption_history_count) return;
    const PtcRedemptionHistoryRecord *record = &model->redemption_history[idx];
    UiRect dialog = to_uirect(ptc_ui_history_detail_dialog_rect());
    char buf[192], fitted[192], date_str[24] = "--", time_str[48] = "--";
    int pos = 0, total = 0;

    {
        uint32_t dim = pack_rgb(0x000000);
        for (int y = 0; y < SCREEN_HEIGHT; ++y)
            for (int x = 0; x < SCREEN_WIDTH; ++x)
                blend_pixel(pixels, stride, x, y, dim, 140);
    }
    draw_card_shadow(pixels, stride, dialog, 18);
    fill_round_rect(pixels, stride, dialog, 18, UI_SURFACE);
    draw_rect_outline(pixels, stride, dialog, 18, 2, UI_BORDER);

    ptc_ui_redemption_detail_position(model, &pos, &total);
    snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_ENTRY_FMT), pos, total);
    int pos_w = measure_text(buf, 12) + 20;
    UiRect pos_pill = {dialog.x + dialog.width - 36 - pos_w, dialog.y + 28, pos_w, 26};
    fill_round_rect(pixels, stride, pos_pill, 13, UI_RAISED);
    draw_rect_outline(pixels, stride, pos_pill, 13, 1, UI_BORDER);
    draw_text_center(pixels, stride, pos_pill, buf, 12, UI_MUTED);

    const char *ver_txt = record->token_version == 3u
        ? ptc_ui_text(PTC_UI_T_PASSCODE_HISTORY_BADGE)
        : (record->token_version == 2u
            ? ptc_ui_text(PTC_UI_T_V2_SUCCESSFUL) : ptc_ui_text(PTC_UI_T_V1_SUCCESSFUL));
    int vw = measure_text(ver_txt, 12) + 20;
    UiRect vpill = {pos_pill.x - 10 - vw, dialog.y + 28, vw, 26};
    fill_round_rect(pixels, stride, vpill, 13, UI_SUCCESS_SOFT);
    draw_rect_outline(pixels, stride, vpill, 13, 1, UI_SUCCESS_BORDER);
    draw_text_center(pixels, stride, vpill, ver_txt, 12, UI_SUCCESS);

    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_TITLE_REDEMPTION),
             24, ui_leading_width(vpill.x - (dialog.x + 36), 0, 12));
    draw_text_bold(pixels, stride, dialog.x + 36, dialog.y + 49, fitted, 24, UI_INK);
    draw_line(pixels, stride, dialog.x + 36, dialog.y + 72, dialog.x + dialog.width - 36, dialog.y + 72, 1, UI_BORDER);

    UiRect card = {dialog.x + 36, dialog.y + 92, dialog.width - 72, 290};
    fill_round_rect(pixels, stride, card, 14, UI_PAGE);
    draw_rect_outline(pixels, stride, card, 14, 1, UI_BORDER);

    format_event_time(record->redeemed_at, true, time_str, sizeof(time_str));
    if (record->day_index > 0) (void)ptc_format_date(record->day_index, date_str);

    const char *type_desc = record->token_version == 3u
        ? ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_PASSCODE_SOURCE)
        : (record->token_version == 2u
            ? ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_ONETIME_V2)
            : ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_ONETIME_V1));
    if (record->token_version == 3u && (record->passcode_label[0] || record->passcode_id > 0)) {
        snprintf(buf, sizeof(buf), "%s  (%s #%u)", type_desc,
                 record->passcode_label[0] ? record->passcode_label : "-", (unsigned)record->passcode_id);
    } else {
        snprintf(buf, sizeof(buf), "%s", type_desc);
    }
    draw_history_detail_kv_row(pixels, stride, card, card.y + 40,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_CODE_TYPE), buf, UI_INK, true);
    draw_line(pixels, stride, card.x + 18, card.y + 62, card.x + card.width - 18, card.y + 62, 1, UI_BORDER);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 94,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_TIME), time_str, UI_INK, false);
    draw_line(pixels, stride, card.x + 18, card.y + 116, card.x + card.width - 18, card.y + 116, 1, UI_BORDER);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 148,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_DATE), date_str, UI_INK, false);
    draw_line(pixels, stride, card.x + 18, card.y + 170, card.x + card.width - 18, card.y + 170, 1, UI_BORDER);

    format_duration((int)record->grant_minutes, buf, sizeof(buf));
    draw_history_detail_kv_row(pixels, stride, card, card.y + 202,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_GRANT_AMOUNT), buf, UI_INK, true);
    draw_line(pixels, stride, card.x + 18, card.y + 224, card.x + card.width - 18, card.y + 224, 1, UI_BORDER);

    {
        char add_str[48], rem_str[64];
        format_duration((int)record->effective_add_minutes, add_str, sizeof(add_str));
        if (record->effective_add_minutes < record->grant_minutes) {
            snprintf(buf, sizeof(buf), "%s  (%s)", add_str, ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED));
        } else {
            snprintf(buf, sizeof(buf), "%s", add_str);
        }
        draw_history_detail_kv_row(pixels, stride, card, card.y + 256,
                                   ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_EFFECTIVE_ADD), buf,
                                   record->effective_add_minutes < record->grant_minutes ? UI_WARNING_TEXT : UI_SUCCESS, true);

        if (record->remaining_after_available) format_duration((int)record->remaining_after_minutes, rem_str, sizeof(rem_str));
        else snprintf(rem_str, sizeof(rem_str), "%s", ptc_ui_text(PTC_UI_T_TEMPORARILY_UNAVAILABLE_AFTER_REDEMPTION));
        draw_text(pixels, stride, dialog.x + 36, dialog.y + 398,
                  ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_REMAINING_AFTER), 13, UI_MUTED);
        fit_text(fitted, sizeof(fitted), rem_str, 14, dialog.width - 220);
        int rw = measure_text(fitted, 14);
        draw_text_bold(pixels, stride, dialog.x + dialog.width - 36 - rw, dialog.y + 398, fitted, 14, UI_ACCENT);
    }

    draw_history_detail_footer(pixels, stride, pos > 1, pos < total);
}

static void draw_redemption_history_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    char path[128];
    char buf[128];
    char fitted[160];
    int pages = ptc_ui_redemption_history_page_count(model);
    int first = model->redemption_history_page * 6;
    int visible = model->redemption_history_count - first;
    int row;
    unsigned today_count = 0, today_added = 0;
    char latest_time[48] = "--";
    if (visible > 6) visible = 6;
    if (visible < 0) visible = 0;

    for (int i = 0; i < model->redemption_history_count; ++i) {
        const PtcRedemptionHistoryRecord *r = &model->redemption_history[i];
        if (r->day_index == model->day_index) {
            ++today_count;
            today_added += r->effective_add_minutes;
        }
    }
    if (model->redemption_history_count > 0) {
        format_event_time(model->redemption_history[model->redemption_history_count - 1].redeemed_at,
                          true, latest_time, sizeof(latest_time));
    }

    PtcUiTextArg pargs[] = {PTC_UI_TEXT_STRING("name", ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_USAGE_RECORD))};
    (void)ptc_ui_text_format(PTC_UI_T_OFFLINE_GRANTS_S, path, sizeof(path), pargs, 1);
    draw_subpage_shell(pixels, stride, model, ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_USAGE_RECORD),
                       ptc_ui_text(PTC_UI_T_ONLY_DISPLAYS_THE_LAST_100_SUCCESSFULLY_REDEEMED),
                       ptc_ui_text(PTC_UI_T_B_BACK_TO_OFFLINE_GRANTS), path);

    /* Top 3 Summary Cards */
    {
        int sw = (1172 - 32) / 3;
        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_COUNT_FMT),
                 model->redemption_history_count, PTC_REDEMPTION_HISTORY_MAX_RECORDS);
        draw_history_stat_card(pixels, stride, (UiRect){54, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_TOTAL), buf, UI_ACCENT);
        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_TODAY_FMT), today_count, today_added);
        draw_history_stat_card(pixels, stride, (UiRect){54 + sw + 16, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_TODAY_REDEEM), buf, UI_SUCCESS);
        draw_history_stat_card(pixels, stride, (UiRect){54 + (sw + 16) * 2, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_LATEST), latest_time, UI_INK);
    }

    /* Page indicator strip */
    snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_NEWEST_FIRST_PAGE_D_D_D_ENTRIES),
             model->redemption_history_page + 1, pages, model->redemption_history_count);
    fit_text(fitted, sizeof(fitted), buf, 13, 1172);
    draw_text(pixels, stride, 54, 256, fitted, 13, UI_MUTED);

    if (!model->redemption_history_available) {
        draw_text_center(pixels, stride, (UiRect){54, 340, 1172, 44},
                         ptc_ui_text(PTC_UI_T_THE_USAGE_RECORD_CANNOT_BE_READ_TEMPORARILY),
                         19, UI_DANGER);
    } else if (model->redemption_history_count == 0) {
        draw_text_center(pixels, stride, (UiRect){54, 340, 1172, 44},
                         ptc_ui_text(PTC_UI_T_THERE_IS_NO_RECORD_OF_SUCCESSFUL_USE),
                         19, UI_MUTED);
    } else {
        for (row = 0; row < visible; ++row) {
            int source = model->redemption_history_count - 1 - first - row;
            const PtcRedemptionHistoryRecord *record = &model->redemption_history[source];
            UiRect item = to_uirect(ptc_ui_redemption_row_rect(row));
            bool row_focused = (!model->redemption_detail_open &&
                                model->redemption_focus_zone == 0 &&
                                model->redemption_focus_index == row);
            char time_text[48];
            char allowance[160];
            char remaining[96];
            const char *ver_txt = record->token_version == 3u
                ? ptc_ui_text(PTC_UI_T_PASSCODE_HISTORY_BADGE)
                : (record->token_version == 2u
                    ? ptc_ui_text(PTC_UI_T_V2_SUCCESSFUL) : ptc_ui_text(PTC_UI_T_V1_SUCCESSFUL));
            format_event_time(record->redeemed_at, true, time_text, sizeof(time_text));
            if (record->remaining_after_available) {
                char value[48];
                format_duration((int)record->remaining_after_minutes, value, sizeof(value));
                snprintf(remaining, sizeof(remaining), ptc_ui_text(PTC_UI_T_AFTER_REDEMPTION_S), value);
            } else {
                snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_TEMPORARILY_UNAVAILABLE_AFTER_REDEMPTION));
            }
            if (record->token_version == 3u && record->passcode_label[0]) {
                char base[128];
                snprintf(base, sizeof(base), ptc_ui_text(PTC_UI_T_CODE_U_MIN_CREDITED_U_MIN_S),
                         (unsigned int)record->grant_minutes,
                         (unsigned int)record->effective_add_minutes,
                         record->effective_add_minutes < record->grant_minutes ? ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED) : "");
                snprintf(allowance, sizeof(allowance), "[%s] %s", record->passcode_label, base);
            } else {
                snprintf(allowance, sizeof(allowance), ptc_ui_text(PTC_UI_T_CODE_U_MIN_CREDITED_U_MIN_S),
                         (unsigned int)record->grant_minutes,
                         (unsigned int)record->effective_add_minutes,
                         record->effective_add_minutes < record->grant_minutes ? ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED) : "");
            }

            if (row_focused) {
                draw_control_surface(pixels, stride, item, 12, UI_ACCENT_SOFT, UI_ACCENT, true, false);
            } else {
                fill_round_rect(pixels, stride, item, 12, UI_SURFACE);
                draw_rect_outline(pixels, stride, item, 12, 1, UI_BORDER);
            }

            /* Left side: green dot + version badge + timestamp (all dynamically measured) */
            fill_round_rect(pixels, stride, (UiRect){item.x + 14, item.y + 21, 10, 10}, 5, UI_SUCCESS);
            int vw = measure_text(ver_txt, 12) + 18;
            if (vw > 120) vw = 120;
            UiRect vpill = {item.x + 34, item.y + 13, vw, 26};
            fill_round_rect(pixels, stride, vpill, 8, UI_SUCCESS_SOFT);
            draw_rect_outline(pixels, stride, vpill, 8, 1, UI_SUCCESS_BORDER);
            fit_text(fitted, sizeof(fitted), ver_txt, 12, vpill.width - 10);
            draw_text_center(pixels, stride, vpill, fitted, 12, UI_SUCCESS);

            int tx = vpill.x + vpill.width + 14;
            int tw = measure_text(time_text, 14);
            draw_text(pixels, stride, tx, item.y + 31, time_text, 14, UI_MUTED);

            /* Right side: chevron indicator + edge-to-edge right-aligned remaining + allowance */
            draw_text(pixels, stride, item.x + item.width - 20, item.y + 31, ">", 15,
                      row_focused ? UI_ACCENT : UI_MUTED);
            fit_text(fitted, sizeof(fitted), remaining, 14, 300);
            int rw = measure_text(fitted, 14);
            int rx = item.x + item.width - 34 - rw;
            draw_text(pixels, stride, rx, item.y + 31, fitted, 14,
                      record->remaining_after_available ? UI_INK : UI_MUTED);

            int ax = tx + tw + 20;
            int a_max = rx - ax - 18;
            if (a_max > 60) {
                fit_text(fitted, sizeof(fitted), allowance, 15, a_max);
                draw_text_bold(pixels, stride, ax, item.y + 31, fitted, 15, UI_ACCENT);
            }
        }
    }

    {
        bool footer_active = (!model->redemption_detail_open && model->redemption_focus_zone == 1);
        if (footer_active && model->redemption_focus_index == 0) {
            home_button(pixels, stride, ptc_ui_settings_page_back_rect(),
                        ptc_ui_text(PTC_UI_T_B_BACK_TO_OFFLINE_GRANTS), false, true, false);
        }
        home_button(pixels, stride, ptc_ui_redemption_history_prev_rect(),
                    ptc_ui_text(PTC_UI_T_L_LEFT_PREVIOUS_PAGE), false,
                    footer_active && model->redemption_focus_index == 1, model->redemption_history_page <= 0);
        home_button(pixels, stride, ptc_ui_redemption_history_next_rect(),
                    ptc_ui_text(PTC_UI_T_R_RIGHT_NEXT_PAGE), false,
                    footer_active && model->redemption_focus_index == 2, model->redemption_history_page + 1 >= pages);
        home_button(pixels, stride, ptc_ui_confirm_rect(model->overlay),
                    ptc_ui_text(PTC_UI_T_X_CLEAR_ALL), false,
                    footer_active && model->redemption_focus_index == 3, model->redemption_history_count == 0);
    }

    if (model->redemption_detail_open) {
        draw_redemption_detail_modal(pixels, stride, model);
    }
}

const char *activity_label(const char *action)
{
    if (!action) return ptc_ui_text(PTC_UI_T_ACTIVITY_RECORD);
    if (strcmp(action, "eye_care_rest_start") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_EYE_CARE_REST_START);
    if (strcmp(action, "eye_care_rest_end") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_EYE_CARE_REST_END);
    if (strcmp(action, "eye_care_skip") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_EYE_CARE_SKIP);
    if (strcmp(action, "eye_care_update") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_EYE_CARE_UPDATE);
    if (strcmp(action, "bedtime_start") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_START);
    if (strcmp(action, "bedtime_end") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_END);
    if (strcmp(action, "bedtime_skip") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_SKIP);
    if (strcmp(action, "bedtime_skip_cleared") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_SKIP_CLEARED);
    if (strcmp(action, "bedtime_disable") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_DISABLE);
    if (strcmp(action, "bedtime_update") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_UPDATE);
    if (strcmp(action, "bedtime_confirm") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_BEDTIME_CONFIRM);
    if (strcmp(action, "school_start") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_SCHOOL_START);
    if (strcmp(action, "school_end") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_SCHOOL_END);
    if (strcmp(action, "school_update") == 0) return ptc_ui_text(PTC_UI_T_SCHOOL_TITLE);
    if (strcmp(action, "school_skip") == 0) return ptc_ui_text(PTC_UI_T_SCHOOL_SKIP);
    if (strcmp(action, "school_skip_cleared") == 0) return ptc_ui_text(PTC_UI_T_SCHOOL_UNSKIP);
    if (strcmp(action, "dock_limit_start") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DOCK_LIMIT_START);
    if (strcmp(action, "dock_limit_end") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DOCK_LIMIT_END);
    if (strcmp(action, "dock_update") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DOCK_UPDATE);
    if (strcmp(action, "dock_waive") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DOCK_WAIVE);
    if (strcmp(action, "daily_limit_reached") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DAILY_LIMIT_REACHED);
    if (strcmp(action, "daily_limit_cleared") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_DAILY_LIMIT_CLEARED);
    if (strcmp(action, "emergency_disabled") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_EMERGENCY_DISABLED);
    if (strcmp(action, "control_resumed") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_CONTROL_RESUMED);
    if (strcmp(action, "install_restored") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_INSTALL_RESTORED);
    if (strcmp(action, "calendar_activate") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_CALENDAR_ACTIVATE);
    if (strcmp(action, "activity_cleared") == 0) return ptc_ui_text(PTC_UI_T_ACTIVITY_CLEARED);
    if (strcmp(action, "today_limit") == 0) return ptc_ui_text(PTC_UI_T_MODIFY_TODAY_S_TOTAL_QUOTA);
    if (strcmp(action, "today_add") == 0) return ptc_ui_text(PTC_UI_T_TEMPORARY_EXTRA_TIME_FOR_PARENTS);
    if (strcmp(action, "today_unlimited") == 0) return ptc_ui_text(PTC_UI_T_CHANGED_TO_UNLIMITED_TIME_TODAY);
    if (strcmp(action, "today_restore") == 0) return ptc_ui_text(PTC_UI_T_RESTORE_TODAY_S_PLAN);
    if (strcmp(action, "weekly_update") == 0) return ptc_ui_text(PTC_UI_T_MODIFY_WEEKLY_PLAN);
    if (strcmp(action, "holiday_update") == 0) return ptc_ui_text(PTC_UI_T_MODIFY_HOLIDAY_RULES);
    if (strcmp(action, "scheduled_update") == 0) return ptc_ui_text(PTC_UI_T_MODIFY_THE_QUOTA_ON_THE_SPECIFIED_DATE);
    if (strcmp(action, "autonomy_update") == 0) return ptc_ui_text(PTC_UI_T_MODIFY_AUTONOMOUS_BUFFERING);
    if (strcmp(action, "offline_grant") == 0) return ptc_ui_text(PTC_UI_T_REDEEM_EXTRA_TIME_CODE);
    if (strcmp(action, "passcode_redeem") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_REDEEM);
    if (strcmp(action, "passcode_create") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_CREATE);
    if (strcmp(action, "passcode_update") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_UPDATE);
    if (strcmp(action, "passcode_enable") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_ENABLE);
    if (strcmp(action, "passcode_disable") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_DISABLE);
    if (strcmp(action, "passcode_delete") == 0) return ptc_ui_text(PTC_UI_T_PASSCODE_ACTIVITY_DELETE);
    if (strcmp(action, "grant_local_issue") == 0) return ptc_ui_text(PTC_UI_T_GRANT_ACTIVITY_LOCAL_ISSUE);
    if (strcmp(action, "grant_device_update") == 0) return ptc_ui_text(PTC_UI_T_GRANT_ACTIVITY_DEVICE_UPDATE);
    if (strcmp(action, "grant_secret_update") == 0) return ptc_ui_text(PTC_UI_T_GRANT_ACTIVITY_SECRET_UPDATE);
    if (strcmp(action, "grant_url_update") == 0) return ptc_ui_text(PTC_UI_T_GRANT_ACTIVITY_URL_UPDATE);
    if (strcmp(action, "daily_buffer") == 0) return ptc_ui_text(PTC_UI_T_RECEIVE_INDEPENDENT_BUFFERING);
    if (strcmp(action, "protection") == 0) return ptc_ui_text(PTC_UI_T_PROTECTION_EVENT);
    return ptc_ui_text(PTC_UI_T_ACTIVITY_RECORD);
}

static void draw_activity_history_shell_and_tabs(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    char path[128];
    char fitted_path[128];
    const char *page_name = ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITY_RECORD);
    PtcUiTextArg pargs[] = {PTC_UI_TEXT_STRING("name", page_name)};
    fill_rect_packed(pixels, stride, (UiRect){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT}, pack_rgb(UI_BLENDED(page_bg)));
    ui_background_draw_frame(pixels, stride);
    draw_header(pixels, stride, page_name, ptc_ui_text(PTC_UI_T_USAGE_SUBTITLE));
    draw_time_status_bar(pixels, stride, model);

    (void)ptc_ui_text_format(PTC_UI_T_SECURITY_PREFS_S, path, sizeof(path), pargs, 1);
    home_button(pixels, stride, ptc_ui_advanced_back_rect(), ptc_ui_text(PTC_UI_T_B_BACK_TO_SETTINGS), false, false, false);
    fit_text(fitted_path, sizeof(fitted_path), path, 20, 500);
    draw_text(pixels, stride, 266, 146, fitted_path, 20, UI_MUTED);

    UiRect tab_track = {786, 116, 444, 46};
    fill_round_rect(pixels, stride, tab_track, 14, UI_SURFACE);
    draw_rect_outline(pixels, stride, tab_track, 14, 1, UI_BORDER);
    for (int t = 0; t < 2; ++t) {
        UiRect key = to_uirect(ptc_ui_activity_shoulder_rect(t));
        draw_shoulder_key_glyph(pixels, stride, key.x, key.y, key.width, key.height,
                                t == 0 ? "L" : "R", false);
    }
    for (int t = 0; t < 2; ++t) {
        UiRect tr = to_uirect(ptc_ui_activity_tab_rect(t));
        bool active = (model->activity_overlay_tab == t);
        bool focused = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS &&
                        model->activity_focus_index == t);
        const char *label = ptc_ui_text(t == 0 ? PTC_UI_T_USAGE_TAB_STATS : PTC_UI_T_USAGE_TAB_LOG);
        char fitted[64];
        fill_round_rect(pixels, stride, tr, 10, active ? UI_ACCENT : UI_SURFACE);
        if (focused) {
            draw_rect_outline(pixels, stride,
                              (UiRect){tr.x - 2, tr.y - 2, tr.width + 4, tr.height + 4},
                              12, 2, active ? UI_INK : UI_ACCENT);
        }
        fit_text(fitted, sizeof(fitted), label, 15, tr.width - 16);
        draw_text_center(pixels, stride, tr, fitted, 15, active ? UI_ON_ACCENT : UI_INK);
    }

    if (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER &&
        model->activity_focus_index == 0) {
        home_button(pixels, stride, ptc_ui_settings_page_back_rect(),
                    ptc_ui_text(PTC_UI_T_B_BACK_TO_SETTINGS), false, true, false);
    } else {
        draw_footer_button(pixels, stride, ptc_ui_settings_page_back_rect(),
                           ptc_ui_text(PTC_UI_T_B_BACK_TO_SETTINGS));
    }
    if (model->message[0]) {
        char fitted_msg[192];
        fit_text(fitted_msg, sizeof(fitted_msg), model->message, 14, 330);
        draw_text(pixels, stride, 640, 692, fitted_msg, 14, UI_WARNING_TEXT);
    }
}

static void draw_usage_stats_tab(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    int count = model->usage_history_range == 1 ? 30 : 7;
    int sel_offset = model->usage_history_selected_offset;
    if (sel_offset < 0) sel_offset = 0;
    if (sel_offset >= count) sel_offset = count - 1;
    uint32_t total_minutes = 0;
    int known_days = 0;
    uint32_t max_minutes = 60;
    char line[192];
    char fitted[192];
    char date_a[16] = "";
    char date_b[16] = "";
    char sel_date[16] = "";

    for (int i = 0; i < count; ++i) {
        if (model->usage_days[i].total_known) {
            total_minutes += model->usage_days[i].total_minutes;
            ++known_days;
            if (model->usage_days[i].total_minutes > max_minutes)
                max_minutes = model->usage_days[i].total_minutes;
        }
    }
    uint32_t avg_minutes = known_days > 0 ? (total_minutes + (uint32_t)known_days / 2u) / (uint32_t)known_days : 0;
    const uint16_t sel_day_idx = model->usage_days[sel_offset].day_index;
    const bool sel_known = model->usage_days[sel_offset].total_known;
    const bool sel_direct = model->usage_days[sel_offset].direct_source;
    const uint16_t sel_minutes = model->usage_days[sel_offset].total_minutes;

    /* 1. Top 3 Summary Cards (Y=172, H=64) */
    {
        int sw = (1172 - 32) / 3;
        if (known_days > 0) {
            snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_DAYS_KNOWN_FMT),
                     (unsigned)total_minutes, (unsigned)known_days, (unsigned)count);
        } else {
            snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_UNKNOWN));
        }
        draw_history_stat_card(pixels, stride, (UiRect){54, 172, sw, 64},
            ptc_ui_text(count == 30 ? PTC_UI_T_USAGE_STAT_TOTAL_30D : PTC_UI_T_USAGE_STAT_TOTAL_7D),
            line, UI_ACCENT);

        if (known_days > 0) {
            snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_MINUTES_FMT), (unsigned)avg_minutes);
        } else {
            snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_UNKNOWN));
        }
        draw_history_stat_card(pixels, stride, (UiRect){54 + sw + 16, 172, sw, 64},
            ptc_ui_text(PTC_UI_T_USAGE_STAT_AVERAGE), line, UI_SUCCESS);

        if (sel_known) {
            snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_MINUTES_FMT), (unsigned)sel_minutes);
        } else {
            snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_UNKNOWN));
        }
        draw_history_stat_card(pixels, stride, (UiRect){54 + (sw + 16) * 2, 172, sw, 64},
            ptc_ui_text(PTC_UI_T_USAGE_STAT_SELECTED), line, sel_known ? UI_INK : UI_MUTED);
    }

    /* 2. Daily Bar Chart Card (Y=248, H=172) */
    {
        UiRect card = {54, 248, 1172, 172};
        draw_plan_card(pixels, stride, card, false);

        if (model->usage_history_today > 0) {
            (void)ptc_format_date(model->usage_days[count - 1].day_index, date_a);
            (void)ptc_format_date(model->usage_days[0].day_index, date_b);
            snprintf(line, sizeof(line), "%s   %s - %s",
                     ptc_ui_text(PTC_UI_T_USAGE_DAILY_TITLE), date_a, date_b);
        } else {
            snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_DAILY_TITLE));
        }
        /* Right-to-left measured legend for daily bar chart */
        int legend_left = ptc_ui_usage_range_rect(0).x - 16;
        {
            static const PtcUiTextId bar_legend_ids[4] = {
                PTC_UI_T_USAGE_LEGEND_AVERAGE,
                PTC_UI_T_USAGE_LEGEND_ESTIMATE,
                PTC_UI_T_USAGE_LEGEND_DIRECT,
                PTC_UI_T_USAGE_LEGEND_SELECTED
            };
            int lx = legend_left;
            for (int k = 0; k < 4; ++k) {
                const char *lbl = ptc_ui_text(bar_legend_ids[k]);
                int lw = measure_text(lbl, 11);
                int tx = lx - lw;
                int sx = tx - 14;
                if (sx < card.x + 260) break;
                draw_text(pixels, stride, tx, card.y + 28, lbl, 11, UI_MUTED);
                if (k == 0) {
                    draw_line(pixels, stride, sx, card.y + 24, sx + 4, card.y + 24, 2, UI_SUCCESS);
                    draw_line(pixels, stride, sx + 6, card.y + 24, sx + 10, card.y + 24, 2, UI_SUCCESS);
                } else if (k == 1) {
                    fill_round_rect(pixels, stride, (UiRect){sx, card.y + 19, 10, 10}, 2, UI_WARNING);
                } else if (k == 2) {
                    fill_round_rect(pixels, stride, (UiRect){sx, card.y + 19, 10, 10}, 2, UI_ACCENT_SOFT);
                    draw_rect_outline(pixels, stride, (UiRect){sx, card.y + 19, 10, 10}, 2, 1, UI_ACCENT);
                } else {
                    fill_round_rect(pixels, stride, (UiRect){sx, card.y + 19, 10, 10}, 2, UI_ACCENT);
                }
                lx = sx - 14;
            }
            legend_left = lx;
        }
        {
            int title_max_w = legend_left - (card.x + 18) - 8;
            if (title_max_w < 140) title_max_w = 140;
            fit_text(fitted, sizeof(fitted), line, 15, title_max_w);
            draw_text_bold(pixels, stride, card.x + 18, card.y + 29, fitted, 15, UI_INK);
        }

        for (int r = 0; r < 2; ++r) {
            UiRect rr = to_uirect(ptc_ui_usage_range_rect(r));
            bool active = (model->usage_history_range == r);
            bool focused = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE &&
                            model->activity_focus_index == r);
            if (focused) {
                draw_rect_outline(pixels, stride,
                                  (UiRect){rr.x - 3, rr.y - 3, rr.width + 6, rr.height + 6},
                                  17, 2, active ? UI_INK : UI_ACCENT);
            }
            fill_round_rect(pixels, stride, rr, 14, active ? UI_ACCENT : UI_PAGE);
            draw_rect_outline(pixels, stride, rr, 14, 1, active ? UI_ACCENT : UI_BORDER);
            fit_text(fitted, sizeof(fitted),
                     ptc_ui_text(r == 0 ? PTC_UI_T_USAGE_RANGE_7D : PTC_UI_T_USAGE_RANGE_30D),
                     12, rr.width - 10);
            draw_text_center(pixels, stride, rr, fitted, 12, active ? UI_ON_ACCENT : UI_INK);
        }

        if (!model->usage_history_available) {
            draw_text_center(pixels, stride, (UiRect){card.x + 20, card.y + 62, card.width - 40, 80},
                             ptc_ui_text(PTC_UI_T_USAGE_NO_DATA), 16, UI_MUTED);
        } else {
            int baseline_y = 386;
            int max_bar_h = count == 7 ? 72 : 80;
            int bar_h[30] = {0};
            char label_txt[7][16];
            int label_y[7] = {0};
            int label_x0[7] = {0};
            int label_x1[7] = {0};
            int label_y0[7] = {0};
            int label_y1[7] = {0};

            for (int i = 0; i < count; ++i) {
                int off = count - 1 - i;
                bool known = model->usage_days[off].total_known;
                uint16_t mins = model->usage_days[off].total_minutes;
                UiRect slot = to_uirect(ptc_ui_usage_day_bar_rect(model->usage_history_range, i));
                if (known) {
                    int h = mins == 0 ? 4 : (int)((uint32_t)mins * (uint32_t)max_bar_h / max_minutes);
                    if (h < 4) h = 4;
                    if (h > max_bar_h) h = max_bar_h;
                    bar_h[i] = h;
                } else {
                    bar_h[i] = 4;
                }
                if (count == 7) {
                    if (known) {
                        char raw[16];
                        snprintf(raw, sizeof(raw), "%u", (unsigned)mins);
                        fit_text(label_txt[i], sizeof(label_txt[i]), raw, 12, slot.width - 4);
                        label_y[i] = baseline_y - bar_h[i] - 19;
                    } else {
                        snprintf(label_txt[i], sizeof(label_txt[i]), "-");
                        label_y[i] = baseline_y - 23;
                    }
                    int tw = measure_text(label_txt[i], 12);
                    int cx = slot.x + slot.width / 2;
                    label_x0[i] = cx - tw / 2 - 6;
                    label_x1[i] = cx + (tw + 1) / 2 + 6;
                    label_y0[i] = label_y[i] - 2;
                    label_y1[i] = label_y[i] + 18;
                }
            }

            /* Layer 1: Baseline */
            draw_line(pixels, stride, 76, baseline_y, 1204, baseline_y, 1, UI_BORDER);

            /* Layer 2: Daily average dashed reference line (breaks cleanly around 7-day bar-top labels) */
            if (known_days > 0 && avg_minutes > 0) {
                int avg_y = baseline_y - (int)((avg_minutes * (uint32_t)max_bar_h) / max_minutes);
                if (avg_y >= 298 && avg_y < baseline_y) {
                    for (int dx = 76; dx < 1204; dx += 12) {
                        int seg_end = dx + 6 < 1204 ? dx + 6 : 1204;
                        if (count == 7) {
                            int run_start = -1;
                            for (int px = dx; px <= seg_end; ++px) {
                                bool blocked = false;
                                for (int i = 0; i < 7; ++i) {
                                    if (avg_y >= label_y0[i] && avg_y <= label_y1[i] &&
                                        px >= label_x0[i] && px <= label_x1[i]) {
                                        blocked = true;
                                        break;
                                    }
                                }
                                if (!blocked) {
                                    if (run_start < 0) run_start = px;
                                } else if (run_start >= 0) {
                                    draw_line(pixels, stride, run_start, avg_y, px - 1, avg_y, 1, UI_SUCCESS);
                                    run_start = -1;
                                }
                            }
                            if (run_start >= 0) {
                                draw_line(pixels, stride, run_start, avg_y, seg_end, avg_y, 1, UI_SUCCESS);
                            }
                        } else {
                            draw_line(pixels, stride, dx, avg_y, seg_end, avg_y, 1, UI_SUCCESS);
                        }
                    }
                }
            }

            /* Layer 3: Selected slot highlight box and bars */
            for (int i = 0; i < count; ++i) {
                int off = count - 1 - i;
                bool is_sel = (off == sel_offset);
                bool known = model->usage_days[off].total_known;
                UiRect slot = to_uirect(ptc_ui_usage_day_bar_rect(model->usage_history_range, i));
                if (is_sel) {
                    bool chart_focused = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN);
                    fill_round_rect(pixels, stride, (UiRect){slot.x - 1, slot.y, slot.width + 2, slot.height},
                                    count == 7 ? 10 : 6, UI_ACCENT_SOFT);
                    draw_rect_outline(pixels, stride, (UiRect){slot.x - 1, slot.y, slot.width + 2, slot.height},
                                      count == 7 ? 10 : 6, chart_focused ? 2 : 1, UI_ACCENT);
                }
                int bar_w = count == 7 ? (slot.width - 28) : (slot.width - 6);
                if (bar_w < 8) bar_w = 8;
                int bar_x = slot.x + (slot.width - bar_w) / 2;
                if (known) {
                    uint32_t bar_col = is_sel ? UI_ACCENT
                        : (model->usage_days[off].direct_source ? UI_ACCENT_SOFT : UI_WARNING);
                    fill_round_rect(pixels, stride, (UiRect){bar_x, baseline_y - bar_h[i], bar_w, bar_h[i]},
                                    count == 7 ? 6 : 3, bar_col);
                    if (!is_sel && model->usage_days[off].direct_source) {
                        draw_rect_outline(pixels, stride, (UiRect){bar_x, baseline_y - bar_h[i], bar_w, bar_h[i]},
                                          count == 7 ? 6 : 3, 1, UI_ACCENT);
                    }
                } else {
                    fill_round_rect(pixels, stride, (UiRect){bar_x, baseline_y - 4, bar_w, 4}, 2, UI_BORDER);
                }
            }

            /* Layer 4: Foreground bar-top labels and X-axis date labels */
            for (int i = 0; i < count; ++i) {
                int off = count - 1 - i;
                bool is_sel = (off == sel_offset);
                bool known = model->usage_days[off].total_known;
                UiRect slot = to_uirect(ptc_ui_usage_day_bar_rect(model->usage_history_range, i));
                if (count == 7) {
                    uint32_t fg = known ? (is_sel ? UI_ACCENT : UI_INK) : UI_MUTED;
                    draw_text_center(pixels, stride, (UiRect){slot.x, label_y[i], slot.width, 16},
                                     label_txt[i], 12, fg);
                }
                if (count == 7 || i == 0 || i == count - 1 || i % 5 == 0) {
                    char dstr[16];
                    if (ptc_format_date(model->usage_days[off].day_index, dstr) && strlen(dstr) >= 10) {
                        const char *lbl = count == 7 ? dstr + 5 : dstr + 8;
                        draw_text_center(pixels, stride, (UiRect){slot.x - (count == 30 ? 4 : 0), baseline_y + 3,
                                         slot.width + (count == 30 ? 8 : 0), 17},
                                         lbl, count == 7 ? 12 : 10, is_sel ? UI_ACCENT : UI_MUTED);
                    }
                }
            }
        }
    }

    /* 3. Selected Day 24h Timeline Card (Y=432, H=208) */
    {
        UiRect card = {54, 432, 1172, 208};
        bool timeline_focused = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE &&
                                 model->usage_days[sel_offset].timeline_available);
        draw_plan_card(pixels, stride, card, timeline_focused);

        if (sel_day_idx > 0 && ptc_format_date(sel_day_idx, sel_date)) {
            uint8_t wd = ptc_weekday_from_day_index(sel_day_idx);
            if (sel_known) {
                snprintf(line, sizeof(line), "%s  %s  |  %u min",
                         sel_date, ptc_ui_weekday_label(wd), (unsigned)sel_minutes);
            } else {
                snprintf(line, sizeof(line), "%s  %s  |  %s",
                         sel_date, ptc_ui_weekday_label(wd), ptc_ui_text(PTC_UI_T_USAGE_UNKNOWN));
            }
        } else {
            snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_TIMELINE_TITLE));
        }

        int right_edge = card.x + card.width - 18;
        if (model->usage_days[sel_offset].timeline_available &&
            model->usage_days[sel_offset].unattributed_seconds >= 60u) {
            char tag[64];
            unsigned umin = model->usage_days[sel_offset].unattributed_seconds / 60u;
            snprintf(tag, sizeof(tag), ptc_ui_text(PTC_UI_T_USAGE_UNATTRIBUTED_FMT), umin);
            int tw = measure_text(tag, 12) + 18;
            if (tw > 210) tw = 210;
            UiRect pill = {right_edge - tw, card.y + 12, tw, 24};
            fill_round_rect(pixels, stride, pill, 12, UI_WARNING_SOFT);
            draw_rect_outline(pixels, stride, pill, 12, 1, UI_WARNING_BORDER);
            fit_text(fitted, sizeof(fitted), tag, 12, pill.width - 10);
            draw_text_center(pixels, stride, pill, fitted, 12, UI_WARNING_TEXT);
            right_edge = pill.x - 10;
        } else if (sel_known && !sel_direct) {
            const char *tag = ptc_ui_text(PTC_UI_T_USAGE_ESTIMATE_TAG);
            int tw = measure_text(tag, 12) + 18;
            if (tw > 160) tw = 160;
            UiRect pill = {right_edge - tw, card.y + 12, tw, 24};
            fill_round_rect(pixels, stride, pill, 12, UI_WARNING_SOFT);
            draw_rect_outline(pixels, stride, pill, 12, 1, UI_WARNING_BORDER);
            fit_text(fitted, sizeof(fitted), tag, 12, pill.width - 10);
            draw_text_center(pixels, stride, pill, fitted, 12, UI_WARNING_TEXT);
            right_edge = pill.x - 10;
        }
        int title_max = right_edge - (card.x + 18);
        if (title_max < 120) title_max = 120;
        fit_text(fitted, sizeof(fitted), line, 15, title_max);
        draw_text_bold(pixels, stride, card.x + 18, card.y + 29, fitted, 15, UI_INK);

        /* Right-to-left measured legend for 24h timeline slots */
        int sub_right = card.x + card.width - 18;
        {
            const char *night_lbl = ptc_ui_text(PTC_UI_T_USAGE_LEGEND_NIGHT);
            const char *day_lbl = ptc_ui_text(PTC_UI_T_USAGE_LEGEND_DAYTIME);
            int nw = measure_text(night_lbl, 11);
            int ntx = sub_right - nw;
            int nsx = ntx - 14;
            draw_text(pixels, stride, ntx, card.y + 52, night_lbl, 11, UI_MUTED);
            fill_round_rect(pixels, stride, (UiRect){nsx, card.y + 43, 10, 10}, 2, UI_NIGHT);
            int dw = measure_text(day_lbl, 11);
            int dtx = nsx - 14 - dw;
            int dsx = dtx - 14;
            draw_text(pixels, stride, dtx, card.y + 52, day_lbl, 11, UI_MUTED);
            fill_round_rect(pixels, stride, (UiRect){dsx, card.y + 43, 10, 10}, 2, UI_ACCENT);
            sub_right = dsx - 14;
        }
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_USAGE_TIMELINE_TITLE), 12,
                 sub_right - (card.x + 18));
        draw_text(pixels, stride, card.x + 18, card.y + 52, fitted, 12, UI_MUTED);

        PtcUiRect first_slot = ptc_ui_usage_timeline_slot_rect(0);
        PtcUiRect last_slot = ptc_ui_usage_timeline_slot_rect((int)PTC_USAGE_TIMELINE_SLOTS - 1);
        int start_x = first_slot.x;
        int actual_w = (last_slot.x + last_slot.w) - first_slot.x;
        int base_y = first_slot.y + first_slot.h;
        int max_h = first_slot.h;

        if (!model->usage_days[sel_offset].timeline_available) {
            fill_round_rect(pixels, stride, (UiRect){start_x, first_slot.y, actual_w, 82}, 10, UI_PAGE);
            draw_rect_outline(pixels, stride, (UiRect){start_x, first_slot.y, actual_w, 82}, 10, 1, UI_BORDER);
            draw_text_center(pixels, stride, (UiRect){start_x + 16, first_slot.y, actual_w - 32, 82},
                             ptc_ui_text(PTC_UI_T_USAGE_NO_TIMELINE), 15, UI_MUTED);
        } else {
            int sel_slot = model->usage_timeline_selected_slot;
            if (sel_slot < 0) sel_slot = 0;
            if (sel_slot >= (int)PTC_USAGE_TIMELINE_SLOTS) sel_slot = (int)PTC_USAGE_TIMELINE_SLOTS - 1;
            draw_line(pixels, stride, start_x, base_y, start_x + actual_w, base_y, 1, UI_BORDER);
            for (size_t s = 0; s < PTC_USAGE_TIMELINE_SLOTS; ++s) {
                uint16_t sec = model->usage_days[sel_offset].slot_seconds[s];
                UiRect sr = to_uirect(ptc_ui_usage_timeline_slot_rect((int)s));
                bool night = (s < 12u || s >= 44u);
                bool is_sel_slot = timeline_focused && ((int)s == sel_slot);
                fill_round_rect(pixels, stride, sr, 3,
                                night ? UI_NIGHT_SOFT : UI_PAGE);
                if (sec > 0) {
                    int h = (int)(((uint32_t)sec * (uint32_t)max_h) / PTC_USAGE_TIMELINE_SLOT_MAX_SECONDS);
                    if (h < 5) h = 5;
                    if (h > max_h) h = max_h;
                    fill_round_rect(pixels, stride, (UiRect){sr.x, base_y - h, sr.width, h}, 3,
                                    night ? UI_NIGHT : UI_ACCENT);
                }
                if (is_sel_slot) {
                    int cx = sr.x + sr.width / 2;
                    draw_rect_outline(pixels, stride, (UiRect){sr.x - 1, sr.y - 1, sr.width + 2, sr.height + 2},
                                      4, 2, night ? UI_NIGHT : UI_INK);
                    draw_line(pixels, stride, cx - 4, sr.y - 6, cx + 4, sr.y - 6, 2, night ? UI_NIGHT : UI_ACCENT);
                    draw_line(pixels, stride, cx - 2, sr.y - 4, cx + 2, sr.y - 4, 2, night ? UI_NIGHT : UI_ACCENT);
                }
            }
            for (int hr = 0; hr <= 24; hr += 3) {
                char tick[8];
                int tx = start_x + (hr * actual_w) / 24;
                int tw;
                snprintf(tick, sizeof(tick), "%02d:00", hr);
                tw = measure_text(tick, 11);
                if (hr == 0) draw_text(pixels, stride, tx, base_y + 16, tick, 11, UI_MUTED);
                else if (hr == 24) draw_text(pixels, stride, tx - tw, base_y + 16, tick, 11, UI_MUTED);
                else draw_text(pixels, stride, tx - tw / 2, base_y + 16, tick, 11, UI_MUTED);
            }

            if (timeline_focused) {
                unsigned sm = (unsigned)sel_slot * 30u;
                unsigned em = sm + 30u;
                bool night = (sel_slot < 12 || sel_slot >= 44);
                uint16_t sec = model->usage_days[sel_offset].slot_seconds[sel_slot];
                const char *period_lbl = ptc_ui_text(night ? PTC_UI_T_USAGE_SLOT_NIGHT : PTC_UI_T_USAGE_SLOT_DAYTIME);
                const char *hint = ptc_ui_text(PTC_UI_T_USAGE_TIMELINE_HINT);
                int hw = measure_text(hint, 12);
                int hx = card.x + card.width - 18 - hw;
                draw_text(pixels, stride, hx, card.y + 190, hint, 12, UI_MUTED);

                if (sec == 0u) {
                    snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_SLOT_IDLE_FMT),
                             sm / 60u, sm % 60u, em / 60u, em % 60u, period_lbl);
                } else if (sec < 60u) {
                    snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_SLOT_UNDER_MIN_FMT),
                             sm / 60u, sm % 60u, em / 60u, em % 60u, period_lbl, (unsigned)sec);
                } else {
                    unsigned amin = (sec + 30u) / 60u;
                    snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_USAGE_SLOT_ACTIVE_FMT),
                             sm / 60u, sm % 60u, em / 60u, em % 60u, period_lbl, amin, (unsigned)sec);
                }
                int max_info_w = hx - (card.x + 18) - 16;
                fit_text(fitted, sizeof(fitted), line, 13, max_info_w);
                int pill_w = measure_text(fitted, 13) + 20;
                if (pill_w > max_info_w) pill_w = max_info_w;
                UiRect info_pill = {card.x + 18, card.y + 174, pill_w, 24};
                fill_round_rect(pixels, stride, info_pill, 12, night ? UI_NIGHT_SOFT : UI_ACCENT_SOFT);
                draw_rect_outline(pixels, stride, info_pill, 12, 1, night ? UI_NIGHT_BORDER : UI_ACCENT);
                draw_text_center(pixels, stride, info_pill, fitted, 13, night ? UI_NIGHT : UI_ACCENT);
            } else {
                PtcUsageTimelineDay tday;
                PtcUsageTimelineSpan spans[8];
                size_t span_count;
                memset(&tday, 0, sizeof(tday));
                tday.day_index = sel_day_idx;
                memcpy(tday.slot_seconds, model->usage_days[sel_offset].slot_seconds, sizeof(tday.slot_seconds));
                span_count = ptc_usage_timeline_extract_spans(&tday, spans, 8u);
                if (span_count > 0) {
                    size_t used = (size_t)snprintf(line, sizeof(line), "%s", ptc_ui_text(PTC_UI_T_USAGE_SPANS_PREFIX));
                    for (size_t k = 0; k < span_count && used + 28u < sizeof(line); ++k) {
                        unsigned sm = spans[k].start_minute;
                        unsigned em = spans[k].end_minute;
                        unsigned amin = (spans[k].active_seconds + 30u) / 60u;
                        if (amin == 0 && spans[k].active_seconds > 0) amin = 1;
                        int n = snprintf(line + used, sizeof(line) - used, "%s%02u:%02u-%02u:%02u (%u m)",
                                         k == 0 ? "" : "  |  ",
                                         sm / 60u, sm % 60u, em / 60u, em % 60u, amin);
                        if (n < 0 || (size_t)n >= sizeof(line) - used) break;
                        used += (size_t)n;
                    }
                    fit_text(fitted, sizeof(fitted), line, 13, card.width - 36);
                    draw_text(pixels, stride, card.x + 18, card.y + 190, fitted, 13, UI_INK);
                } else {
                    draw_text(pixels, stride, card.x + 18, card.y + 190,
                              ptc_ui_text(PTC_UI_T_USAGE_NO_TIMELINE), 13, UI_MUTED);
                }
            }
        }
    }

    {
        bool footer_active = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER);
        home_button(pixels, stride, ptc_ui_settings_page_footer_rect(1),
                    ptc_ui_text(PTC_UI_T_USAGE_PREV_DAY), false,
                    footer_active && model->activity_focus_index == 1, sel_offset + 1 >= count);
        home_button(pixels, stride, ptc_ui_settings_page_footer_rect(2),
                    ptc_ui_text(PTC_UI_T_USAGE_NEXT_DAY), false,
                    footer_active && model->activity_focus_index == 2, sel_offset <= 0);
        home_button(pixels, stride, ptc_ui_settings_page_primary_rect(),
                    ptc_ui_text(count == 7 ? PTC_UI_T_USAGE_TOGGLE_30D : PTC_UI_T_USAGE_TOGGLE_7D),
                    false, footer_active && model->activity_focus_index == 3, false);
    }
}

static void draw_activity_detail_modal(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    int idx = model->activity_detail_record_index;
    if (idx < 0 || idx >= model->activity_history_count) return;
    const PtcActivityHistoryRecord *record = &model->activity_history[idx];
    UiRect dialog = to_uirect(ptc_ui_history_detail_dialog_rect());
    char buf[192], fitted[192], date_str[24] = "--", time_str[48] = "--";
    int pos = 0, total = 0;

    bool is_safety = ptc_ui_activity_matches_filter(record, 4);
    bool is_control = ptc_ui_activity_matches_filter(record, 1);
    bool is_buffer = (strcmp(record->action, "daily_buffer") == 0);
    bool is_grant = (strcmp(record->action, "offline_grant") == 0 ||
                     strcmp(record->action, "passcode_redeem") == 0 ||
                     strcmp(record->action, "today_add") == 0);
    bool is_resumed = (strcmp(record->action, "control_resumed") == 0);
    bool is_danger = (is_safety && !is_resumed) || strcmp(record->action, "daily_limit_reached") == 0;
    bool is_night = strncmp(record->action, "bedtime_", 8) == 0 || strncmp(record->action, "school_", 7) == 0;
    const char *badge_txt = ptc_ui_text(is_safety ? PTC_UI_T_HISTORY_BADGE_PROTECT
        : (is_control ? PTC_UI_T_HISTORY_BADGE_CONTROL
           : (is_buffer ? PTC_UI_T_HISTORY_BADGE_BUFFER
              : (is_grant ? PTC_UI_T_HISTORY_BADGE_GRANT : PTC_UI_T_HISTORY_BADGE_RULE))));
    uint32_t b_bg = is_danger ? UI_DANGER_SOFT : ((is_grant || is_buffer || is_resumed) ? UI_SUCCESS_SOFT : (is_night ? UI_NIGHT_SOFT : (is_control ? UI_WARNING_SOFT : UI_ACCENT_SOFT)));
    uint32_t b_bd = is_danger ? UI_DANGER_BORDER : ((is_grant || is_buffer || is_resumed) ? UI_SUCCESS_BORDER : (is_night ? UI_NIGHT_BORDER : (is_control ? UI_WARNING_BORDER : UI_ACCENT)));
    uint32_t b_fg = is_danger ? UI_DANGER : ((is_grant || is_buffer || is_resumed) ? UI_SUCCESS : (is_night ? UI_NIGHT : (is_control ? UI_WARNING_TEXT : UI_ACCENT)));

    {
        uint32_t dim = pack_rgb(0x000000);
        for (int y = 0; y < SCREEN_HEIGHT; ++y)
            for (int x = 0; x < SCREEN_WIDTH; ++x)
                blend_pixel(pixels, stride, x, y, dim, 140);
    }
    draw_card_shadow(pixels, stride, dialog, 18);
    fill_round_rect(pixels, stride, dialog, 18, UI_SURFACE);
    draw_rect_outline(pixels, stride, dialog, 18, 2, UI_BORDER);

    ptc_ui_activity_detail_position(model, &pos, &total);
    snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_ENTRY_FMT), pos, total);
    int pos_w = measure_text(buf, 12) + 20;
    UiRect pos_pill = {dialog.x + dialog.width - 36 - pos_w, dialog.y + 28, pos_w, 26};
    fill_round_rect(pixels, stride, pos_pill, 13, UI_RAISED);
    draw_rect_outline(pixels, stride, pos_pill, 13, 1, UI_BORDER);
    draw_text_center(pixels, stride, pos_pill, buf, 12, UI_MUTED);

    int bw = measure_text(badge_txt, 12) + 20;
    UiRect bpill = {pos_pill.x - 10 - bw, dialog.y + 28, bw, 26};
    fill_round_rect(pixels, stride, bpill, 13, b_bg);
    draw_rect_outline(pixels, stride, bpill, 13, 1, b_bd);
    draw_text_center(pixels, stride, bpill, badge_txt, 12, b_fg);

    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_TITLE_ACTIVITY),
             24, ui_leading_width(bpill.x - (dialog.x + 36), 0, 12));
    draw_text_bold(pixels, stride, dialog.x + 36, dialog.y + 49, fitted, 24, UI_INK);
    draw_line(pixels, stride, dialog.x + 36, dialog.y + 72, dialog.x + dialog.width - 36, dialog.y + 72, 1, UI_BORDER);

    /* Action name headline strip */
    UiRect head = {dialog.x + 36, dialog.y + 88, dialog.width - 72, 54};
    fill_round_rect(pixels, stride, head, 12, b_bg);
    draw_rect_outline(pixels, stride, head, 12, 1, b_bd);
    fit_text(fitted, sizeof(fitted), activity_label(record->action), 20, head.width - 36);
    draw_text_bold(pixels, stride, head.x + 18, head.y + 34, fitted, 20, b_fg);

    UiRect card = {dialog.x + 36, dialog.y + 156, dialog.width - 72, 232};
    fill_round_rect(pixels, stride, card, 14, UI_PAGE);
    draw_rect_outline(pixels, stride, card, 14, 1, UI_BORDER);

    format_event_time(record->occurred_at, true, time_str, sizeof(time_str));
    if (record->day_index > 0) (void)ptc_format_date(record->day_index, date_str);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 34,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_TIME), time_str, UI_INK, false);
    draw_line(pixels, stride, card.x + 18, card.y + 52, card.x + card.width - 18, card.y + 52, 1, UI_BORDER);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 80,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_DATE), date_str, UI_INK, false);
    draw_line(pixels, stride, card.x + 18, card.y + 98, card.x + card.width - 18, card.y + 98, 1, UI_BORDER);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 126,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_ACTION_CODE), record->action, UI_MUTED, false);
    draw_line(pixels, stride, card.x + 18, card.y + 144, card.x + card.width - 18, card.y + 144, 1, UI_BORDER);

    if (record->minutes > 0 || record->effective_minutes > 0) {
        if ((is_grant || is_buffer) && record->minutes != record->effective_minutes) {
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_MINUTES_FMT),
                     (unsigned)record->minutes, (unsigned)record->effective_minutes);
        } else {
            unsigned shown = record->effective_minutes > 0 ? (unsigned)record->effective_minutes : (unsigned)record->minutes;
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_HISTORY_SINGLE_MINUTES_FMT), shown);
        }
    } else {
        snprintf(buf, sizeof(buf), "%s", ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_NO_MINUTES));
    }
    draw_history_detail_kv_row(pixels, stride, card, card.y + 172,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_MINUTES), buf,
                               (record->minutes > 0 || record->effective_minutes > 0) ? (is_danger ? UI_DANGER : UI_ACCENT) : UI_MUTED,
                               record->minutes > 0 || record->effective_minutes > 0);
    draw_line(pixels, stride, card.x + 18, card.y + 190, card.x + card.width - 18, card.y + 190, 1, UI_BORDER);

    draw_history_detail_kv_row(pixels, stride, card, card.y + 218,
                               ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_LABEL),
                               record->label[0] ? record->label : ptc_ui_text(PTC_UI_T_HISTORY_DETAIL_NO_LABEL),
                               record->label[0] ? UI_INK : UI_MUTED, false);

    draw_history_detail_footer(pixels, stride, pos > 1, pos < total);
}

static void draw_activity_history_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    draw_activity_history_shell_and_tabs(pixels, stride, model);
    if (model->activity_overlay_tab == 0) {
        draw_usage_stats_tab(pixels, stride, model);
        return;
    }

    static const PtcUiTextId FILTER_LABELS[PTC_UI_ACTIVITY_FILTER_COUNT] = {
        PTC_UI_T_HISTORY_FILTER_ALL,
        PTC_UI_T_HISTORY_FILTER_CONTROL,
        PTC_UI_T_HISTORY_FILTER_GRANT,
        PTC_UI_T_HISTORY_FILTER_RULES,
        PTC_UI_T_HISTORY_FILTER_PROTECT
    };
    int filter = (model->activity_history_filter >= 0 && model->activity_history_filter < PTC_UI_ACTIVITY_FILTER_COUNT)
        ? model->activity_history_filter : 0;
    int filtered_total = ptc_ui_activity_filtered_count(model);
    int pages = ptc_ui_activity_history_page_count(model);
    int page = model->activity_history_page;
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
    int first = page * 8;
    char line[192];
    char fitted[192];

    unsigned grant_count = 0, grant_mins = 0, control_count = 0, protect_count = 0;
    for (int i = 0; i < model->activity_history_count; ++i) {
        const PtcActivityHistoryRecord *r = &model->activity_history[i];
        if (ptc_ui_activity_matches_filter(r, 2)) {
            ++grant_count;
            grant_mins += r->effective_minutes;
        } else if (ptc_ui_activity_matches_filter(r, 1)) {
            ++control_count;
        } else if (ptc_ui_activity_matches_filter(r, 4)) {
            ++protect_count;
        }
    }

    /* Top 3 Summary Cards */
    {
        int sw = (1172 - 32) / 3;
        snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_HISTORY_COUNT_FMT),
                 model->activity_history_count, PTC_ACTIVITY_HISTORY_MAX_RECORDS);
        draw_history_stat_card(pixels, stride, (UiRect){54, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_TOTAL), line, UI_ACCENT);
        snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_HISTORY_TODAY_FMT), grant_count, grant_mins);
        draw_history_stat_card(pixels, stride, (UiRect){54 + sw + 16, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_TODAY_GRANT), line, UI_SUCCESS);
        snprintf(line, sizeof(line), ptc_ui_text(PTC_UI_T_HISTORY_RULES_FMT), control_count, protect_count);
        draw_history_stat_card(pixels, stride, (UiRect){54 + (sw + 16) * 2, 172, sw, 64},
                               ptc_ui_text(PTC_UI_T_HISTORY_STAT_RULES_PROTECT), line,
                               protect_count > 0 ? UI_DANGER : UI_INK);
    }

    /* Category Filter Pills + Right-aligned Page & Filter Hint */
    for (int f = 0; f < PTC_UI_ACTIVITY_FILTER_COUNT; ++f) {
        UiRect fr = to_uirect(ptc_ui_activity_filter_rect(f));
        bool active = (f == filter);
        bool focused = (model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FILTER &&
                        model->activity_focus_index == f);
        if (focused) {
            draw_rect_outline(pixels, stride,
                              (UiRect){fr.x - 3, fr.y - 3, fr.width + 6, fr.height + 6},
                              20, 2, active ? UI_INK : UI_ACCENT);
        }
        fill_round_rect(pixels, stride, fr, 17, active ? UI_ACCENT : UI_SURFACE);
        draw_rect_outline(pixels, stride, fr, 17, 1, active ? UI_ACCENT : UI_BORDER);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(FILTER_LABELS[f]), 13, fr.width - 14);
        draw_text_center(pixels, stride, fr, fitted, 13, active ? UI_ON_ACCENT : UI_INK);
    }
    snprintf(line, sizeof(line), "%s  |  ", ptc_ui_text(PTC_UI_T_USAGE_LOG_HINT));
    size_t pref_len = strlen(line);
    snprintf(line + pref_len, sizeof(line) - pref_len,
             ptc_ui_text(PTC_UI_T_NEWEST_FIRST_PAGE_D_D_D_ENTRIES_2),
             page + 1, pages, filtered_total);
    fit_text(fitted, sizeof(fitted), line, 13, 498);
    draw_text(pixels, stride, 1218 - measure_text(fitted, 13), 268, fitted, 13, UI_MUTED);

    if (!model->activity_history_available) {
        draw_text_center(pixels, stride, (UiRect){54, 360, 1172, 44},
            ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITY_LOGGING_IS_TEMPORARILY_UNAVAILABLE_CONTROL), 19, UI_DANGER);
    } else if (model->activity_history_count == 0) {
        draw_text_center(pixels, stride, (UiRect){54, 360, 1172, 44},
            ptc_ui_text(PTC_UI_T_THERE_IS_NO_RECORD_OF_FAMILY_ACTIVITIES), 19, UI_MUTED);
    } else if (filtered_total == 0) {
        draw_text_center(pixels, stride, (UiRect){54, 360, 1172, 44},
            ptc_ui_text(PTC_UI_T_HISTORY_FILTER_EMPTY), 18, UI_MUTED);
    } else {
        int matched = 0;
        int drawn = 0;
        for (int i = model->activity_history_count - 1; i >= 0 && drawn < 8; --i) {
            const PtcActivityHistoryRecord *record = &model->activity_history[i];
            if (!ptc_ui_activity_matches_filter(record, filter)) continue;
            if (matched++ < first) continue;

            UiRect item = to_uirect(ptc_ui_activity_row_rect(drawn));
            bool row_focused = (!model->activity_detail_open &&
                                model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST &&
                                model->activity_focus_index == drawn);
            char time_text[48];
            char mins_text[80];
            bool is_safety = ptc_ui_activity_matches_filter(record, 4);
            bool is_control = ptc_ui_activity_matches_filter(record, 1);
            bool is_buffer = (strcmp(record->action, "daily_buffer") == 0);
            bool is_grant = (strcmp(record->action, "offline_grant") == 0 ||
                             strcmp(record->action, "passcode_redeem") == 0 ||
                             strcmp(record->action, "today_add") == 0);
            bool is_resumed = (strcmp(record->action, "control_resumed") == 0);
            bool is_danger_row = (is_safety && !is_resumed) || strcmp(record->action, "daily_limit_reached") == 0;
            bool is_night_row = strncmp(record->action, "bedtime_", 8) == 0 ||
                                strncmp(record->action, "school_", 7) == 0;
            bool is_restore_row = is_resumed ||
                                  strcmp(record->action, "eye_care_rest_end") == 0 ||
                                  strcmp(record->action, "eye_care_skip") == 0 ||
                                  strcmp(record->action, "dock_limit_end") == 0 ||
                                  strcmp(record->action, "dock_waive") == 0 ||
                                  strcmp(record->action, "daily_limit_cleared") == 0 ||
                                  strcmp(record->action, "today_restore") == 0;
            const char *badge_txt = ptc_ui_text(is_safety ? PTC_UI_T_HISTORY_BADGE_PROTECT
                : (is_control ? PTC_UI_T_HISTORY_BADGE_CONTROL
                   : (is_buffer ? PTC_UI_T_HISTORY_BADGE_BUFFER
                      : (is_grant ? PTC_UI_T_HISTORY_BADGE_GRANT : PTC_UI_T_HISTORY_BADGE_RULE))));
            uint32_t b_bg = is_danger_row ? UI_DANGER_SOFT
                : ((is_grant || is_buffer || is_restore_row) ? UI_SUCCESS_SOFT
                   : (is_night_row ? UI_NIGHT_SOFT
                      : (is_control ? UI_WARNING_SOFT : UI_ACCENT_SOFT)));
            uint32_t b_bd = is_danger_row ? UI_DANGER_BORDER
                : ((is_grant || is_buffer || is_restore_row) ? UI_SUCCESS_BORDER
                   : (is_night_row ? UI_NIGHT_BORDER
                      : (is_control ? UI_WARNING_BORDER : UI_ACCENT)));
            uint32_t b_fg = is_danger_row ? UI_DANGER
                : ((is_grant || is_buffer || is_restore_row) ? UI_SUCCESS
                   : (is_night_row ? UI_NIGHT
                      : (is_control ? UI_WARNING_TEXT : UI_ACCENT)));

            if (row_focused) {
                draw_control_surface(pixels, stride, item, 10, UI_ACCENT_SOFT, UI_ACCENT, true, false);
            } else {
                fill_round_rect(pixels, stride, item, 10, UI_SURFACE);
                draw_rect_outline(pixels, stride, item, 10, 1, UI_BORDER);
            }

            int bw = measure_text(badge_txt, 12) + 16;
            if (bw > 92) bw = 92;
            UiRect bpill = {item.x + 12, item.y + 8, bw, 24};
            fill_round_rect(pixels, stride, bpill, 7, b_bg);
            draw_rect_outline(pixels, stride, bpill, 7, 1, b_bd);
            fit_text(fitted, sizeof(fitted), badge_txt, 12, bpill.width - 8);
            draw_text_center(pixels, stride, bpill, fitted, 12, b_fg);

            /* Edge-to-edge dynamic right alignment: chevron + timestamp + optional minutes */
            draw_text(pixels, stride, item.x + item.width - 18, item.y + 25, ">", 13,
                      row_focused ? UI_ACCENT : UI_MUTED);
            format_event_time(record->occurred_at, true, time_text, sizeof(time_text));
            int tw = measure_text(time_text, 13);
            int tx = item.x + item.width - 32 - tw;
            draw_text(pixels, stride, tx, item.y + 25, time_text, 13, UI_MUTED);

            int mx = tx;
            if (record->minutes > 0 || record->effective_minutes > 0) {
                if ((is_grant || is_buffer) && record->minutes != record->effective_minutes) {
                    snprintf(mins_text, sizeof(mins_text), ptc_ui_text(PTC_UI_T_HISTORY_MINUTES_FMT),
                             (unsigned int)record->minutes, (unsigned int)record->effective_minutes);
                } else {
                    unsigned int shown_mins = record->effective_minutes > 0
                        ? (unsigned int)record->effective_minutes : (unsigned int)record->minutes;
                    snprintf(mins_text, sizeof(mins_text), ptc_ui_text(PTC_UI_T_HISTORY_SINGLE_MINUTES_FMT),
                             shown_mins);
                }
                fit_text(fitted, sizeof(fitted), mins_text, 13, 280);
                int mw = measure_text(fitted, 13);
                mx = tx - 20 - mw;
                draw_text(pixels, stride, mx, item.y + 25, fitted, 13, is_danger_row ? UI_DANGER : UI_ACCENT);
            }

            int lx = bpill.x + bpill.width + 14;
            int lmax = mx - lx - 16;
            if (lmax > 60) {
                char row_title[160];
                if (record->label[0] != '\0') {
                    snprintf(row_title, sizeof(row_title), "%s - %s",
                             activity_label(record->action), record->label);
                } else {
                    snprintf(row_title, sizeof(row_title), "%s",
                             activity_label(record->action));
                }
                fit_text(fitted, sizeof(fitted), row_title, 15, lmax);
                draw_text_bold(pixels, stride, lx, item.y + 26, fitted, 15, is_danger_row ? UI_DANGER : UI_INK);
            }
            ++drawn;
        }
    }

    {
        bool footer_active = (!model->activity_detail_open &&
                              model->activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER);
        home_button(pixels, stride, ptc_ui_settings_page_footer_rect(1),
                    ptc_ui_text(PTC_UI_T_L_LEFT_PREVIOUS_PAGE), false,
                    footer_active && model->activity_focus_index == 1, page <= 0);
        home_button(pixels, stride, ptc_ui_settings_page_footer_rect(2),
                    ptc_ui_text(PTC_UI_T_R_RIGHT_NEXT_PAGE), false,
                    footer_active && model->activity_focus_index == 2, page + 1 >= pages);
        home_button(pixels, stride, ptc_ui_settings_page_primary_rect(),
                    ptc_ui_text(PTC_UI_T_X_CLEAR_ALL), false,
                    footer_active && model->activity_focus_index == 3, model->activity_history_count == 0);
    }

    if (model->activity_detail_open) {
        draw_activity_detail_modal(pixels, stride, model);
    }
}

/* Pure CPU vector illustrations for the 3-in-1 Grant & Pairing main page (Option B). */
static void draw_grant_mode_illustration(uint32_t *pixels, uint32_t stride, UiRect box, int mode, bool active)
{
    uint32_t frame = active ? UI_ACCENT : UI_CONTROL;
    uint32_t tint = active ? UI_ACCENT_SOFT : UI_PAGE;
    uint32_t ink = active ? UI_ACCENT : UI_MUTED;
    fill_round_rect(pixels, stride, box, 10, tint);
    draw_rect_outline(pixels, stride, box, 10, 1, active ? UI_ACCENT : UI_BORDER);
    if (mode == 0) {
        /* Switch QR -> Phone scan illustration */
        UiRect sw = {box.x + 6, box.y + 16, 28, 20};
        UiRect ph = {box.x + 48, box.y + 8, 18, 36};
        fill_round_rect(pixels, stride, sw, 4, UI_SURFACE);
        draw_rect_outline(pixels, stride, sw, 4, 2, frame);
        fill_rect(pixels, stride, (UiRect){sw.x + 9, sw.y + 5, 10, 10}, ink);
        draw_transition_arrow(pixels, stride, box.x + 41, box.y + 26, ink);
        fill_round_rect(pixels, stride, ph, 4, UI_SURFACE);
        draw_rect_outline(pixels, stride, ph, 4, 2, frame);
        fill_rect(pixels, stride, (UiRect){ph.x + 4, ph.y + 7, 10, 14}, tint);
    } else if (mode == 1) {
        /* SD Card / JSON -> Laptop offline file illustration */
        UiRect sd = {box.x + 8, box.y + 13, 18, 24};
        UiRect pc = {box.x + 37, box.y + 12, 27, 20};
        fill_round_rect(pixels, stride, sd, 4, UI_SURFACE);
        draw_rect_outline(pixels, stride, sd, 4, 2, frame);
        draw_line(pixels, stride, sd.x + 4, sd.y + 8, sd.x + 13, sd.y + 8, 2, ink);
        draw_line(pixels, stride, sd.x + 4, sd.y + 14, sd.x + 13, sd.y + 14, 2, ink);
        fill_round_rect(pixels, stride, pc, 4, UI_SURFACE);
        draw_rect_outline(pixels, stride, pc, 4, 2, frame);
        fill_round_rect(pixels, stride, (UiRect){pc.x - 3, pc.y + pc.height + 2, pc.width + 6, 4}, 2, frame);
    } else {
        /* Switch handheld console + 8-digit voucher card */
        UiRect sw = {box.x + 8, box.y + 12, 58, 30};
        fill_round_rect(pixels, stride, (UiRect){sw.x, sw.y, 10, sw.height}, 5, UI_ACCENT);
        fill_round_rect(pixels, stride, (UiRect){sw.x + sw.width - 10, sw.y, 10, sw.height}, 5, UI_CORAL);
        fill_round_rect(pixels, stride, (UiRect){sw.x + 10, sw.y, sw.width - 20, sw.height}, 3, UI_SURFACE);
        draw_rect_outline(pixels, stride, (UiRect){sw.x + 10, sw.y, sw.width - 20, sw.height}, 3, 2, frame);
        draw_line(pixels, stride, sw.x + 17, sw.y + 12, sw.x + 41, sw.y + 12, 2, ink);
        draw_line(pixels, stride, sw.x + 17, sw.y + 19, sw.x + 33, sw.y + 19, 2, ink);
    }
}

static void draw_grant_hub_step_badge(uint32_t *pixels, uint32_t stride, UiRect badge, int number)
{
    char label[8];
    fill_round_rect(pixels, stride, badge, badge.width / 2, UI_ACCENT);
    snprintf(label, sizeof(label), "%d", number);
    draw_text_center(pixels, stride, badge, label, 14, UI_ON_ACCENT);
}

void draw_grant_main_page(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    static const PtcUiTextId MODE_TITLES[3] = {
        PTC_UI_T_GRANT_HUB_MODE_PHONE,
        PTC_UI_T_GRANT_HUB_MODE_PC,
        PTC_UI_T_GRANT_HUB_MODE_LOCAL
    };
    static const PtcUiTextId MODE_TAGS[3] = {
        PTC_UI_T_GRANT_HUB_MODE_PHONE_TAG,
        PTC_UI_T_GRANT_HUB_MODE_PC_TAG,
        PTC_UI_T_GRANT_HUB_MODE_LOCAL_TAG
    };
    static const PtcUiTextId MODE_DESCS[3] = {
        PTC_UI_T_GRANT_HUB_MODE_PHONE_DESC,
        PTC_UI_T_GRANT_HUB_MODE_PC_DESC,
        PTC_UI_T_GRANT_HUB_MODE_LOCAL_DESC
    };
    int active_mode = ptc_ui_grant_hub_active_mode(model);
    bool is_recurring = (active_mode == 3);
    bool nav_active = (!model->parent_footer_focused && !model->header_language_focused);
    int64_t now = ptc_ui_render_now();
    char fitted[192], buf[192];
    unsigned enabled_passcodes = 0;

    for (size_t i = 0; i < model->passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
        if (model->passcodes.items[i].enabled) ++enabled_passcodes;
    }

    /* ================= Top Segmented Bar: One-Time Codes vs Recurring Codes ================= */
    {
        UiRect track = {54, 172, 1172, 42};
        fill_round_rect(pixels, stride, track, 12, UI_SURFACE);
        draw_rect_outline(pixels, stride, track, 12, 1, UI_BORDER);
        for (int k = 0; k < 2; ++k) {
            UiRect key = to_uirect(ptc_ui_grant_type_shoulder_key_rect(k));
            draw_shoulder_key_glyph(pixels, stride, key.x, key.y, key.width, key.height,
                                    k ? "ZR" : "ZL", false);
        }
        for (int t = 0; t < 2; ++t) {
            UiRect seg = to_uirect(ptc_ui_grant_type_tab_rect(t));
            bool active = (t == 1) ? is_recurring : !is_recurring;
            bool focused = nav_active && model->selected_index == (t == 1 ? 12 : 23);
            const char *title = ptc_ui_text(t == 0 ? PTC_UI_T_GRANT_TYPE_ONETIME : PTC_UI_T_GRANT_TYPE_RECURRING);
            const char *sub = ptc_ui_text(t == 0 ? PTC_UI_T_GRANT_TYPE_ONETIME_SUB : PTC_UI_T_GRANT_TYPE_RECURRING_SUB);
            fill_round_rect(pixels, stride, seg, 9, active ? UI_ACCENT : UI_SURFACE);
            if (focused) draw_rect_outline(pixels, stride, seg, 9, 2, active ? UI_INK : UI_ACCENT);

            char badge_txt[24] = "";
            int badge_w = 0;
            if (t == 1) {
                snprintf(badge_txt, sizeof(badge_txt), "%u/%u", enabled_passcodes, (unsigned)PTC_PASSCODE_MAX_COUNT);
                badge_w = measure_text(badge_txt, 11) + 16;
            }
            int title_w = measure_text(title, 15);
            int sub_w = measure_text(sub, 12);
            int total_w = title_w + 12 + sub_w + (badge_w ? badge_w + 10 : 0);
            int avail_w = seg.width - 24;
            if (total_w <= avail_w) {
                int sx = seg.x + (seg.width - total_w) / 2;
                draw_text_bold(pixels, stride, sx, seg.y + 22, title, 15, active ? UI_ON_ACCENT : UI_INK);
                sx += title_w + 12;
                draw_text(pixels, stride, sx, seg.y + 22, sub, 12, active ? UI_ON_ACCENT : UI_MUTED);
                if (badge_w) {
                    sx += sub_w + 10;
                    UiRect bp = {sx, seg.y + 7, badge_w, 20};
                    fill_round_rect(pixels, stride, bp, 10, active ? UI_SURFACE : UI_ACCENT_SOFT);
                    draw_text_center(pixels, stride, bp, badge_txt, 11, UI_ACCENT);
                }
            } else {
                int max_tw = avail_w - (badge_w ? badge_w + 10 : 0);
                fit_text(fitted, sizeof(fitted), title, 15, max_tw);
                int fw = measure_text(fitted, 15);
                int sx = seg.x + (seg.width - (fw + (badge_w ? badge_w + 10 : 0))) / 2;
                draw_text_bold(pixels, stride, sx, seg.y + 22, fitted, 15, active ? UI_ON_ACCENT : UI_INK);
                if (badge_w) {
                    UiRect bp = {sx + fw + 10, seg.y + 7, badge_w, 20};
                    fill_round_rect(pixels, stride, bp, 10, active ? UI_SURFACE : UI_ACCENT_SOFT);
                    draw_text_center(pixels, stride, bp, badge_txt, 11, UI_ACCENT);
                }
            }
        }
    }

    if (is_recurring) {
        draw_grant_passcode_workbench(pixels, stride, model);
        return;
    }

    /* ================= Left Column: 3 Channel Cards (102px) + 2 Auxiliary Cards (82px) ================= */
    for (int m = 0; m < 3; ++m) {
        UiRect card = to_uirect(ptc_ui_grant_hub_mode_rect(m));
        bool active = (m == active_mode);
        bool focused = nav_active && model->selected_index == m;
        draw_plan_card(pixels, stride, card, focused);
        if (active && !focused) {
            draw_rect_outline(pixels, stride, card, 14, 2, UI_ACCENT);
        }

        int rx = card.x + 20;
        int ry = card.y + 26;
        draw_circle_outline(pixels, stride, rx, ry, 8, 2, active ? UI_ACCENT : UI_CONTROL);
        if (active) {
            fill_round_rect(pixels, stride, (UiRect){rx - 4, ry - 4, 8, 8}, 4, UI_ACCENT);
        }

        UiRect illus = {card.x + card.width - 80, card.y + 26, 66, 50};
        draw_grant_mode_illustration(pixels, stride, illus, m, active);
        int text_w = illus.x - (card.x + 36) - 8;

        fit_text(fitted, sizeof(fitted), ptc_ui_text(MODE_TITLES[m]), 16, text_w);
        draw_text_bold(pixels, stride, card.x + 36, card.y + 30, fitted, 16, active ? UI_ACCENT : UI_INK);

        const char *tag = ptc_ui_text(MODE_TAGS[m]);
        int tw = measure_text(tag, 10) + 14;
        if (tw > text_w) tw = text_w;
        UiRect tag_pill = {card.x + 36, card.y + 38, tw, 18};
        fill_round_rect(pixels, stride, tag_pill, 9, active ? UI_ACCENT : UI_RAISED);
        fit_text(fitted, sizeof(fitted), tag, 10, tag_pill.width - 8);
        draw_text_center(pixels, stride, tag_pill, fitted, 10, active ? UI_ON_ACCENT : UI_MUTED);

        fit_text(fitted, sizeof(fitted), ptc_ui_text(MODE_DESCS[m]), 11, text_w);
        draw_text(pixels, stride, card.x + 36, card.y + 80, fitted, 11, UI_MUTED);
    }

    for (int a = 0; a < 2; ++a) {
        UiRect aux = to_uirect(ptc_ui_grant_aux_rect(a));
        bool focused = nav_active && model->selected_index == 3 + a;
        draw_plan_card(pixels, stride, aux, focused);
        if (a == 0) {
            bool fresh_hist = model->redemption_history_available && ptc_ui_status_is_fresh(model, now);
            draw_card_action_icon(pixels, stride, aux.x + 20, aux.y + 26,
                                  UI_ACTION_ICON_HISTORY, focused ? UI_ACCENT : UI_MUTED);
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_USAGE_HISTORY), 14, aux.width - 48);
            draw_text_bold(pixels, stride, aux.x + 36, aux.y + 31, fitted, 14, focused ? UI_ACCENT : UI_INK);
            if (fresh_hist) {
                unsigned count = 0, added = 0;
                for (int row = 0; row < model->redemption_history_count; ++row) {
                    const PtcRedemptionHistoryRecord *record = &model->redemption_history[row];
                    if (record->day_index != model->day_index) continue;
                    ++count;
                    added += record->effective_add_minutes;
                }
                snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_GRANT_AUX_TODAY_FMT), count, added);
                fit_text(fitted, sizeof(fitted), buf, 12, aux.width - 24);
                draw_text(pixels, stride, aux.x + 12, aux.y + 60, fitted, 12, count > 0 ? UI_ACCENT : UI_MUTED);
            } else {
                fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_LAST_100), 12, aux.width - 24);
                draw_text(pixels, stride, aux.x + 12, aux.y + 60, fitted, 12, UI_MUTED);
            }
        } else {
            bool demo = model->demo_secret_enabled;
            draw_card_action_icon(pixels, stride, aux.x + 20, aux.y + 26,
                                  UI_ACTION_ICON_SLIDERS, demo ? UI_DANGER : (focused ? UI_ACCENT : UI_MUTED));
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_SETTINGS), 14, aux.width - 48);
            draw_text_bold(pixels, stride, aux.x + 36, aux.y + 31, fitted, 14, focused ? UI_ACCENT : UI_INK);
            if (demo) {
                UiRect pill = {aux.x + 12, aux.y + 46, aux.width - 24, 22};
                fill_round_rect(pixels, stride, pill, 6, UI_DANGER_SOFT);
                draw_rect_outline(pixels, stride, pill, 6, 1, UI_DANGER_BORDER);
                fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_HUB_DEMO_BADGE), 11, pill.width - 10);
                draw_text_center(pixels, stride, pill, fitted, 11, UI_DANGER);
            } else {
                fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_DEVICE_AND_KEY_CONFIGURED), 12, aux.width - 24);
                draw_text(pixels, stride, aux.x + 12, aux.y + 60, fitted, 12, UI_SUCCESS);
            }
        }
    }

    /* ================= Right Column: Focused Active Channel Workbench ================= */
    UiRect right = to_uirect(ptc_ui_qr_panel_rect(1));
    draw_plan_card(pixels, stride, right, false);

    if (active_mode == 0) {
        /* Mode 0: Phone Pairing (Online QR Scan, privacy mask by default) */
        UiRect canvas = to_uirect(ptc_ui_qr_code_rect());
        UiRect address = to_uirect(ptc_ui_qr_address_rect());
        UiRect warning = to_uirect(ptc_ui_qr_warning_rect());
        bool qr_visible = ptc_ui_pairing_qr_visible(model);
        bool btn_focused = nav_active && model->selected_index == 5;

        const char *badge_txt = model->demo_secret_enabled
            ? ptc_ui_text(PTC_UI_T_GRANT_HUB_DEMO_BADGE)
            : ptc_ui_text(PTC_UI_T_GRANT_HUB_MODE_PHONE_TAG);
        int bw = measure_text(badge_txt, 12) + 22;
        if (bw > 200) bw = 200;
        UiRect bpill = {right.x + right.width - 24 - bw, right.y + 16, bw, 24};
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_QR_TITLE_ONLINE), 20,
                 bpill.x - (right.x + 24) - 12);
        draw_text_bold(pixels, stride, right.x + 24, right.y + 36, fitted, 20, UI_INK);
        fill_round_rect(pixels, stride, bpill, 12, model->demo_secret_enabled ? UI_DANGER_SOFT : UI_ACCENT_SOFT);
        draw_rect_outline(pixels, stride, bpill, 12, 1, model->demo_secret_enabled ? UI_DANGER_BORDER : UI_ACCENT);
        fit_text(fitted, sizeof(fitted), badge_txt, 12, bpill.width - 12);
        draw_text_center(pixels, stride, bpill, fitted, 12, model->demo_secret_enabled ? UI_DANGER : UI_ACCENT);

        if (qr_visible) {
            draw_qr_matrix(pixels, stride, canvas, model->qr_code);
        } else {
            draw_control_surface(pixels, stride, canvas, 12, UI_RAISED, UI_CONTROL, false, false);
            {
                int cx = canvas.x + canvas.width / 2;
                int cy = canvas.y + 72;
                fill_round_rect(pixels, stride, (UiRect){cx - 30, cy - 30, 60, 60}, 30, UI_ACCENT_SOFT);
                draw_circle_outline(pixels, stride, cx, cy - 8, 10, 3, UI_ACCENT);
                fill_round_rect(pixels, stride, (UiRect){cx - 14, cy - 4, 28, 20}, 5, UI_ACCENT);
                fill_round_rect(pixels, stride, (UiRect){cx - 2, cy + 4, 4, 7}, 2, UI_ON_ACCENT);
            }
            draw_wrapped_text_centered(pixels, stride, canvas.x + canvas.width / 2, canvas.y + 136,
                                       ptc_ui_text(PTC_UI_T_GRANT_HUB_QR_LOCKED_HINT), 13,
                                       canvas.width - 32, 19, 3, UI_MUTED);
        }

        {
            static const PtcUiTextId P_STEPS[3] = {
                PTC_UI_T_GRANT_HUB_PHONE_STEP_1,
                PTC_UI_T_GRANT_HUB_PHONE_STEP_2,
                PTC_UI_T_GRANT_HUB_PHONE_STEP_3
            };
            int sx = address.x;
            int sy = canvas.y + 12;
            for (int s = 0; s < 3; ++s) {
                sy = draw_wrapped_text(pixels, stride, sx, sy, ptc_ui_text(P_STEPS[s]),
                                       13, address.width, 17, 2, UI_INK);
                sy += 4;
            }
        }

        fill_round_rect(pixels, stride, address, 10, UI_PAGE);
        draw_rect_outline(pixels, stride, address, 10, 1, UI_BORDER);
        int url_width = address.width - 24;
        int url_size = 12;
        int url_y = address.y + 38;
        int url_lines = 2;
        int url_spacing = 15;
        if (count_wrapped_lines(model->pairing_base_url, url_size, url_width, 3) > 2) {
            url_y = address.y + 30;
            url_spacing = 10;
            url_lines = 5;
            while (url_size > 8 &&
                   count_wrapped_lines(model->pairing_base_url, url_size, url_width, url_lines + 1) > url_lines)
                --url_size;
        }
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_PAIRING_PAGE_ADDRESS), 11, url_width);
        draw_text(pixels, stride, address.x + 12, address.y + 17, fitted, 11, UI_MUTED);
        draw_wrapped_text(pixels, stride, address.x + 12, url_y, model->pairing_base_url,
                          url_size, url_width, url_spacing, url_lines, UI_ACCENT);

        fill_round_rect(pixels, stride, warning, 10, UI_DANGER_SOFT);
        draw_rect_outline(pixels, stride, warning, 10, 1, UI_DANGER_BORDER);
        draw_wrapped_text(pixels, stride, warning.x + 12, warning.y + 21,
                          ptc_ui_text(PTC_UI_T_THE_QR_CODE_CONTAINS_A_TIME_CODE), 12,
                          warning.width - 24, 15, 2, UI_DANGER);

        draw_line(pixels, stride, right.x + 24, right.y + 334, right.x + right.width - 24, right.y + 334, 1, UI_BORDER);
        draw_wrapped_text(pixels, stride, right.x + 24, right.y + 368,
                          ptc_ui_text(PTC_UI_T_GRANT_QR_FILE_HINT), 12,
                          ui_leading_width(right.width - 48, ptc_ui_qr_reveal_rect().w, 16), 16, 2, UI_MUTED);
        draw_candidate_button(pixels, stride, ptc_ui_qr_reveal_rect(),
                              qr_visible ? ptc_ui_text(PTC_UI_T_GRANT_QR_HIDE_BTN)
                                         : ptc_ui_text(PTC_UI_T_GRANT_QR_SHOW_BTN),
                              qr_visible ? UI_RAISED : UI_ACCENT,
                              qr_visible ? UI_INK : UI_ON_ACCENT,
                              btn_focused, false);
    } else if (active_mode == 1) {
        /* Mode 1: PC / Phone Offline Single-File Flow + Scannable Offline HTML Download QR */
        const char *tag = ptc_ui_text(PTC_UI_T_GRANT_HUB_MODE_PC_TAG);
        bool btn_focused = nav_active && model->selected_index == 5;
        int bw = measure_text(tag, 12) + 22;
        if (bw > 180) bw = 180;
        UiRect bpill = {right.x + right.width - 24 - bw, right.y + 16, bw, 24};
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_QR_TITLE_OFFLINE), 20,
                 bpill.x - (right.x + 24) - 12);
        draw_text_bold(pixels, stride, right.x + 24, right.y + 36, fitted, 20, UI_INK);
        fill_round_rect(pixels, stride, bpill, 12, UI_SUCCESS_SOFT);
        draw_rect_outline(pixels, stride, bpill, 12, 1, UI_SUCCESS_BORDER);
        fit_text(fitted, sizeof(fitted), tag, 12, bpill.width - 12);
        draw_text_center(pixels, stride, bpill, fitted, 12, UI_SUCCESS);

        const int step_w = 434;
        UiRect s1 = {right.x + 24, right.y + 56, step_w, 76};
        fill_round_rect(pixels, stride, s1, 12, UI_RAISED);
        draw_rect_outline(pixels, stride, s1, 12, 1, UI_BORDER);
        draw_grant_hub_step_badge(pixels, stride, (UiRect){s1.x + 12, s1.y + 10, 22, 22}, 1);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_HUB_OFFLINE_STEP1_TITLE), 14, s1.width - 50);
        draw_text_bold(pixels, stride, s1.x + 42, s1.y + 26, fitted, 14, UI_INK);
        UiRect path_chip = {s1.x + 42, s1.y + 38, s1.width - 54, 28};
        fill_round_rect(pixels, stride, path_chip, 8, UI_PAGE);
        draw_rect_outline(pixels, stride, path_chip, 8, 1, UI_BORDER);
        fit_text(fitted, sizeof(fitted), PLAYWISE_SD_ROOT "/parent-import.json", 12, path_chip.width - 14);
        draw_text(pixels, stride, path_chip.x + 8, path_chip.y + 18, fitted, 12, UI_ACCENT);

        UiRect s2 = {right.x + 24, right.y + 140, step_w, 64};
        fill_round_rect(pixels, stride, s2, 12, UI_RAISED);
        draw_rect_outline(pixels, stride, s2, 12, 1, UI_BORDER);
        draw_grant_hub_step_badge(pixels, stride, (UiRect){s2.x + 12, s2.y + 10, 22, 22}, 2);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_HUB_OFFLINE_STEP2_TITLE), 14, s2.width - 50);
        draw_text_bold(pixels, stride, s2.x + 42, s2.y + 26, fitted, 14, UI_INK);
        draw_wrapped_text(pixels, stride, s2.x + 42, s2.y + 44,
                          ptc_ui_text(PTC_UI_T_GRANT_OFFLINE_EXPORT_BOTH), 11, s2.width - 54, 15, 2, UI_MUTED);

        UiRect s3 = {right.x + 24, right.y + 212, step_w, 64};
        fill_round_rect(pixels, stride, s3, 12, UI_RAISED);
        draw_rect_outline(pixels, stride, s3, 12, 1, UI_BORDER);
        draw_grant_hub_step_badge(pixels, stride, (UiRect){s3.x + 12, s3.y + 10, 22, 22}, 3);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_HUB_OFFLINE_STEP3_TITLE), 14, s3.width - 50);
        draw_text_bold(pixels, stride, s3.x + 42, s3.y + 26, fitted, 14, UI_INK);
        draw_wrapped_text(pixels, stride, s3.x + 42, s3.y + 44,
                          ptc_ui_text(PTC_UI_T_GRANT_HUB_OFFLINE_STEP3_DESC), 11, s3.width - 54, 15, 2, UI_SUCCESS);

        UiRect warn = {right.x + 24, right.y + 284, step_w, 56};
        fill_round_rect(pixels, stride, warn, 10, UI_DANGER_SOFT);
        draw_rect_outline(pixels, stride, warn, 10, 1, UI_DANGER_BORDER);
        draw_wrapped_text(pixels, stride, warn.x + 12, warn.y + 22,
                          ptc_ui_text(PTC_UI_T_THE_CONFIGURATION_FILE_CONTAINS_A_TIME_CODED), 12,
                          warn.width - 24, 16, 2, UI_DANGER);

        {
            UiRect qr_card = to_uirect(ptc_ui_grant_offline_qr_card_rect());
            UiRect qr_canvas = to_uirect(ptc_ui_grant_offline_qr_rect());
            int src = ptc_ui_grant_offline_html_source(model);
            const char *dl_url = ptc_ui_grant_offline_html_url(model);
            static const char *SRC_LABELS[2] = {"GitHub (HTML)", "Gitee (HTML)"};
            PtcUiTextId download_hint = src == 1
                ? PTC_UI_T_GRANT_OFFLINE_QR_GITEE_HINT
                : PTC_UI_T_GRANT_OFFLINE_QR_GITHUB_HINT;

            fill_round_rect(pixels, stride, qr_card, 12, UI_RAISED);
            draw_rect_outline(pixels, stride, qr_card, 12, 1, UI_BORDER);
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_OFFLINE_QR_TITLE), 13, qr_card.width - 24);
            draw_text_bold(pixels, stride, qr_card.x + 14, qr_card.y + 22, fitted, 13, UI_INK);

            UiRect src_track = {qr_card.x + 14, qr_card.y + 34, 222, 26};
            fill_round_rect(pixels, stride, src_track, 8, UI_PAGE);
            draw_rect_outline(pixels, stride, src_track, 8, 1, UI_BORDER);
            for (int s = 0; s < 2; ++s) {
                UiRect btn = to_uirect(ptc_ui_grant_offline_source_rect(s));
                bool active = (src == s);
                bool btn_focus = nav_active && model->selected_index == 28 + s;
                if (active) {
                    fill_round_rect(pixels, stride, (UiRect){btn.x + 2, btn.y + 2, btn.width - 4, btn.height - 4},
                                    6, UI_ACCENT);
                }
                if (btn_focus) draw_focus_ring(pixels, stride, btn, 6);
                draw_text_center(pixels, stride, btn, SRC_LABELS[s], 11, active ? UI_ON_ACCENT : UI_MUTED);
            }

            draw_url_qr_code(pixels, stride, qr_canvas, dl_url);

            draw_wrapped_text_centered(pixels, stride, qr_card.x + qr_card.width / 2, qr_card.y + 234,
                                       ptc_ui_text(download_hint), 11,
                                       qr_card.width - 20, 15, 2, UI_INK);
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_OFFLINE_QR_SWITCH), 11, qr_card.width - 16);
            draw_text_center(pixels, stride, (UiRect){qr_card.x + 8, qr_card.y + qr_card.height - 20, qr_card.width - 16, 16},
                             fitted, 11, UI_ACCENT);
        }

        draw_line(pixels, stride, right.x + 24, right.y + 348, right.x + right.width - 24, right.y + 348, 1, UI_BORDER);
        draw_wrapped_text(pixels, stride, right.x + 24, right.y + 374,
                          ptc_ui_text(PTC_UI_T_PLEASE_SAVE_THE_FILE_ON_YOUR_MOBILE), 12, 430, 16, 2, UI_MUTED);
        draw_candidate_button(pixels, stride, ptc_ui_qr_export_rect(),
                              ptc_ui_text(PTC_UI_T_A_EXPORT_CONFIGURATION_FILE),
                              UI_ACCENT, UI_ON_ACCENT, btn_focused, false);
    } else {
        /* Mode 2: On-Console 8-Digit One-Time Grant Code Generation (with target date picker) */
        char remaining[48], estimate[48], code[16], freshness[80], played[48], target_date_str[16];
        bool capped = false;
        bool reliable = ptc_ui_status_is_fresh(model, now) && !model->grant_status_refresh_failed;
        uint16_t today = model->day_index > 0 ? model->day_index : 1u;
        uint16_t target_day = today;
        bool is_future = false;
        int expected;
        uint16_t year; uint8_t month, day;

        if (model->grant_date_mode == 1) {
            target_day = today < UINT16_MAX ? (uint16_t)(today + 1u) : today;
        } else if (model->grant_date_mode == 2 && model->grant_target_day_index >= today) {
            target_day = model->grant_target_day_index;
        }
        is_future = (target_day > today);
        if (!ptc_format_date(target_day, target_date_str)) snprintf(target_date_str, sizeof(target_date_str), "--");
        expected = (!is_future && reliable) ? ptc_ui_grant_estimate_remaining(model, model->grant_minutes, &capped) : -1;

        if (reliable && model->unrestricted_today == 1) snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
        else format_duration(reliable && model->remaining_available ? model->remaining_minutes : -1, remaining, sizeof(remaining));
        format_duration(expected, estimate, sizeof(estimate));
        format_duration(reliable && model->played_minutes_available ? model->played_minutes : -1, played, sizeof(played));
        format_status_age(model, freshness, sizeof(freshness));
        if (model->grant_status_refresh_failed) snprintf(freshness, sizeof(freshness), "%s", ptc_ui_text(PTC_UI_T_REFRESH_FAILED_REFRESH_AND_TRY_AGAIN_AFTER));

        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_S_LEFT_TODAY_S), remaining, freshness);
        int bw = measure_text(buf, 11) + 20;
        if (bw > 330) bw = 330;
        UiRect status_pill = {right.x + right.width - 24 - bw, right.y + 14, bw, 24};
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_NATIVELY_GENERATES_8_BIT_PLUS_TIME_CODE), 19,
                 status_pill.x - (right.x + 24) - 10);
        draw_text_bold(pixels, stride, right.x + 24, right.y + 33, fitted, 19, UI_INK);
        fill_round_rect(pixels, stride, status_pill, 12,
                        model->grant_status_refresh_failed ? UI_DANGER_SOFT : (reliable ? UI_ACCENT_SOFT : UI_WARNING_SOFT));
        fit_text(fitted, sizeof(fitted), buf, 11, status_pill.width - 12);
        draw_text_center(pixels, stride, status_pill, fitted, 11,
                         model->grant_status_refresh_failed ? UI_DANGER : (reliable ? UI_ACCENT : UI_WARNING_TEXT));

        /* Upper Config Panel: Target Date + 5 Presets + Custom Duration + Live Estimate */
        UiRect cfg_box = {right.x + 24, right.y + 50, right.width - 48, 150};
        fill_round_rect(pixels, stride, cfg_box, 14, UI_RAISED);
        draw_rect_outline(pixels, stride, cfg_box, 14, 1, UI_BORDER);

        for (int dm = 0; dm < 3; ++dm) {
            UiRect drect = to_uirect(ptc_ui_grant_local_date_rect(dm));
            bool d_active = (model->grant_date_mode == dm);
            bool d_focus = nav_active && model->selected_index == 24 + dm;
            const char *d_lbl = dm == 0 ? ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_TODAY)
                : (dm == 1 ? ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_TOMORROW)
                    : (d_active ? target_date_str : ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_CUSTOM)));
            draw_control_surface(pixels, stride, drect, 9, d_active ? UI_ACCENT : UI_SURFACE,
                                 d_active ? UI_ACCENT : UI_CONTROL, d_focus, false);
            fit_text(fitted, sizeof(fitted), d_lbl, 12, drect.width - 10);
            draw_text_center(pixels, stride, drect, fitted, 12, d_active ? UI_ON_ACCENT : UI_INK);
        }

        for (int p = 0; p < 5; ++p) {
            uint16_t preset = ptc_ui_grant_preset_minutes(p);
            UiRect chip = to_uirect(ptc_ui_grant_preset_rect(p));
            bool active = (model->grant_minutes == preset);
            bool chip_focused = nav_active && model->selected_index == 7 + p;
            bool disabled = (model->grant_max_minutes > 0 && preset > model->grant_max_minutes);
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)preset);
            draw_control_surface(pixels, stride, chip, 9, active ? UI_ACCENT : UI_SURFACE,
                                 active ? UI_ACCENT : UI_CONTROL, chip_focused && !disabled, disabled);
            fit_text(fitted, sizeof(fitted), buf, 12, chip.width - 8);
            draw_text_center(pixels, stride, chip, fitted, 12,
                             disabled ? UI_DISABLED : (active ? UI_ON_ACCENT : UI_INK));
        }

        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_U_MIN_A_ENTER), (unsigned)model->grant_minutes);
        draw_candidate_button(pixels, stride, ptc_ui_grant_adjust_rect(0), buf,
                              UI_ACCENT_SOFT, UI_ACCENT,
                              nav_active && model->selected_index == 5, false);

        UiRect est_box = {914, cfg_box.y + 12, right.x + right.width - 38 - 914, cfg_box.height - 24};
        fill_round_rect(pixels, stride, est_box, 10, UI_SURFACE);
        draw_rect_outline(pixels, stride, est_box, 10, 1, UI_BORDER);
        if (is_future) {
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_LABEL), 12, est_box.width - 20);
            draw_text(pixels, stride, est_box.x + 12, est_box.y + 24, fitted, 12, UI_MUTED);
            draw_text_bold(pixels, stride, est_box.x + 12, est_box.y + 52, target_date_str, 20, UI_ACCENT);
            draw_wrapped_text(pixels, stride, est_box.x + 12, est_box.y + 78,
                              ptc_ui_text(PTC_UI_T_GRANT_LOCAL_DATE_FUTURE_NOTE),
                              12, est_box.width - 24, 16, 2, UI_WARNING_TEXT);
        } else {
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_ESTIMATED_USED_S), played);
            fit_text(fitted, sizeof(fitted), buf, 12, est_box.width - 20);
            draw_text(pixels, stride, est_box.x + 12, est_box.y + 24, fitted, 12, UI_MUTED);
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_EST_AFTER_REDEMPTION_S_S), estimate,
                     capped ? ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED) : "");
            draw_wrapped_text(pixels, stride, est_box.x + 12, est_box.y + 48, buf,
                              14, est_box.width - 24, 19, 2, reliable ? UI_ACCENT : UI_WARNING_TEXT);
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_ADJUSTING_THIS_WILL_NOT_CHANGE_THE_DURATION), 11, est_box.width - 20);
            draw_text(pixels, stride, est_box.x + 12, est_box.y + est_box.height - 12, fitted, 11, UI_MUTED);
        }

        /* Lower Voucher Ticket Card */
        UiRect ticket = {right.x + 24, right.y + 210, right.width - 48, 130};
        fill_round_rect(pixels, stride, ticket, 14, model->grant_has_code ? UI_ACCENT_SOFT : UI_PAGE);
        draw_rect_outline(pixels, stride, ticket, 14, model->grant_has_code ? 2 : 1,
                          model->grant_has_code ? UI_ACCENT : UI_BORDER);
        if (model->grant_has_code) {
            fill_round_rect(pixels, stride, (UiRect){ticket.x - 8, ticket.y + ticket.height / 2 - 8, 16, 16}, 8, UI_SURFACE);
            fill_round_rect(pixels, stride, (UiRect){ticket.x + ticket.width - 8, ticket.y + ticket.height / 2 - 8, 16, 16}, 8, UI_SURFACE);

            ptc_ui_format_code(model->grant_code, code, sizeof(code));
            if (ptc_date_from_day_index(model->grant_day_index, &year, &month, &day))
                snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_VALID_ON_U_02U_02U_ONE_USE), (unsigned)year, (unsigned)month, (unsigned)day);
            else snprintf(buf, sizeof(buf), "%s", ptc_ui_text(PTC_UI_T_THE_ISSUANCE_DATE_NEEDS_TO_BE_CONFIRMED));
            int dw = measure_text(buf, 11) + 18;
            if (dw > 300) dw = 300;
            UiRect date_pill = {ticket.x + ticket.width - 18 - dw, ticket.y + 10, dw, 22};
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_GRANT_HUB_TICKET_ISSUED), 13,
                     date_pill.x - (ticket.x + 20) - 10);
            draw_text_bold(pixels, stride, ticket.x + 20, ticket.y + 26, fitted, 13, UI_ACCENT);
            fill_round_rect(pixels, stride, date_pill, 11, UI_SURFACE);
            fit_text(fitted, sizeof(fitted), buf, 11, date_pill.width - 10);
            draw_text_center(pixels, stride, date_pill, fitted, 11, UI_MUTED);

            draw_text_bold(pixels, stride, ticket.x + 22, ticket.y + 82, code, 40, UI_INK);

            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_CODE_DURATION_U_MIN), (unsigned)model->grant_issued_minutes);
            draw_text_bold(pixels, stride, ticket.x + 340, ticket.y + 66, buf, 20, UI_ACCENT);
            format_duration(model->grant_estimate_available ? model->grant_estimate_minutes : -1, estimate, sizeof(estimate));
            snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_EST_REMAINING_WHEN_GENERATED_S_S), estimate,
                     model->grant_estimate_capped ? ptc_ui_text(PTC_UI_T_DAILY_LIMIT_REACHED) : "");
            fit_text(fitted, sizeof(fitted), buf, 12, ticket.width - 356);
            draw_text(pixels, stride, ticket.x + 340, ticket.y + 90, fitted, 12, UI_MUTED);

            if (model->grant_minutes != model->grant_issued_minutes) {
                UiRect diff_bar = {ticket.x + 20, ticket.y + 96, ticket.width - 40, 26};
                snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_GRANT_HUB_DRAFT_DIFF_FMT), (unsigned)model->grant_minutes);
                fill_round_rect(pixels, stride, diff_bar, 7, UI_WARNING_SOFT);
                draw_rect_outline(pixels, stride, diff_bar, 7, 1, UI_WARNING_BORDER);
                fit_text(fitted, sizeof(fitted), buf, 11, diff_bar.width - 14);
                draw_text_center(pixels, stride, diff_bar, fitted, 11, UI_WARNING_TEXT);
            }
        } else {
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_AFTER_SELECTING_THE_DURATION_PRESS_TO_GENERATE), 20, ticket.width - 40);
            draw_text_center(pixels, stride, (UiRect){ticket.x + 20, ticket.y + 34, ticket.width - 40, 30},
                             fitted, 20, UI_INK);
            draw_wrapped_text_centered(pixels, stride, ticket.x + ticket.width / 2, ticket.y + 82,
                                       ptc_ui_text(PTC_UI_T_PIN_WILL_BE_VERIFIED_AGAIN_BEFORE_GENERATION), 13,
                                       ticket.width - 60, 18, 2, UI_MUTED);
        }

        if (model->grant_notice[0]) {
            fit_text(fitted, sizeof(fitted), model->grant_notice, 13, 420);
            draw_text(pixels, stride, right.x + 24, right.y + 382, fitted, 13, UI_DANGER);
        } else {
            fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_DIRECTION_KEY_SELECTION_A_EDIT_CODE_DURATION), 12, 420);
            draw_text(pixels, stride, right.x + 24, right.y + 382, fitted, 12, UI_MUTED);
        }
        draw_candidate_button(pixels, stride, ptc_ui_grant_generate_rect(),
                              model->grant_has_code ? ptc_ui_text(PTC_UI_T_GENERATE_ANOTHER_ONE)
                                                    : ptc_ui_text(PTC_UI_T_GENERATE_EXTRA_TIME_CODE),
                              UI_ACCENT, UI_ON_ACCENT,
                              nav_active && model->selected_index == 6, model->waiting);
    }
}

static void draw_parent_export_result_overlay(
    uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    draw_dialog_shell(pixels, stride, model, &dialog, 800, 420);
    if (model->parent_export_succeeded && model->parent_export_html_written) {
        draw_text(pixels, stride, dialog.x + 42, dialog.y + 124,
            ptc_ui_text(PTC_UI_T_THE_CONFIGURATION_FILE_HAS_BEEN_WRITTEN_TO), 19, UI_SUCCESS);
        draw_text(pixels, stride, dialog.x + 42, dialog.y + 158,
            PLAYWISE_SD_ROOT "/parent-import.json", 17, UI_ACCENT);
        draw_text(pixels, stride, dialog.x + 42, dialog.y + 190,
            ptc_ui_text(PTC_UI_T_GRANT_EXPORT_HTML_INCLUDED), 15, UI_MUTED);
        draw_text(pixels, stride, dialog.x + 42, dialog.y + 216,
            PLAYWISE_SD_ROOT "/playwise-offline.html", 17, UI_SUCCESS);
        int guide_y = dialog.y + 248;
        draw_text(pixels, stride, dialog.x + 42, guide_y,
            ptc_ui_text(PTC_UI_T_COPY_FROM_THE_SWITCH_PLAYWISE_DIRECTORY_OF), 16, UI_INK);
        draw_text(pixels, stride, dialog.x + 42, guide_y + 30,
            ptc_ui_text(PTC_UI_T_SELECT_IMPORT_CONFIG_ON_THE_OFFLINE_PARENT), 16, UI_INK);
        draw_text(pixels, stride, dialog.x + 42, guide_y + 62,
            ptc_ui_text(PTC_UI_T_FILE_CONTAINS_A_TIME_CODED_KEY_AND), 14, UI_DANGER);
    } else {
        const char *problem = model->parent_export_succeeded
            ? ptc_ui_text(PTC_UI_T_FAILED_TO_WRITE_TO_THE_SD_CARD)
            : ptc_ui_text(PTC_UI_T_THE_CONFIGURATION_FILE_IS_NOT_EXPORTED);
        draw_button_label(pixels, stride, (UiRect){dialog.x + 34, dialog.y + 118, dialog.width - 68, 54},
                          problem, 22, UI_DANGER);
        draw_wrapped_text(pixels, stride, dialog.x + 42, dialog.y + 204,
            model->parent_export_succeeded ? PLAYWISE_SD_ROOT "/playwise-offline.html" : model->message,
            18, dialog.width - 84, 28, 3, UI_INK);
    }
    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay),
        ptc_ui_text(PTC_UI_T_A_B_RETURN), UI_RAISED, UI_INK, true);
}

static void draw_credential_leave_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    draw_dialog_shell(pixels, stride, model, &dialog, 720, 300);
    draw_text_center(pixels, stride, (UiRect){dialog.x + 36, dialog.y + 132, dialog.width - 72, 30},
                     ptc_ui_text(PTC_UI_T_SELECT_LEFT_AND_RIGHT_A_CONFIRM_B), 17, UI_MUTED);
    draw_candidate_button(pixels, stride, ptc_ui_discard_rect(model->overlay), ptc_ui_text(PTC_UI_T_MESSAGE),
                          UI_DANGER_SOFT, UI_DANGER,
                          model->overlay_selection == 0, false);
    draw_candidate_button(pixels, stride, ptc_ui_confirm_rect(model->overlay), ptc_ui_text(PTC_UI_T_A_CONTINUE_EDITING),
                          UI_PAGE, UI_ACCENT,
                          model->overlay_selection == 1, false);
}

bool draw_account_overlay_surface(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    switch (model->overlay) {
    case PTC_UI_OVERLAY_CREDENTIAL:
        draw_credential_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_GRANT_MANAGER:
        draw_grant_manager_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_REDEMPTION_HISTORY:
        draw_redemption_history_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_ACTIVITY_HISTORY:
        draw_activity_history_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_PARENT_EXPORT_RESULT:
        draw_parent_export_result_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_CREDENTIAL_LEAVE:
        draw_credential_leave_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_CODE_RESULT:
        draw_code_result_overlay(pixels, stride, model);
        return true;
    case PTC_UI_OVERLAY_AUTH_ERROR:
        draw_auth_error_overlay(pixels, stride, model);
        return true;
    default:
        return false;
    }
}
