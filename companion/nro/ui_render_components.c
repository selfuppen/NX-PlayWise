#include "ui_render_internal.h"

static PtcUiRect touch_target;
static int64_t touch_until_ms;

void ptc_ui_note_touch(PtcUiRect target)
{
    touch_target = target;
    touch_until_ms = target.w > 0 && target.h > 0 ? ptc_ui_anim_now_ms() + 100 : 0;
}

bool ui_key_held(char key)
{
#ifdef __SWITCH__
    extern PadState *g_active_pad;
    if (!g_active_pad) return false;
    uint64_t held = padGetButtons(g_active_pad);
    if (key == 'A') return (held & HidNpadButton_A) != 0;
    if (key == 'B') return (held & HidNpadButton_B) != 0;
    if (key == 'Y') return (held & HidNpadButton_Y) != 0;
#else
    (void)key;
#endif
    return false;
}

uint32_t ui_control_fill(UiRect rect, uint32_t fill, bool pressed)
{
    if (touch_target.x == rect.x && touch_target.y == rect.y &&
        touch_target.w == rect.width && touch_target.h == rect.height &&
        ptc_ui_anim_now_ms() < touch_until_ms) {
        pressed = true;
        g_render_animation_active = true;
    }
    if (!pressed) return fill;
    /* Convert the packed pixel back to RGB before applying the small luminance shift. */
    uint32_t rgb = pack_rgb(resolve_color(fill)) & 0xffffffu;
    return UI_RGB(ui_mix_rgb(rgb, UI_BLENDED(text_primary), 4));
}

void draw_control_surface(uint32_t *pixels, uint32_t stride, UiRect rect, int radius,
                          uint32_t fill, uint32_t border, bool focused, bool disabled)
{
    if (disabled) {
        fill_round_rect(pixels, stride, rect, radius, UI_RAISED);
    } else {
        if (!focused && fill == UI_SURFACE) draw_card_shadow(pixels, stride, rect, radius);
        uint32_t top = ui_control_fill(rect, fill, focused && ui_key_held('A'));
        if (fill == UI_SURFACE && top == fill) {
            uint32_t edge = ui_mix_rgb(UI_BLENDED(surface), UI_BLENDED(surface_raised), 22);
            fill_round_rect_gradient(pixels, stride, rect, radius, top, UI_RGB(edge));
        } else {
            fill_round_rect(pixels, stride, rect, radius, top);
        }
    }
    if (focused) draw_focus_ring(pixels, stride, rect, radius);
    else draw_rect_outline(pixels, stride, rect, radius, 1, disabled ? UI_BORDER : border);
}

int ui_leading_width(int available, int trailing_width, int gap)
{
    int width = available - (trailing_width > 0 ? trailing_width + gap : 0);
    return width > 0 ? width : 0;
}

void format_duration(int minutes, char *out, size_t out_size)
{
    if (minutes < 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_UNAVAILABLE));
        return;
    }
    if (minutes < 60) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_D_MIN), minutes);
    } else if (minutes % 60 == 0) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_D_HR), minutes / 60);
    } else {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_D_HR_D_MIN), minutes / 60, minutes % 60);
    }
}

uint32_t time_state_accent(bool available, bool unlimited, int minutes)
{
    if (!available) return UI_WARNING;
    if (unlimited) return UI_SUCCESS;
    if (minutes <= 0) return UI_DANGER;
    if (minutes <= 15) return UI_WARNING;
    return UI_SUCCESS;
}

void draw_time_state_card(
    uint32_t *pixels,
    uint32_t stride,
    UiRect rect,
    const char *label,
    const char *value,
    uint32_t accent)
{
    int label_size = 18;
    int value_size = 23;
    while (label_size > 16 && measure_text(label, label_size) > rect.width - 16) --label_size;
    while (value_size > 17 && measure_text(value, value_size) > rect.width - 16) --value_size;
    fill_round_rect(pixels, stride, rect, 12, UI_RAISED);
    draw_text_center(pixels, stride, (UiRect){rect.x + 8, rect.y + 10, rect.width - 16, 26}, label, label_size, UI_MUTED);
    draw_text_center(pixels, stride, (UiRect){rect.x + 8, rect.y + 38, rect.width - 16, 38}, value, value_size, accent);
}

void format_status_age(const PtcUiModel *model, char *out, size_t out_size)
{
    ptc_ui_format_status_age(model, ptc_ui_render_now(), out, out_size);
}

uint32_t status_age_color(const PtcUiModel *model)
{
    if (model->waiting) return UI_RGB(UI_BLENDED(warning));
    return UI_RGB(ptc_ui_status_is_fresh(model, ptc_ui_render_now())
        ? UI_BLENDED(text_secondary) : UI_BLENDED(warning));
}

