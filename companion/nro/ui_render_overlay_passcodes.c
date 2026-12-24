#include "ui_render_internal.h"

static void format_masked_passcode(const char *code, bool revealed, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    if (!code || strlen(code) != PTC_PASSCODE_CODE_LEN) {
        snprintf(out, out_size, "---- ----");
        return;
    }
    if (revealed) {
        snprintf(out, out_size, "%.4s %.4s", code, code + 4);
    } else {
        snprintf(out, out_size, "•••• %.4s", code + 4);
    }
}

static void format_passcode_validity(const PtcDailyPasscode *item, char *out, size_t out_size)
{
    uint16_t y1, y2;
    uint8_t m1, d1, m2, d2;
    if (!out || out_size == 0 || !item) return;
    if (item->end_day_index == 0u) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PASSCODE_VALID_FOREVER));
        return;
    }
    if (ptc_date_from_day_index(item->start_day_index, &y1, &m1, &d1) &&
        ptc_date_from_day_index(item->end_day_index, &y2, &m2, &d2)) {
        snprintf(out, out_size, "%02u/%02u-%02u/%02u",
                 (unsigned)m1, (unsigned)d1, (unsigned)m2, (unsigned)d2);
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PASSCODE_VALID_CUSTOM));
    }
}

static void format_passcode_period_summary(const PtcDailyPasscode *item, char *out, size_t out_size)
{
    char period_buf[40];
    const char *day_str = "";
    uint8_t max_uses = item && item->max_uses ? item->max_uses : 1u;
    if (!out || out_size == 0 || !item) return;
    switch (item->period_kind) {
    case PTC_PASSCODE_PERIOD_WEEKLY:
        snprintf(period_buf, sizeof(period_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_PERIOD_WEEKLY));
        break;
    case PTC_PASSCODE_PERIOD_MONTHLY:
        snprintf(period_buf, sizeof(period_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_PERIOD_MONTHLY));
        break;
    case PTC_PASSCODE_PERIOD_INTERVAL:
        snprintf(period_buf, sizeof(period_buf), ptc_ui_text(PTC_UI_T_PASSCODE_RULE_INTERVAL_FMT),
                 (unsigned)(item->interval_days >= 2u ? item->interval_days : 2u));
        break;
    case PTC_PASSCODE_PERIOD_TOTAL:
        snprintf(period_buf, sizeof(period_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_PERIOD_TOTAL));
        break;
    default:
        snprintf(period_buf, sizeof(period_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_PERIOD_DAILY));
        break;
    }
    if (item->day_filter == PTC_PASSCODE_DAYS_WEEKDAY) {
        day_str = ptc_ui_text(PTC_UI_T_PASSCODE_DAYS_WEEKDAY);
    } else if (item->day_filter == PTC_PASSCODE_DAYS_WEEKEND) {
        day_str = ptc_ui_text(PTC_UI_T_PASSCODE_DAYS_WEEKEND);
    }
    if (day_str[0]) {
        snprintf(out, out_size, "%s x%u / %s", period_buf, (unsigned)max_uses, day_str);
    } else {
        snprintf(out, out_size, "%s x%u", period_buf, (unsigned)max_uses);
    }
}

