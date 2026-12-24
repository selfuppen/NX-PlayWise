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

void draw_grant_passcode_workbench(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect right = to_uirect(ptc_ui_qr_panel_rect(1));
    char fitted[160];
    char buf[160];
    unsigned enabled_count = 0;
    size_t i;
    bool nav_active = !model->parent_footer_focused && !model->header_language_focused;

    for (i = 0; i < model->passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
        if (model->passcodes.items[i].enabled) ++enabled_count;
    }

    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_WORKBENCH_TITLE), 21, 260);
    draw_text_bold(pixels, stride, right.x + 24, right.y + 42, fitted, 21, UI_INK);
    {
        int title_w = measure_text(fitted, 21);
        snprintf(buf, sizeof(buf), "%u/%u", enabled_count, (unsigned)PTC_PASSCODE_MAX_COUNT);
        int pw = measure_text(buf, 12) + 18;
        UiRect count_pill = {right.x + 24 + title_w + 10, right.y + 23, pw, 24};
        if (count_pill.x + count_pill.width < ptc_ui_passcode_action_rect(0).x - 8) {
            fill_round_rect(pixels, stride, count_pill, 12, UI_ACCENT_SOFT);
            draw_rect_outline(pixels, stride, count_pill, 12, 1, UI_ACCENT);
            draw_text_center(pixels, stride, count_pill, buf, 12, UI_ACCENT);
        }
    }

    {
        UiRect rev = to_uirect(ptc_ui_passcode_action_rect(0));
        bool rev_focus = nav_active && model->selected_index == 13;
        fill_round_rect(pixels, stride, rev, 10, rev_focus ? UI_ACCENT_SOFT : UI_RAISED);
        draw_rect_outline(pixels, stride, rev, 10, rev_focus ? 2 : 1, rev_focus ? UI_ACCENT : UI_CONTROL);
        fit_text(fitted, sizeof(fitted),
            ptc_ui_text(model->passcodes_revealed ? PTC_UI_T_PASSCODE_HIDE_BTN : PTC_UI_T_PASSCODE_REVEAL_BTN),
            15, rev.width - 20);
        draw_text_center(pixels, stride, rev, fitted, 15, rev_focus ? UI_ACCENT : UI_INK);

        UiRect add = to_uirect(ptc_ui_passcode_action_rect(1));
        bool add_disabled = model->passcodes.count >= PTC_PASSCODE_MAX_COUNT || model->waiting;
        bool add_focus = nav_active && model->selected_index == 14;
        fill_round_rect(pixels, stride, add, 10, add_disabled ? UI_RAISED : UI_ACCENT);
        draw_rect_outline(pixels, stride, add, 10, add_focus ? 2 : 1,
            add_disabled ? UI_BORDER : (add_focus ? UI_INK : UI_ACCENT));
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_NEW_BTN), 15, add.width - 20);
        draw_text_center(pixels, stride, add, fitted, 15, add_disabled ? UI_DISABLED : UI_ON_ACCENT);
    }

    if (model->passcodes.count == 0) {
        UiRect empty_box = {right.x + 24, right.y + 84, right.width - 48, 300};
        fill_round_rect(pixels, stride, empty_box, 14, UI_PAGE);
        draw_rect_outline(pixels, stride, empty_box, 14, 1, UI_BORDER);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EMPTY_TITLE), 20, empty_box.width - 48);
        draw_text_center(pixels, stride, (UiRect){empty_box.x + 24, empty_box.y + 92, empty_box.width - 48, 32},
                         fitted, 20, UI_INK);
        draw_wrapped_text_centered(pixels, stride, empty_box.x + empty_box.width / 2, empty_box.y + 148,
                                   ptc_ui_text(PTC_UI_T_PASSCODE_EMPTY_DESC), 14,
                                   empty_box.width - 64, 21, 3, UI_MUTED);
    } else {
        for (i = 0; i < model->passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
            const PtcDailyPasscode *item = &model->passcodes.items[i];
            UiRect card = to_uirect(ptc_ui_passcode_row_rect((int)i));
            bool focused = nav_active && model->selected_index == 15 + (int)i;
            bool used = model->passcode_used_today[i];
            bool effective = ptc_passcode_is_effective_on_day(item, model->day_index > 0 ? model->day_index : 1u);
            const char *badge;
            uint32_t bg, fg, bd;
            if (!item->enabled) {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_DISABLED);
                bg = UI_PAGE; fg = UI_MUTED; bd = UI_BORDER;
            } else if (!effective) {
                badge = ptc_ui_text(model->day_index < item->start_day_index
                    ? PTC_UI_T_PASSCODE_STATUS_PENDING : PTC_UI_T_PASSCODE_STATUS_EXPIRED);
                bg = UI_WARNING_SOFT; fg = UI_WARNING_TEXT; bd = UI_WARNING_BORDER;
            } else if (used) {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_USED);
                bg = UI_PAGE; fg = UI_MUTED; bd = UI_BORDER;
            } else {
                badge = ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_READY);
                bg = UI_SUCCESS_SOFT; fg = UI_SUCCESS; bd = UI_SUCCESS_BORDER;
            }
            fill_round_rect(pixels, stride, card, 12, focused ? UI_ACCENT_SOFT : UI_RAISED);
            draw_rect_outline(pixels, stride, card, 12, focused ? 2 : 1, focused ? UI_ACCENT : UI_BORDER);

            int bw = measure_text(badge, 11) + 16;
            if (bw > 112) bw = 112;
            UiRect bpill = {card.x + card.width - 10 - bw, card.y + 10, bw, 22};
            fill_round_rect(pixels, stride, bpill, 11, bg);
            draw_rect_outline(pixels, stride, bpill, 11, 1, bd);
            fit_text(fitted, sizeof(fitted), badge, 11, bpill.width - 10);
            draw_text_center(pixels, stride, bpill, fitted, 11, fg);

            const char *label = item->label[0] ? item->label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED);
            fit_text(fitted, sizeof(fitted), label, 15, bpill.x - (card.x + 12) - 8);
            draw_text_bold(pixels, stride, card.x + 12, card.y + 27, fitted, 15,
                           item->enabled ? UI_INK : UI_MUTED);

            char masked[24];
            char validity[48];
            format_masked_passcode(item->code, model->passcodes_revealed, masked, sizeof(masked));
            format_passcode_validity(item, validity, sizeof(validity));
            snprintf(buf, sizeof(buf), "%s  +%um  %s", masked, (unsigned)item->minutes, validity);
            fit_text(fitted, sizeof(fitted), buf, 12, card.width - 24);
            draw_text(pixels, stride, card.x + 12, card.y + 58, fitted, 12,
                      item->enabled ? UI_MUTED : UI_DISABLED);
        }
    }

    draw_line(pixels, stride, right.x + 24, right.y + 414, right.x + right.width - 24, right.y + 414, 1, UI_BORDER);
    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_FOOTER_HINT), 12, right.width - 48);
    draw_text(pixels, stride, right.x + 24, right.y + 442, fitted, 12, UI_MUTED);
}