const char *ui_rule_source_label(const char *source)
{
    if (!source || !source[0]) return ptc_ui_text(PTC_UI_T_PENDING_REFRESH);
    if (strcmp(source, "today_override") == 0) return ptc_ui_text(PTC_UI_T_RULE_TODAY);
    if (strcmp(source, "scheduled_override") == 0) return ptc_ui_text(PTC_UI_T_RULE_SCHEDULED);
    if (strcmp(source, "statutory_holiday") == 0) return ptc_ui_text(PTC_UI_T_RULE_HOLIDAY);
    if (strcmp(source, "makeup_workday") == 0) return ptc_ui_text(PTC_UI_T_RULE_MAKEUP);
    return ptc_ui_text(PTC_UI_T_RULE_WEEKLY);
}


void draw_plan_card(uint32_t *pixels, uint32_t stride, UiRect card, bool focused)
{
    draw_control_surface(pixels, stride, card, 16, focused ? UI_ACCENT_SOFT : UI_SURFACE,
                         UI_BORDER, focused, false);
}

void draw_toggle_switch(
    uint32_t *pixels,
    uint32_t stride,
    UiRect rect,
    bool is_on,
    bool selected,
    bool disabled,
    const char *on_label,
    const char *off_label)
{
    int radius = rect.height / 2;
    uint32_t bg_color = disabled ? UI_BORDER :
                       (is_on ? UI_SUCCESS : UI_BORDER);
    uint32_t knob_color = disabled ? UI_RAISED : UI_SURFACE;
    int knob_size = rect.height - 6;
    int off_x = rect.x + 3;
    int on_x = rect.x + rect.width - 3 - knob_size;
    /* 滑块按切换时刻缓动；首帧或预览直接落位（单调用点，矩形即身份）。 */
    float slide_t = 1.0f;
    int knob_x;
#ifndef PTC_UI_PREVIEW_ANIM_CLOCK_MS
    static UiRect memo_rect = {0, 0, 0, 0};
    static bool memo_is_on = false;
    static int64_t memo_changed_ms = 0;
    if (memo_rect.x != rect.x || memo_rect.y != rect.y || memo_rect.width != rect.width) {
        memo_rect = rect;
        memo_is_on = is_on;
        memo_changed_ms = 0;
    } else if (memo_is_on != is_on) {
        memo_is_on = is_on;
        memo_changed_ms = ptc_ui_anim_now_ms();
    }
    if (memo_changed_ms != 0) {
        slide_t = ui_ease_out((float)(ptc_ui_anim_now_ms() - memo_changed_ms) / 120.0f);
        if (slide_t >= 1.0f) memo_changed_ms = 0;
        else g_render_animation_active = true;
    }
#endif
    knob_x = off_x + (int)((float)(on_x - off_x) * (is_on ? slide_t : 1.0f - slide_t));
    int knob_y = rect.y + 3;

    if (!disabled) bg_color = ui_control_fill(rect, bg_color, selected && ui_key_held('A'));
    fill_round_rect(pixels, stride, rect, radius, bg_color);
    if (selected && !disabled) draw_focus_ring(pixels, stride, rect, radius);
    fill_round_rect(pixels, stride, (UiRect){knob_x, knob_y, knob_size, knob_size}, knob_size / 2, knob_color);

    if (on_label && off_label) {
        const char *label = is_on ? on_label : off_label;
        uint32_t text_color = is_on ? UI_ON_ACCENT : UI_MUTED;
        int label_x = is_on ? (rect.x + 12) : (rect.x + knob_size + 8);
        draw_text(pixels, stride, label_x, rect.y + rect.height / 2 + 5, label, 15, text_color);
    }
}

void draw_transition_arrow(
    uint32_t *pixels, uint32_t stride, int cx, int cy, uint32_t color)
{
    draw_line(pixels, stride, cx - 9, cy, cx + 8, cy, 2, color);
    draw_line(pixels, stride, cx + 8, cy, cx + 3, cy - 5, 2, color);
    draw_line(pixels, stride, cx + 8, cy, cx + 3, cy + 5, 2, color);
}

void draw_quota_metric_card(
    uint32_t *pixels, uint32_t stride, UiRect rect,
    const char *label, const char *source_badge,
    const char *value, const char *formula, uint32_t accent)
{
    fill_round_rect(pixels, stride, rect, 12, UI_RAISED);
    draw_rect_outline(pixels, stride, rect, 12, 1, UI_BORDER);

    int top_y = rect.y + 10;
    if (source_badge && source_badge[0]) {
        char title_line[96];
        char loc_label[64];
        char loc_badge[64];
        const char *l = ptc_ui_localize(label ? label : "", loc_label, sizeof(loc_label));
        const char *b = ptc_ui_localize(source_badge, loc_badge, sizeof(loc_badge));
        snprintf(title_line, sizeof(title_line), "%s (%s)", l, b);
        int title_size = 14;
        while (title_size > 11 && measure_text(title_line, title_size) > rect.width - 16) --title_size;
        draw_text_center(pixels, stride, (UiRect){rect.x + 8, top_y, rect.width - 16, 20},
                         title_line, title_size, UI_MUTED);
    } else {
        int title_size = 15;
        while (title_size > 11 && measure_text(label, title_size) > rect.width - 16) --title_size;
        draw_text_center(pixels, stride, (UiRect){rect.x + 8, top_y, rect.width - 16, 20},
                         label, title_size, UI_MUTED);
    }

    int mid_y = rect.y + 32;
    int val_size = 23;
    while (val_size > 17 && measure_text(value, val_size) > rect.width - 16) --val_size;
    draw_text_center(pixels, stride, (UiRect){rect.x + 8, mid_y, rect.width - 16, 32},
                     value, val_size, accent);

    if (formula && formula[0]) {
        int bot_y = rect.y + rect.height - 24;
        char fitted_formula[96];
        fit_text(fitted_formula, sizeof(fitted_formula), formula, 12, rect.width - 16);
        draw_text_center(pixels, stride, (UiRect){rect.x + 8, bot_y, rect.width - 16, 18},
                         fitted_formula, 12, UI_MUTED);
    }
}