void draw_grant_passcode_workbench(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect panel = to_uirect(ptc_ui_passcode_workbench_rect());
    char fitted[160];
    char buf[192];
    unsigned enabled_count = 0;
    size_t i;
    bool nav_active = !model->parent_footer_focused && !model->header_language_focused;

    draw_plan_card(pixels, stride, panel, false);

    for (i = 0; i < model->passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
        if (model->passcodes.items[i].enabled) ++enabled_count;
    }

    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_WORKBENCH_TITLE), 20, 260);
    draw_text_bold(pixels, stride, panel.x + 24, panel.y + 34, fitted, 20, UI_INK);
    {
        int title_w = measure_text(fitted, 20);
        snprintf(buf, sizeof(buf), "%u/%u", enabled_count, (unsigned)PTC_PASSCODE_MAX_COUNT);
        int pw = measure_text(buf, 12) + 18;
        UiRect count_pill = {panel.x + 24 + title_w + 10, panel.y + 16, pw, 22};
        if (count_pill.x + count_pill.width < ptc_ui_passcode_action_rect(2).x - 8) {
            fill_round_rect(pixels, stride, count_pill, 11, UI_ACCENT_SOFT);
            draw_rect_outline(pixels, stride, count_pill, 11, 1, UI_ACCENT);
            draw_text_center(pixels, stride, count_pill, buf, 12, UI_ACCENT);
        }
    }
    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_WORKBENCH_SUB), 12,
             ptc_ui_passcode_action_rect(2).x - (panel.x + 24) - 12);
    draw_text(pixels, stride, panel.x + 24, panel.y + 53, fitted, 12, UI_MUTED);

    /* Action buttons: [2] History | [0] Reveal/Hide | [1] + New Code */
    {
        UiRect hist = to_uirect(ptc_ui_passcode_action_rect(2));
        bool hist_focus = nav_active && model->selected_index == 27;
        fill_round_rect(pixels, stride, hist, 10, hist_focus ? UI_ACCENT_SOFT : UI_RAISED);
        draw_rect_outline(pixels, stride, hist, 10, hist_focus ? 2 : 1, hist_focus ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_USAGE_HISTORY), 14, hist.width - 16);
        draw_text_center(pixels, stride, hist, fitted, 14, hist_focus ? UI_ACCENT : UI_INK);

        UiRect rev = to_uirect(ptc_ui_passcode_action_rect(0));
        bool rev_focus = nav_active && model->selected_index == 13;
        fill_round_rect(pixels, stride, rev, 10, rev_focus ? UI_ACCENT_SOFT : UI_RAISED);
        draw_rect_outline(pixels, stride, rev, 10, rev_focus ? 2 : 1, rev_focus ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted),
            ptc_ui_text(model->passcodes_revealed ? PTC_UI_T_PASSCODE_HIDE_BTN : PTC_UI_T_PASSCODE_REVEAL_BTN),
            14, rev.width - 16);
        draw_text_center(pixels, stride, rev, fitted, 14, rev_focus ? UI_ACCENT : UI_INK);

        UiRect add = to_uirect(ptc_ui_passcode_action_rect(1));
        bool add_disabled = model->passcodes.count >= PTC_PASSCODE_MAX_COUNT || model->waiting;
        bool add_focus = nav_active && model->selected_index == 14;
        fill_round_rect(pixels, stride, add, 10, add_disabled ? UI_RAISED : UI_ACCENT);
        draw_rect_outline(pixels, stride, add, 10, add_focus ? 2 : 1,
            add_disabled ? UI_BORDER : (add_focus ? UI_INK : UI_ACCENT));
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_NEW_BTN), 14, add.width - 16);
        draw_text_center(pixels, stride, add, fitted, 14, add_disabled ? UI_DISABLED : UI_ON_ACCENT);
    }

    if (model->passcodes.count == 0) {
        UiRect empty_box = {panel.x + 24, panel.y + 72, panel.width - 48, 286};
        fill_round_rect(pixels, stride, empty_box, 14, UI_PAGE);
        draw_rect_outline(pixels, stride, empty_box, 14, 1, UI_BORDER);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EMPTY_TITLE), 22, empty_box.width - 48);
        draw_text_center(pixels, stride, (UiRect){empty_box.x + 24, empty_box.y + 84, empty_box.width - 48, 34},
                         fitted, 22, UI_INK);
        draw_wrapped_text_centered(pixels, stride, empty_box.x + empty_box.width / 2, empty_box.y + 146,
                                   ptc_ui_text(PTC_UI_T_PASSCODE_EMPTY_DESC), 15,
                                   empty_box.width - 120, 22, 3, UI_MUTED);
    } else {
        uint16_t today = model->day_index > 0 ? model->day_index : 1u;
        for (i = 0; i < model->passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
            const PtcDailyPasscode *item = &model->passcodes.items[i];
            UiRect card = to_uirect(ptc_ui_passcode_row_rect((int)i));
            bool focused = nav_active && model->selected_index == 15 + (int)i;
            uint8_t used_n = model->passcode_used_count[i];
            uint8_t limit_n = item->max_uses == 0u ? 1u : item->max_uses;
            uint8_t left_n = used_n >= limit_n ? 0u : (uint8_t)(limit_n - used_n);
            bool effective = ptc_passcode_is_effective_on_day(item, today);
            bool day_ok = ptc_passcode_matches_day_filter(item, today);
            char badge_buf[48];
            const char *badge = badge_buf;
            uint32_t bg, fg, bd;
            if (!item->enabled) {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_DISABLED);
                bg = UI_PAGE; fg = UI_MUTED; bd = UI_BORDER;
            } else if (!effective) {
                badge = ptc_ui_text(today < item->start_day_index
                    ? PTC_UI_T_PASSCODE_STATUS_PENDING : PTC_UI_T_PASSCODE_STATUS_EXPIRED);
                bg = UI_WARNING_SOFT; fg = UI_WARNING_TEXT; bd = UI_WARNING_BORDER;
            } else if (used_n >= limit_n) {
                badge = ptc_ui_text(item->period_kind == PTC_PASSCODE_PERIOD_TOTAL
                    ? PTC_UI_T_PASSCODE_STATUS_EXHAUSTED : PTC_UI_T_PASSCODE_STATUS_USED);
                bg = UI_PAGE; fg = UI_MUTED; bd = UI_BORDER;
            } else if (!day_ok) {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_NOT_TODAY);
                bg = UI_WARNING_SOFT; fg = UI_WARNING_TEXT; bd = UI_WARNING_BORDER;
            } else if (limit_n > 1u) {
                snprintf(badge_buf, sizeof(badge_buf), ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_USES_FMT),
                         (unsigned)left_n, (unsigned)limit_n);
                bg = UI_SUCCESS_SOFT; fg = UI_SUCCESS; bd = UI_SUCCESS_BORDER;
            } else {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_READY);
                bg = UI_SUCCESS_SOFT; fg = UI_SUCCESS; bd = UI_SUCCESS_BORDER;
            }
            fill_round_rect(pixels, stride, card, 12, focused ? UI_ACCENT_SOFT : UI_RAISED);
            draw_rect_outline(pixels, stride, card, 12, focused ? 2 : 1, focused ? UI_ACCENT : UI_BORDER);

            int bw = measure_text(badge, 11) + 18;
            if (bw > 140) bw = 140;
            UiRect bpill = {card.x + card.width - 14 - bw, card.y + 10, bw, 22};
            fill_round_rect(pixels, stride, bpill, 11, bg);
            draw_rect_outline(pixels, stride, bpill, 11, 1, bd);
            fit_text(fitted, sizeof(fitted), badge, 11, bpill.width - 10);
            draw_text_center(pixels, stride, bpill, fitted, 11, fg);

            const char *label = item->label[0] ? item->label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED);
            fit_text(fitted, sizeof(fitted), label, 16, bpill.x - (card.x + 14) - 10);
            draw_text_bold(pixels, stride, card.x + 14, card.y + 27, fitted, 16,
                           item->enabled ? UI_INK : UI_MUTED);

            char masked[24];
            char validity[48];
            char period_txt[64];
            format_masked_passcode(item->code, model->passcodes_revealed, masked, sizeof(masked));
            format_passcode_validity(item, validity, sizeof(validity));
            format_passcode_period_summary(item, period_txt, sizeof(period_txt));
            snprintf(buf, sizeof(buf), "%s   +%um   %s   |   %s",
                     masked, (unsigned)item->minutes, period_txt, validity);
            fit_text(fitted, sizeof(fitted), buf, 12, card.width - 28);
            draw_text(pixels, stride, card.x + 14, card.y + 52, fitted, 12,
                      item->enabled ? UI_MUTED : UI_DISABLED);
        }
    }

    draw_line(pixels, stride, panel.x + 24, panel.y + 368, panel.x + panel.width - 24, panel.y + 368, 1, UI_BORDER);
    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_FOOTER_HINT), 12, panel.width - 48);
    draw_text(pixels, stride, panel.x + 24, panel.y + 396, fitted, 12, UI_MUTED);
}