static void draw_editor_row_box(uint32_t *pixels, uint32_t stride, PtcUiRect r,
                                const char *label, const char *value, bool focused, bool disabled)
{
    UiRect box = to_uirect(r);
    char fitted[160];
    fill_round_rect(pixels, stride, box, 12, focused ? UI_ACCENT_SOFT : UI_RAISED);
    draw_rect_outline(pixels, stride, box, 12, focused ? 2 : 1,
                      disabled ? UI_BORDER : (focused ? UI_ACCENT : UI_CONTROL));
    fit_text(fitted, sizeof(fitted), label, 13, 210);
    draw_text(pixels, stride, box.x + 16, box.y + box.height / 2 + 5, fitted, 13,
              disabled ? UI_DISABLED : UI_MUTED);
    fit_text(fitted, sizeof(fitted), value, 16, box.width - 240);
    int vw = measure_text(fitted, 16);
    draw_text_bold(pixels, stride, box.x + box.width - 16 - vw, box.y + box.height / 2 + 6,
                   fitted, 16, disabled ? UI_DISABLED : (focused ? UI_ACCENT : UI_INK));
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
    UiRect dialog;
    char buf[128];
    char fitted[160];
    uint16_t year;
    uint8_t month, day;
    int i;
    int f = model->passcode_editor_field;
    draw_dialog_shell(pixels, stride, model, &dialog, 860, 580);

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

    for (i = 0; i < 5; ++i) {
        bool selected = model->passcode_validity_preset == i;
        UiRect pr = to_uirect(ptc_ui_passcode_editor_preset_rect(i));
        fill_round_rect(pixels, stride, pr, 10, selected ? UI_ACCENT : UI_PAGE);
        draw_rect_outline(pixels, stride, pr, 10, (f == 3 && selected) ? 2 : 1,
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
        fit_text(fitted, sizeof(fitted), buf, 14, note.width - 24);
        draw_text_center(pixels, stride, note, fitted, 14, UI_MUTED);
    }

    draw_editor_row_box(
        pixels, stride, ptc_ui_passcode_editor_field_rect(5),
        ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_ENABLED),
        ptc_ui_text(model->passcode_draft.enabled ? PTC_UI_T_ENABLED : PTC_UI_T_DISABLED_2),
        f == 5, false);

    if (model->passcode_editor_error[0]) {
        fit_text(fitted, sizeof(fitted), model->passcode_editor_error, 14, dialog.width - 80);
        draw_text(pixels, stride, dialog.x + 40, dialog.y + 502, fitted, 14, UI_DANGER);
    } else {
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EDITOR_HINT), 13, dialog.width - 80);
        draw_text(pixels, stride, dialog.x + 40, dialog.y + 502, fitted, 13, UI_MUTED);
    }

    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay),
                       ptc_ui_text(PTC_UI_T_B_BACK), UI_RAISED, UI_INK, true);
    draw_candidate_button(pixels, stride, ptc_ui_confirm_rect(model->overlay),
                          ptc_ui_text(PTC_UI_T_PASSCODE_SAVE_BTN),
                          UI_ACCENT, UI_ON_ACCENT, false, model->waiting);
}
