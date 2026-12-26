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
        draw_control_surface(pixels, stride, hist, 10, hist_focus ? UI_ACCENT_SOFT : UI_RAISED,
                             UI_CONTROL, hist_focus, false);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_USAGE_HISTORY), 14, hist.width - 16);
        draw_text_center(pixels, stride, hist, fitted, 14, hist_focus ? UI_ACCENT : UI_INK);

        UiRect rev = to_uirect(ptc_ui_passcode_action_rect(0));
        bool rev_focus = nav_active && model->selected_index == 13;
        draw_control_surface(pixels, stride, rev, 10, rev_focus ? UI_ACCENT_SOFT : UI_RAISED,
                             UI_CONTROL, rev_focus, false);
        fit_text(fitted, sizeof(fitted),
            ptc_ui_text(model->passcodes_revealed ? PTC_UI_T_PASSCODE_HIDE_BTN : PTC_UI_T_PASSCODE_REVEAL_BTN),
            14, rev.width - 16);
        draw_text_center(pixels, stride, rev, fitted, 14, rev_focus ? UI_ACCENT : UI_INK);

        UiRect add = to_uirect(ptc_ui_passcode_action_rect(1));
        bool add_disabled = model->passcodes.count >= PTC_PASSCODE_MAX_COUNT || model->waiting;
        bool add_focus = nav_active && model->selected_index == 14;
        draw_control_surface(pixels, stride, add, 10, add_disabled ? UI_RAISED : UI_ACCENT,
                             add_disabled ? UI_BORDER : UI_ACCENT, add_focus && !add_disabled, add_disabled);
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
            draw_control_surface(pixels, stride, card, 12, focused ? UI_ACCENT_SOFT : UI_RAISED,
                                 UI_BORDER, focused, false);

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

static void draw_editor_group_header(uint32_t *pixels, uint32_t stride,
                                     int x, int y, int step_num, const char *title, int max_w)
{
    char num_buf[4];
    char fitted[128];
    UiRect badge = {x, y, 18, 18};
    fill_round_rect(pixels, stride, badge, 9, UI_ACCENT);
    snprintf(num_buf, sizeof(num_buf), "%d", step_num);
    draw_text_center(pixels, stride, badge, num_buf, 11, UI_ON_ACCENT);
    fit_text(fitted, sizeof(fitted), title, 12, max_w - 26);
    draw_text_bold(pixels, stride, x + 25, y + 13, fitted, 12, UI_ACCENT);
}

static void draw_editor_field_box(uint32_t *pixels, uint32_t stride, PtcUiRect r,
                                  const char *label, const char *value,
                                  bool focused, bool disabled, bool mono)
{
    UiRect box = to_uirect(r);
    char fitted[160];
    int label_w;
    int val_max_w;
    draw_control_surface(pixels, stride, box, 10,
                         focused ? UI_ACCENT_SOFT : UI_PAGE,
                         disabled ? UI_BORDER : (focused ? UI_ACCENT : UI_BORDER),
                         focused && !disabled, disabled);
    label_w = measure_text(label, 12);
    if (label_w > box.width / 2 - 10) label_w = box.width / 2 - 10;
    fit_text(fitted, sizeof(fitted), label, 12, label_w);
    draw_text(pixels, stride, box.x + 12, box.y + box.height / 2 + 4, fitted, 12,
              disabled ? UI_DISABLED : (focused ? UI_ACCENT : UI_MUTED));
    val_max_w = box.width - label_w - 30;
    if (val_max_w < 30) val_max_w = 30;
    fit_text(fitted, sizeof(fitted), value, mono ? 15 : 14, val_max_w);
    int vw = measure_text(fitted, mono ? 15 : 14);
    draw_text_bold(pixels, stride, box.x + box.width - 12 - vw, box.y + box.height / 2 + 5,
                   fitted, mono ? 15 : 14,
                   disabled ? UI_DISABLED : (focused ? UI_ACCENT : UI_INK));
}