static void draw_editor_row_box(uint32_t *pixels, uint32_t stride, PtcUiRect r,
                                const char *label, const char *value, bool focused, bool disabled)
{
    UiRect box = to_uirect(r);
    char fitted[160];
    fill_round_rect(pixels, stride, box, 11, focused ? UI_ACCENT_SOFT : UI_RAISED);
    draw_rect_outline(pixels, stride, box, 11, focused ? 2 : 1,
                      disabled ? UI_BORDER : (focused ? UI_ACCENT : UI_CONTROL));
    fit_text(fitted, sizeof(fitted), label, 13, 190);
    draw_text(pixels, stride, box.x + 14, box.y + box.height / 2 + 5, fitted, 13,
              disabled ? UI_DISABLED : UI_MUTED);
    fit_text(fitted, sizeof(fitted), value, 15, box.width - 216);
    int vw = measure_text(fitted, 15);
    draw_text_bold(pixels, stride, box.x + box.width - 14 - vw, box.y + box.height / 2 + 5,
                   fitted, 15, disabled ? UI_DISABLED : (focused ? UI_ACCENT : UI_INK));
}

void draw_passcode_editor_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    static const PtcUiTextId PRESET_LABELS[5] = {
        PTC_UI_T_PASSCODE_VALID_FOREVER,
        PTC_UI_T_PASSCODE_PRESET_7D,
        PTC_UI_T_PASSCODE_PRESET_30D,
        PTC_UI_T_PASSCODE_PRESET_90D,
        PTC_UI_T_PASSCODE_VALID_CUSTOM
    };
    static const PtcUiTextId PERIOD_LABELS[5] = {
        PTC_UI_T_PASSCODE_PERIOD_DAILY,
        PTC_UI_T_PASSCODE_PERIOD_WEEKLY,
        PTC_UI_T_PASSCODE_PERIOD_MONTHLY,
        PTC_UI_T_PASSCODE_PERIOD_INTERVAL,
        PTC_UI_T_PASSCODE_PERIOD_TOTAL
    };
    static const PtcUiTextId DAY_LABELS[3] = {
        PTC_UI_T_PASSCODE_DAYS_ANY,
        PTC_UI_T_PASSCODE_DAYS_WEEKDAY,
        PTC_UI_T_PASSCODE_DAYS_WEEKEND
    };
    UiRect dialog;
    char buf[128];
    char fitted[160];
    uint16_t year;
    uint8_t month, day;
    int i;
    int f = model->passcode_editor_field;
    bool is_interval = (model->passcode_draft.period_kind == PTC_PASSCODE_PERIOD_INTERVAL);
    draw_dialog_shell(pixels, stride, model, &dialog, 920, 652);

    draw_editor_row_box(
        pixels, stride, ptc_ui_passcode_editor_field_rect(0),
        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_LABEL),
        model->passcode_draft.label[0] ? model->passcode_draft.label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED),
        f == 0, false);

    if (ptc_passcode_code_valid(model->passcode_draft.code)) {
        snprintf(buf, sizeof(buf), "%.4s %.4s", model->passcode_draft.code, model->passcode_draft.code + 4);
    } else {
        snprintf(buf, sizeof(buf), "%s", "---- ----");
    }
    draw_editor_row_box(
        pixels, stride, ptc_ui_passcode_editor_field_rect(1),
        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_CODE), buf, f == 1, false);
    draw_candidate_button(
        pixels, stride, ptc_ui_passcode_editor_field_rect(6),
        ptc_ui_text(PTC_UI_T_PASSCODE_RANDOM_BTN),
        UI_PAGE, UI_ACCENT, f == 6, false);

    snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)model->passcode_draft.minutes);
    draw_editor_row_box(
        pixels, stride, ptc_ui_passcode_editor_field_rect(2),
        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_MINUTES), buf, f == 2, false);

    /* Period kind selector (field 8) */
    for (i = 0; i < 5; ++i) {
        bool selected = (model->passcode_draft.period_kind == (uint8_t)i);
        UiRect pr = to_uirect(ptc_ui_passcode_editor_period_rect(i));
        fill_round_rect(pixels, stride, pr, 9, selected ? UI_ACCENT : UI_PAGE);
        draw_rect_outline(pixels, stride, pr, 9, (f == 8 && selected) ? 2 : 1,
                          selected ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PERIOD_LABELS[i]), 13, pr.width - 10);
        draw_text_center(pixels, stride, pr, fitted, 13, selected ? UI_ON_ACCENT : UI_INK);
    }

    /* Max uses (field 9) + Interval days (field 10) */
    snprintf(buf, sizeof(buf), "%u", (unsigned)(model->passcode_draft.max_uses ? model->passcode_draft.max_uses : 1u));
    draw_editor_row_box(pixels, stride, ptc_ui_passcode_editor_field_rect(9),
                        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_MAX_USES), buf, f == 9, false);
    if (is_interval) {
        snprintf(buf, sizeof(buf), "%u", (unsigned)(model->passcode_draft.interval_days >= 2u ? model->passcode_draft.interval_days : 2u));
        draw_editor_row_box(pixels, stride, ptc_ui_passcode_editor_field_rect(10),
                            ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_INTERVAL), buf, f == 10, false);
    } else {
        draw_editor_row_box(pixels, stride, ptc_ui_passcode_editor_field_rect(10),
                            ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_INTERVAL), "-", false, true);
    }

    /* Day filter selector (field 11) */
    for (i = 0; i < 3; ++i) {
        bool selected = (model->passcode_draft.day_filter == (uint8_t)i);
        UiRect dr = to_uirect(ptc_ui_passcode_editor_day_filter_rect(i));
        fill_round_rect(pixels, stride, dr, 9, selected ? UI_ACCENT : UI_PAGE);
        draw_rect_outline(pixels, stride, dr, 9, (f == 11 && selected) ? 2 : 1,
                          selected ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(DAY_LABELS[i]), 13, dr.width - 10);
        draw_text_center(pixels, stride, dr, fitted, 13, selected ? UI_ON_ACCENT : UI_INK);
    }

    /* Validity presets (field 3) */
    for (i = 0; i < 5; ++i) {
        bool selected = model->passcode_validity_preset == i;
        UiRect pr = to_uirect(ptc_ui_passcode_editor_preset_rect(i));
        fill_round_rect(pixels, stride, pr, 9, selected ? UI_ACCENT : UI_PAGE);
        draw_rect_outline(pixels, stride, pr, 9, (f == 3 && selected) ? 2 : 1,
                          selected ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PRESET_LABELS[i]), 13, pr.width - 10);
        draw_text_center(pixels, stride, pr, fitted, 13, selected ? UI_ON_ACCENT : UI_INK);
    }

    if (model->passcode_validity_preset == 4) {
        if (ptc_date_from_day_index(model->passcode_draft.start_day_index, &year, &month, &day)) {
            snprintf(buf, sizeof(buf), "%04u-%02u-%02u", (unsigned)year, (unsigned)month, (unsigned)day);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        draw_editor_row_box(pixels, stride, ptc_ui_passcode_editor_field_rect(4),
                            ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_START), buf, f == 4, false);
        uint32_t span = model->passcode_draft.end_day_index >= model->passcode_draft.start_day_index
            ? (uint32_t)model->passcode_draft.end_day_index - model->passcode_draft.start_day_index + 1u : 1u;
        snprintf(buf, sizeof(buf), "%u", (unsigned)span);
        draw_editor_row_box(pixels, stride, ptc_ui_passcode_editor_field_rect(7),
                            ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_DAYS), buf, f == 7, false);
    } else {
        UiRect note = to_uirect(ptc_ui_passcode_editor_field_rect(4));
        note.width = dialog.width - 80;
        fill_round_rect(pixels, stride, note, 10, UI_PAGE);
        draw_rect_outline(pixels, stride, note, 10, 1, UI_BORDER);
        if (model->passcode_draft.end_day_index == 0u) {
            snprintf(buf, sizeof(buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_FOREVER_NOTE));
        } else if (ptc_date_from_day_index(model->passcode_draft.start_day_index, &year, &month, &day)) {
            uint16_t y2; uint8_t m2, d2;
            (void)ptc_date_from_day_index(model->passcode_draft.end_day_index, &y2, &m2, &d2);
            snprintf(buf, sizeof(buf), "%04u-%02u-%02u ~ %04u-%02u-%02u",
                     (unsigned)year, (unsigned)month, (unsigned)day,
                     (unsigned)y2, (unsigned)m2, (unsigned)d2);
        } else {
            buf[0] = '\0';
        }
        fit_text(fitted, sizeof(fitted), buf, 13, note.width - 24);
        draw_text_center(pixels, stride, note, fitted, 13, UI_MUTED);
    }

    draw_editor_row_box(
        pixels, stride, ptc_ui_passcode_editor_field_rect(5),
        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_ENABLED),
        ptc_ui_text(model->passcode_draft.enabled ? PTC_UI_T_ENABLED : PTC_UI_T_DISABLED_2),
        f == 5, false);

    if (model->passcode_editor_error[0]) {
        fit_text(fitted, sizeof(fitted), model->passcode_editor_error, 13, dialog.width - 80);
        draw_text(pixels, stride, dialog.x + 40, dialog.y + 560, fitted, 13, UI_DANGER);
    } else {
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EDITOR_HINT), 12, dialog.width - 80);
        draw_text(pixels, stride, dialog.x + 40, dialog.y + 560, fitted, 12, UI_MUTED);
    }

    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay),
                       ptc_ui_text(PTC_UI_T_B_BACK), UI_RAISED, UI_INK, true);
    draw_candidate_button(pixels, stride, ptc_ui_confirm_rect(model->overlay),
                          ptc_ui_text(PTC_UI_T_PASSCODE_SAVE_BTN),
                          UI_ACCENT, UI_ON_ACCENT, false, model->waiting);
}