void draw_quota_transition_detailed(
    uint32_t *pixels,
    uint32_t stride,
    UiRect rect,
    const char *before_label,
    const char *before_source,
    const char *before_value,
    const char *before_formula,
    uint32_t before_accent,
    const char *after_label,
    const char *after_source,
    const char *after_value,
    const char *after_formula,
    uint32_t after_accent)
{
    int arrow_width = rect.width >= 500 ? 52 : 34;
    int card_width = (rect.width - arrow_width) / 2;
    UiRect before = {rect.x, rect.y, card_width, rect.height};
    UiRect after = {rect.x + card_width + arrow_width, rect.y,
                    rect.width - card_width - arrow_width, rect.height};
    draw_quota_metric_card(pixels, stride, before, before_label, before_source,
                           before_value, before_formula, before_accent);
    draw_transition_arrow(pixels, stride,
        before.x + before.width + arrow_width / 2,
        rect.y + rect.height / 2, UI_MUTED);
    draw_quota_metric_card(pixels, stride, after, after_label, after_source,
                           after_value, after_formula, after_accent);
}

void draw_remaining_transition(
    uint32_t *pixels,
    uint32_t stride,
    UiRect rect,
    const char *before_label,
    const char *before_value,
    uint32_t before_accent,
    const char *after_label,
    const char *after_value,
    uint32_t after_accent)
{
    draw_quota_transition_detailed(pixels, stride, rect,
        before_label, NULL, before_value, NULL, before_accent,
        after_label, NULL, after_value, NULL, after_accent);
}

void draw_unchanged_quota_card(
    uint32_t *pixels, uint32_t stride, UiRect rect, const char *reason)
{
    char fitted[192];
    fill_round_rect(pixels, stride, rect, 16, UI_RAISED);
    draw_rect_outline(pixels, stride, rect, 16, 1, UI_BORDER);
    draw_text(pixels, stride, rect.x + 18, rect.y + 30, ptc_ui_text(PTC_UI_T_THE_QUOTA_REMAINS_UNCHANGED_TODAY), 17, UI_INK);
    fit_text(fitted, sizeof(fitted), reason, 14, rect.width - 36);
    draw_text(pixels, stride, rect.x + 18, rect.y + 58, fitted, 14, UI_MUTED);
}

void draw_redeem_step_bar(
    uint32_t *pixels, uint32_t stride, UiRect area, int active_step)
{
    static const PtcUiTextId STEP_KEYS[3] = {
        PTC_UI_T_REDEEM_STEP_1,
        PTC_UI_T_REDEEM_STEP_2,
        PTC_UI_T_REDEEM_STEP_3
    };
    const int arrow_w = 24;
    int pill_w = (area.width - arrow_w * 2) / 3;
    if (pill_w < 96) pill_w = 96;
    for (int i = 0; i < 3; ++i) {
        UiRect pill = {area.x + i * (pill_w + arrow_w), area.y, pill_w, area.height};
        bool current = (i == active_step);
        bool done = (i < active_step);
        uint32_t bg = current ? UI_ACCENT : (done ? UI_SUCCESS_SOFT : UI_RAISED);
        uint32_t bd = current ? UI_ACCENT : (done ? UI_SUCCESS_BORDER : UI_BORDER);
        uint32_t fg = current ? UI_ON_ACCENT : (done ? UI_SUCCESS : UI_MUTED);
        char fitted[64];
        fill_round_rect(pixels, stride, pill, 10, bg);
        draw_rect_outline(pixels, stride, pill, 10, 1, bd);
        fit_text(fitted, sizeof(fitted), ptc_ui_text(STEP_KEYS[i]), 13, pill.width - 14);
        draw_text_center(pixels, stride, pill, fitted, 13, fg);
        if (i < 2) {
            draw_text_center(pixels, stride,
                             (UiRect){pill.x + pill.width, area.y, arrow_w, area.height},
                             ">", 14, done ? UI_SUCCESS : UI_MUTED);
        }
    }
}