static void draw_editor_seg_track(uint32_t *pixels, uint32_t stride,
                                  int label_x, PtcUiRect track_r,
                                  const char *row_label, bool row_focused,
                                  int count, int selected_idx,
                                  const PtcUiTextId *labels,
                                  PtcUiRect (*rect_fn)(int))
{
    UiRect track = to_uirect(track_r);
    char fitted[96];
    int label_max_w = track.x - label_x - 8;
    int i;
    fit_text(fitted, sizeof(fitted), row_label, 12, label_max_w);
    draw_text_bold(pixels, stride, label_x, track.y + track.height / 2 + 4, fitted, 12,
                   row_focused ? UI_ACCENT : UI_MUTED);

    draw_control_surface(pixels, stride, track, 10,
                         row_focused ? UI_ACCENT_SOFT : UI_PAGE,
                         row_focused ? UI_ACCENT : UI_BORDER,
                         row_focused, false);

    if (row_focused) {
        draw_text_center(pixels, stride, (UiRect){track.x + 2, track.y, 16, track.height},
                         "<", 11, UI_ACCENT);
        draw_text_center(pixels, stride, (UiRect){track.x + track.width - 18, track.y, 16, track.height},
                         ">", 11, UI_ACCENT);
    }

    for (i = 0; i < count; ++i) {
        UiRect btn = to_uirect(rect_fn(i));
        bool sel = (i == selected_idx);
        if (sel) {
            fill_round_rect(pixels, stride, btn, 7, UI_ACCENT);
        }
        fit_text(fitted, sizeof(fitted), ptc_ui_text(labels[i]), 12, btn.width - 6);
        draw_text_center(pixels, stride, btn, fitted, 12, sel ? UI_ON_ACCENT : UI_INK);
    }
}

static void build_human_rule_summary(const PtcDailyPasscode *draft, int validity_preset,
                                     char *out, size_t out_size)
{
    char freq_buf[128];
    char meta_buf[160];
    char date_buf[64];
    const char *day_txt;
    uint8_t max_uses = draft->max_uses ? draft->max_uses : 1u;
    switch (draft->period_kind) {
    case PTC_PASSCODE_PERIOD_WEEKLY:
        snprintf(freq_buf, sizeof(freq_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_WEEKLY_FMT), (unsigned)max_uses);
        break;
    case PTC_PASSCODE_PERIOD_MONTHLY:
        snprintf(freq_buf, sizeof(freq_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_MONTHLY_FMT), (unsigned)max_uses);
        break;
    case PTC_PASSCODE_PERIOD_INTERVAL:
        snprintf(freq_buf, sizeof(freq_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_INTERVAL_FMT),
                 (unsigned)(draft->interval_days >= 2u ? draft->interval_days : 2u), (unsigned)max_uses);
        break;
    case PTC_PASSCODE_PERIOD_TOTAL:
        snprintf(freq_buf, sizeof(freq_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_TOTAL_FMT), (unsigned)max_uses);
        break;
    default:
        snprintf(freq_buf, sizeof(freq_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_DAILY_FMT), (unsigned)max_uses);
        break;
    }
    if (draft->day_filter == PTC_PASSCODE_DAYS_WEEKDAY) {
        day_txt = ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_DAYS_WEEKDAY);
    } else if (draft->day_filter == PTC_PASSCODE_DAYS_WEEKEND) {
        day_txt = ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_DAYS_WEEKEND);
    } else {
        day_txt = ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_DAYS_ANY);
    }
    if (draft->end_day_index == 0u || validity_preset == 0) {
        snprintf(date_buf, sizeof(date_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_VALID_FOREVER));
    } else {
        uint16_t y1, y2; uint8_t m1, d1, m2, d2;
        if (ptc_date_from_day_index(draft->start_day_index, &y1, &m1, &d1) &&
            ptc_date_from_day_index(draft->end_day_index, &y2, &m2, &d2)) {
            snprintf(date_buf, sizeof(date_buf), "%02u/%02u-%02u/%02u",
                     (unsigned)m1, (unsigned)d1, (unsigned)m2, (unsigned)d2);
        } else {
            snprintf(date_buf, sizeof(date_buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_VALID_CUSTOM));
        }
    }
    snprintf(meta_buf, sizeof(meta_buf), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_META_FMT),
             freq_buf, day_txt, (unsigned)draft->minutes, date_buf,
             ptc_ui_text(draft->enabled ? PTC_UI_T_PASSCODE_BADGE_ENABLE_NOW : PTC_UI_T_PASSCODE_BADGE_PAUSED));
    snprintf(out, out_size, "%s", meta_buf);
}

static int draw_mini_tag(uint32_t *pixels, uint32_t stride, int x, int y, int max_x,
                         const char *text, uint32_t bg, uint32_t fg)
{
    char fitted[48];
    int avail = max_x - x;
    int tw;
    if (avail < 36) return x;
    fit_text(fitted, sizeof(fitted), text, 11, avail - 12);
    tw = measure_text(fitted, 11) + 14;
    if (tw > avail) tw = avail;
    UiRect pill = {x, y, tw, 22};
    fill_round_rect(pixels, stride, pill, 6, bg);
    draw_text_center(pixels, stride, pill, fitted, 11, fg);
    return x + tw + 6;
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
    static const uint16_t MINUTE_PRESETS[3] = {15u, 30u, 60u};
    UiRect dialog;
    PtcUiModel shell_model = *model;
    char buf[256];
    char fitted[192];
    uint16_t year;
    uint8_t month, day;
    int i;
    int f = model->passcode_editor_field;
    const PtcDailyPasscode *draft = &model->passcode_draft;
    bool is_interval = (draft->period_kind == PTC_PASSCODE_PERIOD_INTERVAL);
    bool is_custom_range = (model->passcode_validity_preset == 4);
    bool is_edit = (draft->id != 0u);
    int lx, cw, rx, rw, ix;

    const char *dlg_title = model->overlay_title[0]
        ? model->overlay_title
        : ptc_ui_text(is_edit ? PTC_UI_T_PASSCODE_EDIT_TITLE : PTC_UI_T_PASSCODE_NEW_TITLE);

    shell_model.overlay_title[0] = '\0';
    shell_model.overlay_body[0] = '\0';
    draw_dialog_shell(pixels, stride, &shell_model, &dialog, 1060, 636);

    lx = dialog.x + 26;
    cw = 636;
    ix = lx + 12;
    rx = lx + cw + 18;
    rw = dialog.width - 52 - cw - 18;

    /* Compact title + subtitle + top-right live status badge */
    {
        const char *st_txt = ptc_ui_text(draft->enabled ? PTC_UI_T_PASSCODE_BADGE_ENABLE_NOW : PTC_UI_T_PASSCODE_BADGE_PAUSED);
        int sw = measure_text(st_txt, 12) + 22;
        if (sw > 220) sw = 220;
        UiRect st_pill = {dialog.x + dialog.width - 26 - sw, dialog.y + 22, sw, 26};
        fill_round_rect(pixels, stride, st_pill, 13, draft->enabled ? UI_SUCCESS_SOFT : UI_RAISED);
        draw_rect_outline(pixels, stride, st_pill, 13, 1, draft->enabled ? UI_SUCCESS_BORDER : UI_BORDER);
        fit_text(fitted, sizeof(fitted), st_txt, 12, st_pill.width - 12);
        draw_text_center(pixels, stride, st_pill, fitted, 12, draft->enabled ? UI_SUCCESS : UI_MUTED);

        fit_text(fitted, sizeof(fitted), dlg_title, 22, st_pill.x - lx - 12);
        draw_text_bold(pixels, stride, lx, dialog.y + 42, fitted, 22, UI_INK);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EDITOR_SUB), 12,
                 st_pill.x - lx - 12);
        draw_text(pixels, stride, lx, dialog.y + 59, fitted, 12, UI_MUTED);
        draw_line(pixels, stride, lx, dialog.y + 67, dialog.x + dialog.width - 26, dialog.y + 67, 1, UI_BORDER);
    }

    /* ================= Left Column: 3 Structured Groups ================= */
    /* Group 1: Code & Single-Use Duration */
    UiRect g1 = {lx, dialog.y + 74, cw, 166};
    fill_round_rect(pixels, stride, g1, 12, UI_RAISED);
    draw_rect_outline(pixels, stride, g1, 12, 1, UI_BORDER);
    draw_editor_group_header(pixels, stride, ix, g1.y + 7, 1, ptc_ui_text(PTC_UI_T_PASSCODE_GROUP_1), cw - 24);

    draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(0),
                          ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_LABEL),
                          draft->label[0] ? draft->label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED),
                          f == 0, false, false);

    if (ptc_passcode_code_valid(draft->code)) {
        snprintf(buf, sizeof(buf), "%.4s %.4s", draft->code, draft->code + 4);
    } else {
        snprintf(buf, sizeof(buf), "---- ----");
    }
    draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(1),
                          ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_CODE), buf, f == 1, false, true);
    {
        UiRect rnd = to_uirect(ptc_ui_passcode_editor_field_rect(6));
        draw_control_surface(pixels, stride, rnd, 10, f == 6 ? UI_ACCENT_SOFT : UI_SURFACE,
                             f == 6 ? UI_ACCENT : UI_CONTROL, f == 6, false);
        draw_button_label(pixels, stride, rnd, ptc_ui_text(PTC_UI_T_PASSCODE_RANDOM_SHORT), 14, UI_ACCENT);
    }

    /* Minutes row with 3 quick presets + Custom */
    {
        PtcUiRect mrow = ptc_ui_passcode_editor_field_rect(2);
        bool m_focus = (f == 2);
        bool matched = false;
        int label_max_w = mrow.x - ix - 8;
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_MINUTES), 12, label_max_w);
        draw_text_bold(pixels, stride, ix, mrow.y + mrow.h / 2 + 4, fitted, 12,
                       m_focus ? UI_ACCENT : UI_MUTED);
        if (m_focus) {
            draw_focus_ring(pixels, stride, to_uirect(mrow), 9);
        }
        for (i = 0; i < 3; ++i) {
            UiRect chip = to_uirect(ptc_ui_passcode_editor_minute_chip_rect(i));
            bool active = (draft->minutes == MINUTE_PRESETS[i]);
            if (active) matched = true;
            snprintf(buf, sizeof(buf), "+%u", (unsigned)MINUTE_PRESETS[i]);
            char mtxt[32];
            snprintf(mtxt, sizeof(mtxt), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)MINUTE_PRESETS[i]);
            fill_round_rect(pixels, stride, chip, 8, active ? UI_ACCENT : UI_PAGE);
            draw_rect_outline(pixels, stride, chip, 8, 1, active ? UI_ACCENT : UI_BORDER);
            fit_text(fitted, sizeof(fitted), mtxt, 12, chip.width - 8);
            draw_text_center(pixels, stride, chip, fitted, 12, active ? UI_ON_ACCENT : UI_INK);
        }
        {
            UiRect custom_chip = to_uirect(ptc_ui_passcode_editor_minute_chip_rect(3));
            bool custom_active = !matched;
            if (custom_active) {
                snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)draft->minutes);
            } else {
                snprintf(buf, sizeof(buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_CUSTOM_DURATION));
            }
            fill_round_rect(pixels, stride, custom_chip, 8, custom_active ? UI_ACCENT : UI_PAGE);
            draw_rect_outline(pixels, stride, custom_chip, 8, 1, custom_active ? UI_ACCENT : UI_ACCENT);
            fit_text(fitted, sizeof(fitted), buf, 12, custom_chip.width - 8);
            draw_text_center(pixels, stride, custom_chip, fitted, 12,
                             custom_active ? UI_ON_ACCENT : UI_ACCENT);
        }
    }

    /* Group 2: Period & Day Filter */
    UiRect g2 = {lx, dialog.y + 250, cw, 168};
    fill_round_rect(pixels, stride, g2, 12, UI_RAISED);
    draw_rect_outline(pixels, stride, g2, 12, 1, UI_BORDER);
    draw_editor_group_header(pixels, stride, ix, g2.y + 7, 2, ptc_ui_text(PTC_UI_T_PASSCODE_GROUP_2), cw - 24);

    draw_editor_seg_track(pixels, stride, ix, ptc_ui_passcode_editor_field_rect(8),
                          ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_PERIOD), f == 8,
                          5, (int)draft->period_kind, PERIOD_LABELS,
                          ptc_ui_passcode_editor_period_rect);

    snprintf(buf, sizeof(buf), "%u", (unsigned)(draft->max_uses ? draft->max_uses : 1u));
    draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(9),
                          ptc_ui_text(draft->period_kind == PTC_PASSCODE_PERIOD_TOTAL
                                      ? PTC_UI_T_PASSCODE_FIELD_TOTAL_USES
                                      : PTC_UI_T_PASSCODE_FIELD_MAX_USES),
                          buf, f == 9, false, false);
    if (is_interval) {
        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_PASSCODE_INTERVAL_FMT),
                 (unsigned)(draft->interval_days >= 2u ? draft->interval_days : 2u));
        draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(10),
                              ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_INTERVAL), buf, f == 10, false, false);
    } else {
        UiRect info_box = to_uirect(ptc_ui_passcode_editor_field_rect(10));
        PtcUiTextId reset_id = draft->period_kind == PTC_PASSCODE_PERIOD_WEEKLY ? PTC_UI_T_PASSCODE_RESET_WEEKLY
            : (draft->period_kind == PTC_PASSCODE_PERIOD_MONTHLY ? PTC_UI_T_PASSCODE_RESET_MONTHLY
            : (draft->period_kind == PTC_PASSCODE_PERIOD_TOTAL ? PTC_UI_T_PASSCODE_RESET_TOTAL
            : PTC_UI_T_PASSCODE_RESET_DAILY));
        fill_round_rect(pixels, stride, info_box, 10, UI_SURFACE);
        draw_rect_outline(pixels, stride, info_box, 10, 1, UI_BORDER);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(reset_id), 11, info_box.width - 18);
        draw_text_center(pixels, stride, info_box, fitted, 11, UI_MUTED);
    }

    draw_editor_seg_track(pixels, stride, ix, ptc_ui_passcode_editor_field_rect(11),
                          ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_DAY_FILTER), f == 11,
                          3, (int)draft->day_filter, DAY_LABELS,
                          ptc_ui_passcode_editor_day_filter_rect);

    /* Group 3: Validity & Enable Switch */
    UiRect g3 = {lx, dialog.y + 428, cw, 158};
    fill_round_rect(pixels, stride, g3, 12, UI_RAISED);
    draw_rect_outline(pixels, stride, g3, 12, 1, UI_BORDER);
    draw_editor_group_header(pixels, stride, ix, g3.y + 7, 3, ptc_ui_text(PTC_UI_T_PASSCODE_GROUP_3), cw - 24);

    draw_editor_seg_track(pixels, stride, ix, ptc_ui_passcode_editor_field_rect(3),
                          ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_VALIDITY), f == 3,
                          5, model->passcode_validity_preset, PRESET_LABELS,
                          ptc_ui_passcode_editor_preset_rect);

    if (is_custom_range) {
        if (ptc_date_from_day_index(draft->start_day_index, &year, &month, &day)) {
            snprintf(buf, sizeof(buf), "%04u-%02u-%02u", (unsigned)year, (unsigned)month, (unsigned)day);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(4),
                              ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_START), buf, f == 4, false, false);
        uint32_t span = draft->end_day_index >= draft->start_day_index
            ? (uint32_t)draft->end_day_index - draft->start_day_index + 1u : 1u;
        snprintf(buf, sizeof(buf), ptc_ui_text(PTC_UI_T_U_DAYS), (unsigned)span);
        draw_editor_field_box(pixels, stride, ptc_ui_passcode_editor_field_rect(7),
                              ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_DAYS), buf, f == 7, false, false);
    } else {
        UiRect note = to_uirect(ptc_ui_passcode_editor_field_rect(4));
        note.width = cw - 24;
        fill_round_rect(pixels, stride, note, 9, UI_SURFACE);
        draw_rect_outline(pixels, stride, note, 9, 1, UI_BORDER);
        if (draft->end_day_index == 0u) {
            snprintf(buf, sizeof(buf), "%s", ptc_ui_text(PTC_UI_T_PASSCODE_FOREVER_NOTE));
        } else if (ptc_date_from_day_index(draft->start_day_index, &year, &month, &day)) {
            uint16_t y2; uint8_t m2, d2;
            (void)ptc_date_from_day_index(draft->end_day_index, &y2, &m2, &d2);
            snprintf(buf, sizeof(buf), "%04u-%02u-%02u ~ %04u-%02u-%02u",
                     (unsigned)year, (unsigned)month, (unsigned)day,
                     (unsigned)y2, (unsigned)m2, (unsigned)d2);
        } else {
            buf[0] = '\0';
        }
        fit_text(fitted, sizeof(fitted), buf, 12, note.width - 20);
        draw_text_center(pixels, stride, note, fitted, 12, UI_MUTED);
    }

    /* Field 5: Enabled toggle row with standard switch */
    {
        UiRect er = to_uirect(ptc_ui_passcode_editor_field_rect(5));
        bool e_focus = (f == 5);
        draw_control_surface(pixels, stride, er, 9, e_focus ? UI_ACCENT_SOFT : UI_PAGE,
                             e_focus ? UI_ACCENT : UI_BORDER, e_focus, false);
        UiRect toggle = {er.x + er.width - 62, er.y + (er.height - 24) / 2, 50, 24};
        const char *st = ptc_ui_text(draft->enabled ? PTC_UI_T_ENABLED : PTC_UI_T_DISABLED_2);
        int stw = measure_text(st, 12);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_ENABLE_TOGGLE), 12,
                 toggle.x - stw - er.x - 28);
        draw_text_bold(pixels, stride, er.x + 12, er.y + er.height / 2 + 4, fitted, 12,
                       e_focus ? UI_ACCENT : UI_INK);
        draw_text(pixels, stride, toggle.x - stw - 10, er.y + er.height / 2 + 4, st, 12,
                  draft->enabled ? UI_SUCCESS : UI_MUTED);
        draw_toggle_switch(pixels, stride, toggle, draft->enabled, e_focus, false, NULL, NULL);
    }

    /* ================= Right Column: Live Card Preview + Summary + Actions ================= */
    {
        UiRect prev_panel = {rx, dialog.y + 74, rw, 166};
        fill_round_rect(pixels, stride, prev_panel, 12, UI_RAISED);
        draw_rect_outline(pixels, stride, prev_panel, 12, 1, UI_BORDER);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_PREVIEW_TITLE), 11, rw - 28);
        draw_text_bold(pixels, stride, prev_panel.x + 14, prev_panel.y + 21, fitted, 11, UI_MUTED);

        UiRect ticket = {prev_panel.x + 12, prev_panel.y + 30, rw - 24, 122};
        fill_round_rect(pixels, stride, ticket, 11, UI_SURFACE);
        draw_rect_outline(pixels, stride, ticket, 11, 1, draft->enabled ? UI_ACCENT : UI_BORDER);

        const char *badge = draft->enabled ? ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_READY)
                                           : ptc_ui_text(PTC_UI_T_PASSCODE_STATUS_DISABLED);
        int bw = measure_text(badge, 10) + 14;
        if (bw > 110) bw = 110;
        UiRect bpill = {ticket.x + ticket.width - 10 - bw, ticket.y + 10, bw, 20};
        fill_round_rect(pixels, stride, bpill, 10, draft->enabled ? UI_SUCCESS_SOFT : UI_PAGE);
        draw_rect_outline(pixels, stride, bpill, 10, 1, draft->enabled ? UI_SUCCESS_BORDER : UI_BORDER);
        fit_text(fitted, sizeof(fitted), badge, 10, bpill.width - 8);
        draw_text_center(pixels, stride, bpill, fitted, 10, draft->enabled ? UI_SUCCESS : UI_MUTED);

        const char *lbl = draft->label[0] ? draft->label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED);
        fit_text(fitted, sizeof(fitted), lbl, 14, bpill.x - ticket.x - 20);
        draw_text_bold(pixels, stride, ticket.x + 12, ticket.y + 24, fitted, 14,
                       draft->enabled ? UI_INK : UI_MUTED);

        if (ptc_passcode_code_valid(draft->code)) {
            snprintf(buf, sizeof(buf), "%.4s %.4s", draft->code, draft->code + 4);
        } else {
            snprintf(buf, sizeof(buf), "---- ----");
        }
        draw_text_bold(pixels, stride, ticket.x + 12, ticket.y + 68, buf, 28,
                       draft->enabled ? UI_ACCENT : UI_MUTED);

        int tx = ticket.x + 12;
        int max_tx = ticket.x + ticket.width - 10;
        char t_min[24], t_per[48], t_val[48];
        snprintf(t_min, sizeof(t_min), "+%u%s", (unsigned)draft->minutes, "m");
        tx = draw_mini_tag(pixels, stride, tx, ticket.y + 88, max_tx, t_min, UI_ACCENT_SOFT, UI_ACCENT);
        format_passcode_period_summary(draft, t_per, sizeof(t_per));
        tx = draw_mini_tag(pixels, stride, tx, ticket.y + 88, max_tx, t_per, UI_RAISED, UI_INK);
        format_passcode_validity(draft, t_val, sizeof(t_val));
        (void)draw_mini_tag(pixels, stride, tx, ticket.y + 88, max_tx, t_val, UI_PAGE, UI_MUTED);
    }

    {
        UiRect sum_panel = {rx, dialog.y + 250, rw, 224};
        fill_round_rect(pixels, stride, sum_panel, 12, UI_ACCENT_SOFT);
        draw_rect_outline(pixels, stride, sum_panel, 12, 1, UI_ACCENT);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_SUMMARY_TITLE), 12, rw - 28);
        draw_text_bold(pixels, stride, sum_panel.x + 14, sum_panel.y + 24, fitted, 12, UI_ACCENT);
        build_human_rule_summary(draft, model->passcode_validity_preset, buf, sizeof(buf));
        draw_wrapped_text(pixels, stride, sum_panel.x + 14, sum_panel.y + 52, buf, 13,
                          rw - 28, 21, 5, UI_INK);
        draw_line(pixels, stride, sum_panel.x + 14, sum_panel.y + 162,
                  sum_panel.x + rw - 14, sum_panel.y + 162, 1, UI_BORDER);
        draw_wrapped_text(pixels, stride, sum_panel.x + 14, sum_panel.y + 184,
                          ptc_ui_text(PTC_UI_T_PASSCODE_TIP_LINE), 11, rw - 28, 16, 2, UI_MUTED);
    }

    if (is_edit) {
        draw_candidate_button(pixels, stride, ptc_ui_passcode_editor_delete_rect(),
                              ptc_ui_text(PTC_UI_T_PASSCODE_DELETE_BTN),
                              UI_DANGER_SOFT, UI_DANGER, f == 12, model->waiting);
    }

    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay),
                       ptc_ui_text(PTC_UI_T_B_BACK), UI_RAISED, UI_INK, true);
    draw_candidate_button(pixels, stride, ptc_ui_confirm_rect(model->overlay),
                          ptc_ui_text(PTC_UI_T_PASSCODE_SAVE_BTN),
                          UI_ACCENT, UI_ON_ACCENT, f == 13, model->waiting);

    /* Footer hint or error */
    if (model->passcode_editor_error[0]) {
        fit_text(fitted, sizeof(fitted), model->passcode_editor_error, 12, dialog.width - 52);
        draw_text_bold(pixels, stride, lx, dialog.y + 616, fitted, 12, UI_DANGER);
    } else {
        fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_PASSCODE_EDITOR_HINT), 12, dialog.width - 52);
        draw_text(pixels, stride, lx, dialog.y + 616, fitted, 12, UI_MUTED);
    }
}
