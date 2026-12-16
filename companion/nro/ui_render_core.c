#include "ui_render_internal.h"

UiRuntime g_ui;
const PtcUiPalette *g_palette;
PtcUiThemeView g_theme = {
    .preference = PTC_UI_THEME_SYSTEM,
    .style = PTC_UI_THEME_STYLE_SLATE,
    .resolved = PTC_UI_RESOLVED_LIGHT,
    .palette = NULL,
    .system_theme_available = false
};

int64_t ptc_ui_render_now(void)
{
#ifdef PTC_UI_PREVIEW_WALL_TIME
    return PTC_UI_PREVIEW_WALL_TIME;
#else
    return (int64_t)time(NULL);
#endif
}

uint16_t ptc_ui_render_minute_of_day(int64_t now)
{
#ifdef PTC_UI_PREVIEW_MINUTE_OF_DAY
    (void)now;
    /* Match the fixed 08:16 clock shown in host preview headers. */
    return PTC_UI_PREVIEW_MINUTE_OF_DAY;
#else
    time_t clock_value = (time_t)now;
    struct tm *local = localtime(&clock_value);
    return local ? (uint16_t)(local->tm_hour * 60 + local->tm_min) : 0;
#endif
}


void ptc_ui_render_policy_status(const PtcUiModel *model, PtcPolicyStatus *out)
{
    int day = -1, second = -1;
#ifdef PTC_UI_PREVIEW_MINUTE_OF_DAY
    day = model ? model->day_index : -1;
    second = PTC_UI_PREVIEW_MINUTE_OF_DAY * 60;
#else
    (void)ptc_policy_local_clock(ptc_ui_render_now(), &day, &second);
#endif
    ptc_ui_project_policy_status(model, ptc_ui_render_now(), day, second, out);
}

uint32_t policy_display_color(PtcPolicyDisplayState state)
{
    switch (state) {
    case PTC_POLICY_ACTIVE: return UI_DANGER;
    case PTC_POLICY_PENDING:
    case PTC_POLICY_WAITING:
    case PTC_POLICY_EXHAUSTED: return UI_WARNING;
    case PTC_POLICY_SKIPPED:
    case PTC_POLICY_WAIVED: return UI_SUCCESS;
    case PTC_POLICY_AVAILABLE:
    case PTC_POLICY_TV_ONLY: return UI_ACCENT;
    default: return UI_MUTED;
    }
}

bool is_docked_mode(void)
{
#if defined(__SWITCH__) && !defined(PLAYWISE_EDEN)
    return appletGetOperationMode() == AppletOperationMode_Console;
#else
    return false;
#endif
}

void draw_header_limited(uint32_t *pixels, uint32_t stride, const char *title,
                         const char *subtitle, int max_subtitle_width)
{
    fill_round_rect(pixels, stride, (UiRect){54, 25, 48, 48}, 16, UI_ACCENT);
    fill_round_rect(pixels, stride, (UiRect){87, 24, 12, 12}, 6, UI_CORAL);
    draw_line(pixels, stride, 65, 49, 79, 49, 3, UI_ON_ACCENT);
    draw_line(pixels, stride, 72, 42, 72, 56, 3, UI_ON_ACCENT);
    draw_circle_outline(pixels, stride, 90, 44, 3, 3, UI_ON_ACCENT);
    draw_circle_outline(pixels, stride, 86, 55, 3, 3, UI_ON_ACCENT);
    draw_text(pixels, stride, 124, 49, title, 30, UI_INK);
    char fitted_sub[256];
    fit_text(fitted_sub, sizeof(fitted_sub), subtitle, 18,
             max_subtitle_width > 0 ? max_subtitle_width : 615);
    draw_text(pixels, stride, 124, 77, fitted_sub, 18, UI_MUTED);
}

void draw_header(uint32_t *pixels, uint32_t stride, const char *title, const char *subtitle)
{
    draw_header_limited(pixels, stride, title, subtitle, 615);
}

void draw_update_badge(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    if (ptc_ui_update_badge_visible(model)) {
        UiRect update = to_uirect(ptc_ui_update_badge_rect(model));
        char label[64];
        fill_round_rect(pixels, stride, update, 6, UI_ACCENT_SOFT);
        draw_rect_outline(pixels, stride, update, 6, 1, UI_ACCENT);
        fit_text(label, sizeof(label), ptc_ui_text(PTC_UI_T_UPDATE_BADGE), 12, update.width - 32);
        int label_x = update.x + update.width - 8 - measure_text(label, 12);
        int icon_x = label_x - 13;
        draw_line(pixels, stride, icon_x, update.y + 5, icon_x, update.y + 11, 1, UI_ACCENT);
        draw_line(pixels, stride, icon_x - 3, update.y + 8, icon_x, update.y + 11, 1, UI_ACCENT);
        draw_line(pixels, stride, icon_x, update.y + 11, icon_x + 3, update.y + 8, 1, UI_ACCENT);
        draw_line(pixels, stride, icon_x - 4, update.y + 14, icon_x + 4, update.y + 14, 1, UI_ACCENT);
        draw_text(pixels, stride, label_x, update.y + 14, label, 12, UI_ACCENT);
        return;
    }
    if (!ptc_ui_update_checking_hint_visible(model)) return;
    PtcUiRect bar = ptc_ui_time_status_bar_for_model(model);
    int max_w = bar.x - 16 - 124;
    if (max_w < 128) max_w = 128;
    const char *raw = ptc_ui_text(model->update_exit_pending
        ? PTC_UI_T_EXITING_CANCEL_UPDATE_CHECK : PTC_UI_T_UPDATE_CHECKING_BG_HINT);
    char label[96];
    fit_text(label, sizeof(label), raw, 12, max_w - 28);
    int pill_w = measure_text(label, 12) + 28;
    if (pill_w > max_w) pill_w = max_w;
    UiRect pill = {124, 80, pill_w, 20};
    bool exiting = model->update_exit_pending;
    fill_round_rect(pixels, stride, pill, 6, exiting ? UI_WARNING_SOFT : UI_SURFACE);
    draw_rect_outline(pixels, stride, pill, 6, 1, exiting ? UI_WARNING_BORDER : UI_BORDER);
    fill_round_rect(pixels, stride, (UiRect){pill.x + 8, pill.y + 7, 6, 6}, 3, exiting ? UI_WARNING : UI_ACCENT);
    draw_text(pixels, stride, pill.x + 20, pill.y + 14, label, 12, exiting ? UI_WARNING_TEXT : UI_MUTED);
}

uint32_t time_projection_color(PtcUiTimeState state)
{
    switch (state) {
    case PTC_UI_TIME_NORMAL: return UI_SUCCESS;
    case PTC_UI_TIME_REMINDER: return UI_WARNING;
    case PTC_UI_TIME_DANGER:
    case PTC_UI_TIME_EXHAUSTED:
    case PTC_UI_TIME_DISABLED:
    case PTC_UI_TIME_PROTECTION: return UI_DANGER;
    case PTC_UI_TIME_UNLIMITED: return UI_ACCENT;
    case PTC_UI_TIME_RECOVERY:
    case PTC_UI_TIME_TEMPORARY_UNLOCK:
    case PTC_UI_TIME_WAITING: return UI_WARNING;
    default: return UI_MUTED;
    }
}

typedef struct {
    const char *label;
    uint32_t color;
    uint32_t bg_color;
} UiActiveRuleBadge;

static UiActiveRuleBadge get_active_rule_badge(const PtcUiModel *model)
{
    UiActiveRuleBadge badge;
    if (model->bedtime_active && !model->bedtime_skipped) {
        badge.label = ptc_ui_text(PTC_UI_T_BEDTIME_RESTRICTIONS);
        badge.color = UI_DANGER;
        badge.bg_color = UI_DANGER_SOFT;
        return badge;
    }
    if (model->school_status.current.active) {
        badge.label = ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE);
        badge.color = UI_DANGER;
        badge.bg_color = UI_DANGER_SOFT;
        return badge;
    }
    if (!model->status_loaded) {
        badge.label = ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED);
        badge.color = UI_MUTED;
        badge.bg_color = UI_PAGE;
        return badge;
    }
    if (strcmp(model->rule_source, "today_override") == 0) {
        badge.label = ptc_ui_text(PTC_UI_T_TODAY_S_ADJUSTMENT);
        badge.color = UI_ACCENT;
        badge.bg_color = UI_ACCENT_SOFT;
    } else if (strcmp(model->rule_source, "scheduled_override") == 0) {
        badge.label = ptc_ui_text(PTC_UI_T_SPECIFIED_DATE_QUOTA);
        badge.color = UI_ACCENT;
        badge.bg_color = UI_ACCENT_SOFT;
    } else if (strcmp(model->rule_source, "statutory_holiday") == 0) {
        badge.label = ptc_ui_text(PTC_UI_T_LEGAL_HOLIDAYS);
        badge.color = UI_SUCCESS;
        badge.bg_color = UI_SUCCESS_SOFT;
    } else if (strcmp(model->rule_source, "makeup_workday") == 0) {
        badge.label = ptc_ui_text(PTC_UI_T_COMPENSATION_WORK);
        badge.color = UI_SUCCESS;
        badge.bg_color = UI_SUCCESS_SOFT;
    } else {
        badge.label = ptc_ui_text(PTC_UI_T_RULE_WEEKLY);
        badge.color = UI_ACCENT;
        badge.bg_color = UI_ACCENT_SOFT;
    }
    return badge;
}

void draw_time_status_bar(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    PtcUiTimeProjection status;
    UiRect box = to_uirect(ptc_ui_time_status_bar_for_model(model));
    char fitted_fresh[64];
    bool show_eye_cycle = model && model->eye_care_policy.enabled;
    uint32_t color;
    UiActiveRuleBadge badge;

    int64_t now = ptc_ui_render_now();
    bool needs_refresh = ptc_ui_status_needs_refresh(model, now);
    bool refresh_failed = ptc_ui_status_refresh_failed(model);

    ptc_ui_project_time_status(model, now, &status);
    bool show_bedtime = model && (model->bedtime_policy.enabled || model->bedtime_status_enabled);
    bool show_school = model && (model->school_policy.enabled || model->school_status.enabled || model->school_status.current.active);
    bool show_schedule = show_bedtime || show_school;
    bool show_dock = model && (model->dock_policy.force_docked || model->dock_policy.undocked_limit_enabled);
    bool show_policy = show_schedule || show_dock;
    color = time_projection_color(status.state);
    badge = get_active_rule_badge(model);
    if (!ptc_ui_status_is_fresh(model, now)) {
        badge.label = ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED);
        badge.color = UI_MUTED;
        badge.bg_color = UI_PAGE;
    }

    fill_round_rect(pixels, stride, box, 12, UI_SURFACE);
    draw_rect_outline(pixels, stride, box, 12, needs_refresh ? 2 : 1,
        needs_refresh ? (refresh_failed ? UI_DANGER_BORDER : UI_WARNING_BORDER) : UI_BORDER);

    /* Reserve the measured data age independently of the software update entry. */
    fit_text(fitted_fresh, sizeof(fitted_fresh), status.freshness_text, 12, 110);
    int fresh_w = measure_text(fitted_fresh, 12);
    int fresh_pill_w = fresh_w + 26;
    UiRect fresh_pill = {box.x + box.width - 10 - fresh_pill_w, box.y + 6, fresh_pill_w, 20};
    int fresh_x = needs_refresh ? (fresh_pill.x + 18) : (box.x + box.width - 14 - fresh_w);
    bool compact_dot = ptc_ui_time_status_compact(model);
    uint32_t dot_color = refresh_failed ? UI_DANGER :
        (model->waiting || !ptc_ui_status_is_fresh(model, now) ? UI_WARNING : UI_SUCCESS);

    /* --- 第一层：时钟、日期星期、生效规则胶囊徽章、数据时效 --- */
    /* 1. 时钟显示 (突出粗体) */
    draw_text_bold(pixels, stride, box.x + 14, box.y + 21, status.clock_text, 16, UI_INK);
    int clock_w = measure_text(status.clock_text, 16);

    /* 2. 微细竖向分隔线 */
    int div_x = box.x + 14 + clock_w + 9;
    draw_line(pixels, stride, div_x, box.y + 10, div_x, box.y + 22, 1, UI_BORDER);

    /* 3. 日期与星期显示 */
    int date_x = div_x + 9;
    draw_text(pixels, stride, date_x, box.y + 21, status.date_text, 13, UI_MUTED);
    int date_w = measure_text(status.date_text, 13);

    /* 4. 当前生效规则胶囊徽章 (随日期动态自适应排版) */
    int badge_text_w = measure_text(badge.label, 11);
    int pill_w = badge_text_w + 22;
    if (pill_w < 64) pill_w = 64;
    UiRect pill = {date_x + date_w + 10, box.y + 7, pill_w, 19};
    int right_limit = needs_refresh ? (fresh_pill.x - 8) : (fresh_x - (compact_dot ? 18 : 8));
    if (pill.x + pill.width > right_limit && pill.width > 50) {
        pill.width = right_limit - pill.x;
    }
    fill_round_rect(pixels, stride, pill, 5, badge.bg_color);
    draw_rect_outline(pixels, stride, pill, 5, 1, badge.color);
    fill_round_rect(pixels, stride, (UiRect){pill.x + 6, pill.y + 6, 5, 5}, 2, badge.color);
    char fitted_badge[64];
    int max_badge_w = pill.width - 20;
    if (max_badge_w < 10) max_badge_w = 10;
    fit_text(fitted_badge, sizeof(fitted_badge), badge.label, 11, max_badge_w);
    draw_text(pixels, stride, pill.x + 15, box.y + 21, fitted_badge, 11, badge.color);

    /* 4b. 屏幕形态胶囊徽章 (电视模式 / 掌机桌面) */
    if (model && model->dock_available && ptc_ui_status_is_fresh(model, now)) {
        bool is_tv = (strcmp(model->operation_mode, "docked") == 0);
        bool is_undocked = (strcmp(model->operation_mode, "undocked") == 0);
        const char *m_label = is_tv ? ptc_ui_text(PTC_UI_T_DOCK_TV_BADGE) :
            (is_undocked ? ptc_ui_text(PTC_UI_T_DOCK_HANDHELD_BADGE) : NULL);
        if (m_label) {
            uint32_t m_color = is_tv ? UI_SUCCESS : (model->dock_restriction_active ? UI_DANGER : UI_ACCENT);
            uint32_t m_bg = is_tv ? UI_SUCCESS_SOFT : (model->dock_restriction_active ? UI_DANGER_SOFT : UI_ACCENT_SOFT);
            int m_tw = measure_text(m_label, 11);
            int m_pw = m_tw + 16;
            if (m_pw < 48) m_pw = 48;
            UiRect m_rect = {pill.x + pill.width + 8, box.y + 7, m_pw, 19};
            if (m_rect.x + m_rect.width <= right_limit) {
                fill_round_rect(pixels, stride, m_rect, 5, m_bg);
                draw_rect_outline(pixels, stride, m_rect, 5, 1, m_color);
                draw_text_center(pixels, stride, m_rect, m_label, 11, m_color);
            }
        }
    }

    /* 5. 数据更新时效 (待刷新时升级为语义软底胶囊 + 状态圆点) */
    if (needs_refresh) {
        fill_round_rect(pixels, stride, fresh_pill, 10, refresh_failed ? UI_DANGER_SOFT : UI_WARNING_SOFT);
        draw_rect_outline(pixels, stride, fresh_pill, 10, 1, refresh_failed ? UI_DANGER_BORDER : UI_WARNING_BORDER);
        fill_round_rect(pixels, stride, (UiRect){fresh_pill.x + 7, fresh_pill.y + 7, 6, 6}, 3, dot_color);
        draw_text_bold(pixels, stride, fresh_x, box.y + 20, fitted_fresh, 12,
            refresh_failed ? UI_DANGER : UI_WARNING_TEXT);
    } else {
        if (compact_dot) {
            fill_round_rect(pixels, stride, (UiRect){fresh_x - 11, box.y + 14, 6, 6}, 3, dot_color);
        }
        draw_text(pixels, stride, fresh_x, box.y + 21, fitted_fresh, 12,
            compact_dot && dot_color != UI_SUCCESS ? dot_color : UI_MUTED);
    }

    if (model->demo_secret_enabled) {
        const char *label = ptc_ui_text(PTC_UI_T_DEMO);
        int width = measure_text(label, 11) + 14;
        UiRect dbadge = {box.x + box.width - 14 - width, box.y + 27, width, 18};
        fill_round_rect(pixels, stride, dbadge, 5, UI_DANGER_SOFT);
        draw_text_center(pixels, stride, dbadge, label, 11, UI_DANGER);
    }
    if (ptc_ui_time_status_compact(model)) return;

    /* --- 第二层：核心游玩额度状态 (前缀次级色与数值高亮加粗) 与 演示模式徽章 --- */
    const char *pfx_zh = ptc_ui_text(PTC_UI_T_ALSO_AVAILABLE_TO_PLAY_TODAY);
    const char *pfx_en = "Available today: ";
    bool is_pfx_zh = strncmp(status.remaining_text, pfx_zh, strlen(pfx_zh)) == 0;
    bool is_pfx_en = strncmp(status.remaining_text, pfx_en, strlen(pfx_en)) == 0;
    int demo_width = model->demo_secret_enabled ? measure_text(ptc_ui_text(PTC_UI_T_DEMO), 11) + 14 : 0;
    int rem_max_w = ui_leading_width(box.width - 28, demo_width, 8);
    if (is_pfx_zh || is_pfx_en) {
        const char *pfx = is_pfx_zh ? pfx_zh : pfx_en;
        size_t pfx_len = strlen(pfx);
        char fitted_rem[64];
        const char *val = status.remaining_text + pfx_len;
        char fitted_prefix[96];
        fit_text(fitted_rem, sizeof(fitted_rem), val, 15, rem_max_w - 1);
        int prefix_width = ui_leading_width(rem_max_w - 1, measure_text(fitted_rem, 15), 0);
        fit_text(fitted_prefix, sizeof(fitted_prefix), pfx, 15, prefix_width);
        int pfx_w = measure_text(fitted_prefix, 15);
        draw_text(pixels, stride, box.x + 14, box.y + 43, fitted_prefix, 15, UI_MUTED);
        draw_text_bold(pixels, stride, box.x + 14 + pfx_w, box.y + 43, fitted_rem, 15, color);
    } else {
        char fitted_rem[64];
        fit_text(fitted_rem, sizeof(fitted_rem), status.remaining_text, 15, rem_max_w);
        draw_text_bold(pixels, stride, box.x + 14, box.y + 43, fitted_rem, 15, color);
    }

    /* --- 第三层：全宽精致圆角额度进度槽 (置于卡片下沿基线) --- */
    if (show_eye_cycle) {
        char cycle[128], fitted_cycle[128];
        ptc_ui_format_eye_care_cycle(model, ptc_ui_render_now(), cycle, sizeof(cycle));
        fit_text(fitted_cycle, sizeof(fitted_cycle), cycle, 11, box.width - 28);
        draw_text(pixels, stride, box.x + 14, box.y + 61, fitted_cycle, 11,
                  strcmp(model->eye_care_phase, "resting") == 0 ? UI_DANGER : UI_ACCENT);
    }
    if (show_policy) {
        PtcPolicyStatus policies;
        ptc_ui_render_policy_status(model, &policies);
        int width = box.width - 28;
        int column_width = show_schedule && show_dock ? (width - 10) / 2 : width;
        int text_y = box.y + (show_eye_cycle ? 77 : 61);
        int column_x = box.x + 14;
        for (int index = 0; index < 2; ++index) {
            if ((index == 0 && !show_schedule) || (index == 1 && !show_dock)) continue;
            char text[256], fitted[256];
            uint32_t col;
            if (index == 0) {
                bool fresh = ptc_ui_status_is_fresh(model, now);
                if (fresh && model->school_status.current.active && !(model->bedtime_active && !model->bedtime_skipped)) {
                    unsigned end = model->school_status.current.end_minute;
                    char end_msg[96];
                    snprintf(end_msg, sizeof(end_msg), ptc_ui_text(PTC_UI_T_SCHOOL_END), end / 60u, end % 60u);
                    snprintf(text, sizeof(text), "%s: %s", ptc_ui_text(PTC_UI_T_SCHOOL_TITLE), end_msg);
                    col = UI_DANGER;
                } else if (!show_bedtime && show_school) {
                    char sch_msg[96];
                    if (!fresh) {
                        snprintf(sch_msg, sizeof(sch_msg), "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM));
                        col = UI_MUTED;
                    } else if (model->school_status.skipped.active) {
                        unsigned st = model->school_status.skipped.start_minute;
                        unsigned ed = model->school_status.skipped.end_minute;
                        snprintf(sch_msg, sizeof(sch_msg), ptc_ui_text(PTC_UI_T_SCHOOL_SKIPPED_FMT),
                                 st / 60u, st % 60u, ed / 60u, ed % 60u);
                        col = UI_SUCCESS;
                    } else if (model->school_status.next.active) {
                        unsigned st = model->school_status.next.start_minute;
                        unsigned ed = model->school_status.next.end_minute;
                        snprintf(sch_msg, sizeof(sch_msg), ptc_ui_text(PTC_UI_T_SCHOOL_NEXT_FMT),
                                 st / 60u, st % 60u, ed / 60u, ed % 60u);
                        col = UI_ACCENT;
                    } else {
                        snprintf(sch_msg, sizeof(sch_msg), "%s", ptc_ui_text(PTC_UI_T_SCHOOL_TODAY_NONE));
                        col = UI_MUTED;
                    }
                    snprintf(text, sizeof(text), "%s: %s", ptc_ui_text(PTC_UI_T_SCHOOL_TITLE), sch_msg);
                } else {
                    snprintf(text, sizeof(text), "%s: %s", ptc_ui_text(PTC_UI_T_POLICY_BED_LABEL), policies.bedtime.compact);
                    col = policy_display_color(policies.bedtime.state);
                }
            } else {
                snprintf(text, sizeof(text), "%s: %s", ptc_ui_text(PTC_UI_T_POLICY_DOCK_LABEL), policies.dock.compact);
                col = policy_display_color(policies.dock.state);
            }
            fit_text(fitted, sizeof(fitted), text, 11, column_width);
            draw_text(pixels, stride, column_x, text_y, fitted, 11, col);
            column_x += column_width + 10;
        }
    }
    UiRect track = {box.x + 14, box.y + (show_eye_cycle ? 69 : 53) + (show_policy ? 16 : 0), box.width - 28, 5};
    fill_round_rect(pixels, stride, track, 2, UI_RAISED);
    if (status.progress_available && status.progress_per_mille > 0) {
        int width = track.width * status.progress_per_mille / 1000;
        if (width < 4) width = 4;
        if (width > track.width) width = track.width;
        fill_round_rect(pixels, stride, (UiRect){track.x, track.y, width, track.height}, 2, color);
    }
}

static void draw_single_key_glyph(uint32_t *pixels, uint32_t stride, int x, int y, int size, const char *key_str, bool disabled)
{
    int d = size;
    int r = d / 2;
    uint32_t bg_col;
    uint32_t border_col;
    uint32_t fg_col;

    if (disabled) {
        bg_col = UI_RAISED;
        border_col = UI_BORDER;
        fg_col = UI_DISABLED;
    } else {
        bg_col = UI_KEY_GLYPH_BG;
        border_col = UI_KEY_GLYPH_BORDER;
        fg_col = UI_INK;
    }
    fill_round_rect(pixels, stride, (UiRect){x, y, d, d}, r, bg_col);
    draw_rect_outline(pixels, stride, (UiRect){x, y, d, d}, r, 1, border_col);

    if (strcmp(key_str, "+") == 0) {
        int cx = x + r, cy = y + r;
        draw_line(pixels, stride, cx - 4, cy, cx + 4, cy, 2, fg_col);
        draw_line(pixels, stride, cx, cy - 4, cx, cy + 4, 2, fg_col);
    } else if (strcmp(key_str, "-") == 0) {
        int cx = x + r, cy = y + r;
        draw_line(pixels, stride, cx - 4, cy, cx + 4, cy, 2, fg_col);
    } else {
        draw_text_center(pixels, stride, (UiRect){x, y, d, d}, key_str, 14, fg_col);
    }
}

void draw_shoulder_key_glyph(uint32_t *pixels, uint32_t stride, int x, int y, int width, int height, const char *key_str, bool disabled)
{
    uint32_t bg_col;
    uint32_t border_col;
    uint32_t fg_col;

    if (disabled) {
        bg_col = UI_RAISED;
        border_col = UI_BORDER;
        fg_col = UI_DISABLED;
    } else {
        bg_col = UI_KEY_GLYPH_BG;
        border_col = UI_KEY_GLYPH_BORDER;
        fg_col = UI_INK;
    }
    fill_round_rect(pixels, stride, (UiRect){x, y, width, height}, 5, bg_col);
    draw_rect_outline(pixels, stride, (UiRect){x, y, width, height}, 5, 1, border_col);
    draw_text_center(pixels, stride, (UiRect){x, y, width, height}, key_str, 13, fg_col);
}

void draw_arrow_glyph(uint32_t *pixels, uint32_t stride, int cx, int cy, bool up, uint32_t color)
{
    int h = 5;
    for (int dy = 0; dy <= h; ++dy) {
        int span = up ? dy : (h - dy);
        int y = up ? (cy - h / 2 + dy) : (cy - h / 2 + dy);
        draw_line(pixels, stride, cx - span, y, cx + span, y, 1, color);
    }
}

void draw_r_stick_axis_glyph(uint32_t *pixels, uint32_t stride, int x, int y, int size, bool vertical, int dir)
{
    int r = size / 2;
    int cx = x + r;
    int cy = y + r;
    uint32_t bg_col = UI_KEY_GLYPH_BG;
    uint32_t border_col = UI_KEY_GLYPH_BORDER;
    uint32_t fg_col = UI_INK;

    fill_round_rect(pixels, stride, (UiRect){x, y, size, size}, r, bg_col);
    draw_rect_outline(pixels, stride, (UiRect){x, y, size, size}, r, 1, border_col);

    if (vertical) {
        int offset_y = dir > 0 ? -1 : (dir < 0 ? 1 : 0);
        draw_text_center(pixels, stride, (UiRect){x, y + offset_y, size, size}, "R", 12, fg_col);
        draw_line(pixels, stride, cx, y - 4, cx, y - 2, 1, dir > 0 ? UI_ACCENT : UI_MUTED);
        draw_line(pixels, stride, cx, y + size + 2, cx, y + size + 4, 1, dir < 0 ? UI_ACCENT : UI_MUTED);
    } else {
        int offset_x = dir > 0 ? 1 : (dir < 0 ? -1 : 0);
        draw_text_center(pixels, stride, (UiRect){x + offset_x, y, size, size}, "R", 12, fg_col);
        draw_line(pixels, stride, x - 4, cy, x - 2, cy, 1, dir < 0 ? UI_ACCENT : UI_MUTED);
        draw_line(pixels, stride, x + size + 2, cy, x + size + 4, cy, 1, dir > 0 ? UI_ACCENT : UI_MUTED);
    }
}

void draw_r_stick_glyph(uint32_t *pixels, uint32_t stride, int x, int y, int size, int dir)
{
    draw_r_stick_axis_glyph(pixels, stride, x, y, size, true, dir);
}

void draw_button_label(uint32_t *pixels, uint32_t stride, UiRect box, const char *label, int size, uint32_t color)
{
    char localized[512];
    if (!label || !*label) return;
    label = ptc_ui_localize(label, localized, sizeof(localized));

    bool disabled = (color == UI_DISABLED);

    /* 匹配复合肩键 "L/R  " 或 "L/R " */
    if (strncmp(label, "L/R  ", 5) == 0 || strncmp(label, "L/R ", 4) == 0) {
        const char *rest = strncmp(label, "L/R  ", 5) == 0 ? label + 5 : label + 4;
        int slash_w = measure_text("/", 14);
        int key_w = 24 + 4 + slash_w + 4 + 24 + 8;
        int cur_size = size;
        int rest_w = measure_text(rest, cur_size);
        int total_w = key_w + rest_w;
        while (total_w > box.width - 8 && cur_size > 11) {
            cur_size--;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        char fitted_rest[128];
        if (total_w > box.width - 6) {
            fit_text(fitted_rest, sizeof(fitted_rest), rest, cur_size, box.width - key_w - 6);
            rest = fitted_rest;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        int start_x = box.x + (box.width - total_w) / 2;
        if (start_x < box.x + 2) start_x = box.x + 2;
        int gly_y = box.y + (box.height - 20) / 2;
        int baseline = box.y + (box.height + cur_size - 4) / 2;

        draw_shoulder_key_glyph(pixels, stride, start_x, gly_y, 24, 20, "L", disabled);
        draw_text(pixels, stride, start_x + 28, baseline, "/", 14, color);
        draw_shoulder_key_glyph(pixels, stride, start_x + 28 + slash_w + 4, gly_y, 24, 20, "R", disabled);
        draw_text(pixels, stride, start_x + key_w, baseline, rest, cur_size, color);
        return;
    }

    /* 匹配单肩键 "ZL  ", "ZR  " 或 "ZL ", "ZR " */
    if ((strncmp(label, "ZL", 2) == 0 || strncmp(label, "ZR", 2) == 0) && label[2] == ' ') {
        char key_buf[4];
        memcpy(key_buf, label, 2);
        key_buf[2] = '\0';
        int pfx_len = (label[3] == ' ') ? 4 : 3;
        const char *rest = label + pfx_len;
        int key_w = 32 + 8;
        int cur_size = size;
        int rest_w = measure_text(rest, cur_size);
        int total_w = key_w + rest_w;
        while (total_w > box.width - 8 && cur_size > 11) {
            cur_size--;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        char fitted_rest[128];
        if (total_w > box.width - 6) {
            fit_text(fitted_rest, sizeof(fitted_rest), rest, cur_size, box.width - key_w - 6);
            rest = fitted_rest;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        int start_x = box.x + (box.width - total_w) / 2;
        if (start_x < box.x + 2) start_x = box.x + 2;
        int gly_y = box.y + (box.height - 20) / 2;
        int baseline = box.y + (box.height + cur_size - 4) / 2;

        draw_shoulder_key_glyph(pixels, stride, start_x, gly_y, 32, 20, key_buf, disabled);
        draw_text(pixels, stride, start_x + key_w, baseline, rest, cur_size, color);
        return;
    }

    /* 匹配单肩键 "L  ", "R  " 或 "L ", "R " */
    if ((label[0] == 'L' || label[0] == 'R') && label[1] == ' ') {
        char key_buf[2] = {label[0], '\0'};
        int pfx_len = (label[2] == ' ') ? 3 : 2;
        const char *rest = label + pfx_len;
        int key_w = 24 + 8;
        int cur_size = size;
        int rest_w = measure_text(rest, cur_size);
        int total_w = key_w + rest_w;
        while (total_w > box.width - 8 && cur_size > 11) {
            cur_size--;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        char fitted_rest[128];
        if (total_w > box.width - 6) {
            fit_text(fitted_rest, sizeof(fitted_rest), rest, cur_size, box.width - key_w - 6);
            rest = fitted_rest;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        int start_x = box.x + (box.width - total_w) / 2;
        if (start_x < box.x + 2) start_x = box.x + 2;
        int gly_y = box.y + (box.height - 20) / 2;
        int baseline = box.y + (box.height + cur_size - 4) / 2;

        draw_shoulder_key_glyph(pixels, stride, start_x, gly_y, 24, 20, key_buf, disabled);
        draw_text(pixels, stride, start_x + key_w, baseline, rest, cur_size, color);
        return;
    }

    /* 匹配单字符圆键 "A  ", "B  ", "X  ", "Y  ", "+  ", "-  " 或单空格 "A ", "B ", ... */
    if ((label[0] == 'A' || label[0] == 'B' || label[0] == 'X' || label[0] == 'Y' ||
         label[0] == '+' || label[0] == '-') && label[1] == ' ') {
        char key_buf[2] = {label[0], '\0'};
        int pfx_len = (label[2] == ' ') ? 3 : 2;
        const char *rest = label + pfx_len;
        int key_w = 22 + 8;
        int cur_size = size;
        int rest_w = measure_text(rest, cur_size);
        int total_w = key_w + rest_w;
        while (total_w > box.width - 8 && cur_size > 11) {
            cur_size--;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        char fitted_rest[128];
        if (total_w > box.width - 6) {
            fit_text(fitted_rest, sizeof(fitted_rest), rest, cur_size, box.width - key_w - 6);
            rest = fitted_rest;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        int start_x = box.x + (box.width - total_w) / 2;
        if (start_x < box.x + 2) start_x = box.x + 2;
        int gly_y = box.y + (box.height - 22) / 2;
        int baseline = box.y + (box.height + cur_size - 4) / 2;

        draw_single_key_glyph(pixels, stride, start_x, gly_y, 22, key_buf, disabled);
        draw_text(pixels, stride, start_x + key_w, baseline, rest, cur_size, color);
        return;
    }

    /* 普通文本居中展示 */
    draw_text_center(pixels, stride, box, label, size, color);
}

void draw_footer_button(uint32_t *pixels, uint32_t stride, PtcUiRect rect, const char *label)
{
    draw_button_label(pixels, stride, to_uirect(rect), label, 18, UI_MUTED);
}

static void draw_highlighted_refresh_label(
    uint32_t *pixels, uint32_t stride, UiRect box, const char *label,
    int size, uint32_t fg_color, uint32_t key_bg, uint32_t key_fg)
{
    char localized[512];
    if (!label || !*label) return;
    label = ptc_ui_localize(label, localized, sizeof(localized));
    if ((label[0] == 'A' || label[0] == 'B' || label[0] == 'X' || label[0] == 'Y' ||
         label[0] == '+' || label[0] == '-') && label[1] == ' ') {
        char key_buf[2] = {label[0], '\0'};
        int pfx_len = (label[2] == ' ') ? 3 : 2;
        const char *rest = label + pfx_len;
        int key_w = 22 + 8;
        int cur_size = size;
        int rest_w = measure_text(rest, cur_size);
        int total_w = key_w + rest_w;
        while (total_w > box.width - 14 && cur_size > 11) {
            --cur_size;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        char fitted_rest[128];
        if (total_w > box.width - 10) {
            fit_text(fitted_rest, sizeof(fitted_rest), rest, cur_size, box.width - key_w - 10);
            rest = fitted_rest;
            rest_w = measure_text(rest, cur_size);
            total_w = key_w + rest_w;
        }
        int start_x = box.x + (box.width - total_w) / 2;
        if (start_x < box.x + 4) start_x = box.x + 4;
        int gly_y = box.y + (box.height - 22) / 2;
        int baseline = box.y + (box.height + cur_size - 4) / 2;
        fill_round_rect(pixels, stride, (UiRect){start_x, gly_y, 22, 22}, 11, key_bg);
        draw_text_center(pixels, stride, (UiRect){start_x, gly_y, 22, 22}, key_buf, 14, key_fg);
        draw_text_bold(pixels, stride, start_x + key_w, baseline, rest, cur_size, fg_color);
        return;
    }
    draw_text_center(pixels, stride, box, label, size, fg_color);
}

void draw_refresh_footer_button(
    uint32_t *pixels, uint32_t stride, PtcUiRect rect, const char *label,
    bool needs_refresh, bool failed, bool focused, bool disabled)
{
    UiRect box = to_uirect(rect);
    bool pressed = !disabled && (ui_key_held('Y') || (focused && ui_key_held('A')));
    if (!needs_refresh || disabled) {
        uint32_t fill = disabled ? UI_RAISED : ui_control_fill(box, UI_RAISED, pressed);
        if (fill != UI_RAISED) fill_round_rect(pixels, stride, box, 12, fill);
        draw_button_label(pixels, stride, box, label, 18, disabled ? UI_DISABLED : UI_MUTED);
        if (focused && !disabled) {
            draw_focus_ring(pixels, stride, box, 12);
        }
        return;
    }
    uint32_t soft = failed ? UI_DANGER_SOFT : UI_WARNING_SOFT;
    uint32_t accent = failed ? UI_DANGER : UI_WARNING;
    uint32_t fg = failed ? UI_DANGER : UI_WARNING_TEXT;
    if (!focused) draw_semantic_pulse_glow(pixels, stride, box, 12, accent);
    fill_round_rect(pixels, stride, box, 12, ui_control_fill(box, soft, pressed));
    if (focused) {
        draw_focus_ring(pixels, stride, box, 12);
    } else {
        draw_rect_outline(pixels, stride, box, 12, 2, accent);
    }
    draw_highlighted_refresh_label(pixels, stride, box, label, 17, fg, accent, UI_ON_ACCENT);
}

void draw_refresh_action_button(
    uint32_t *pixels, uint32_t stride, PtcUiRect rect, const char *label,
    bool needs_refresh, bool failed, bool selected, bool disabled)
{
    if (!needs_refresh || disabled) {
        home_button(pixels, stride, rect, label, false, selected, disabled);
        return;
    }
    UiRect box = to_uirect(rect);
    uint32_t soft = failed ? UI_DANGER_SOFT : UI_WARNING_SOFT;
    uint32_t accent = failed ? UI_DANGER : UI_WARNING;
    uint32_t fg = failed ? UI_DANGER : UI_WARNING_TEXT;
    if (!selected) draw_semantic_pulse_glow(pixels, stride, box, 12, accent);
    bool pressed = ui_key_held('Y') || (selected && ui_key_held('A'));
    fill_round_rect(pixels, stride, box, 12, ui_control_fill(box, soft, pressed));
    if (selected) {
        draw_focus_ring(pixels, stride, box, 12);
    } else {
        draw_rect_outline(pixels, stride, box, 12, 2, accent);
    }
    draw_highlighted_refresh_label(pixels, stride, box, label,
        rect.h <= 48 ? 18 : 20, fg, accent, UI_ON_ACCENT);
}

void draw_parent_status_footer(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect box = to_uirect(ptc_ui_parent_status_footer_rect(model));
    char summary[96];
    uint32_t color = UI_DANGER;

    if (!ptc_ui_parent_footer_status_visible(model)) return;
    if (ptc_ui_runtime_fingerprint_reconfirmation_needed(model)) {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_RECONFIRM_FOOTER_ALERT));
        color = UI_WARNING;
    } else if (model->disable_flag_present) {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_CONTROLS_DISABLED_PRESS_A_FOR_RECOVERY));
    } else if (model->recovery_active) {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_RECOVERY_INCOMPLETE_PRESS_A_FOR_ACTIONS));
    } else if (strcmp(model->setup_phase, "protection") == 0) {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_PROTECTION_ACTIVE_PRESS_A_FOR_DETAILS));
    } else if (model->temporary_unlocked_available && model->temporary_unlocked) {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_TEMPORARILY_UNLOCKED_PRESS_A_TO_MANAGE));
        color = UI_WARNING;
    } else {
        snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_SYSTEM_ALERT_PRESS_A_FOR_SUPPORT));
    }

    bool focused = model->parent_footer_focused && model->parent_footer_selection == PTC_UI_PARENT_FOOTER_STATUS;
    draw_control_surface(pixels, stride, box, 12,
        color == UI_WARNING ? UI_WARNING_SOFT : UI_DANGER_SOFT,
        color == UI_WARNING ? UI_WARNING_BORDER : UI_DANGER_BORDER, focused, false);
    draw_button_label(pixels, stride, box, summary, 17, color == UI_WARNING ? UI_WARNING_TEXT : color);
}

UiRect to_uirect(PtcUiRect rect)
{
    UiRect out = {rect.x, rect.y, rect.w, rect.h};
    return out;
}

void draw_dialog_button(
    uint32_t *pixels,
    uint32_t stride,
    PtcUiRect rect,
    const char *label,
    uint32_t background,
    uint32_t foreground,
    bool outline)
{
    UiRect box = to_uirect(rect);
    uint32_t fill = outline ? UI_RAISED : background;
    bool pressed = label && label[0] && label[1] == ' ' && ui_key_held(label[0]);
    if (foreground != UI_DISABLED) fill = ui_control_fill(box, fill, pressed);
    fill_round_rect(pixels, stride, box, 12, fill);
    if (outline) {
        draw_rect_outline(pixels, stride, box, 12, 1, UI_CONTROL);
    }
    draw_button_label(pixels, stride, box, label, 21, foreground);
}

void draw_candidate_button(uint32_t *pixels, uint32_t stride, PtcUiRect rect,
    const char *label, uint32_t background, uint32_t foreground, bool selected, bool disabled)
{
    UiRect box = to_uirect(rect);
    bool primary = foreground == UI_ON_ACCENT;
    uint32_t base_bg = (background == UI_PAGE) ? UI_SURFACE : background;
    uint32_t fill = selected && !primary ? UI_ACCENT_SOFT : base_bg;
    uint32_t border = primary ? base_bg :
        (background == UI_ACCENT_SOFT && foreground == UI_ACCENT ? UI_ACCENT : UI_CONTROL);
    draw_control_surface(pixels, stride, box, 12, fill, border, selected && !disabled, disabled);

    int text_size = 20;
    int tw = measure_text(label, text_size);
    while (tw > box.width - 16 && text_size > 14) {
        text_size--;
        tw = measure_text(label, text_size);
    }
    draw_button_label(pixels, stride, box, label, text_size, disabled ? UI_DISABLED : foreground);
}

void draw_overlay_actions(uint32_t *pixels, uint32_t stride, const PtcUiModel *model, const char *confirm_label)
{
    PtcUiRect confirm = ptc_ui_confirm_rect(model->overlay);
    bool hold = model->confirm_hold_required && model->overlay == PTC_UI_OVERLAY_CONFIRM;
    if (hold) {
        UiRect button = to_uirect(confirm);
        char progress_label[64];
        bool completed = model->confirm_hold_progress >= 1000;
        uint32_t base_bg = completed ? UI_SUCCESS
            : UI_RGB(ui_darken(UI_BLENDED(danger), 34));
        fill_round_rect(pixels, stride, button, 12, base_bg);
        if (model->confirm_hold_progress > 0 && !completed) {
            UiRect progress = button;
            int fill_w = (int)((int64_t)button.width * model->confirm_hold_progress / 1000);
            if (fill_w < 8) fill_w = 8;
            if (fill_w > button.width) fill_w = button.width;
            progress.width = fill_w;
            int r = fill_w < 24 ? fill_w / 2 : 12;
            fill_round_rect(pixels, stride, progress, r, UI_DANGER);
            snprintf(progress_label, sizeof(progress_label), ptc_ui_text(PTC_UI_T_A_KEEP_HOLDING_U),
                     (unsigned int)(model->confirm_hold_progress / 10));
        } else if (completed) {
            snprintf(progress_label, sizeof(progress_label), "%s", ptc_ui_text(PTC_UI_T_A_CONFIRMATION_COMPLETED));
        } else {
            snprintf(progress_label, sizeof(progress_label), "%s", ptc_ui_text(PTC_UI_T_A_PRESS_AND_HOLD_FOR_1_SECOND));
        }
        char fitted[64];
        int font_size = 18;
        while (font_size > 13 && measure_text(progress_label, font_size) > button.width - 20) --font_size;
        fit_text(fitted, sizeof(fitted), progress_label, font_size, button.width - 18);
        draw_text_center(pixels, stride, button, fitted, font_size, UI_ON_ACCENT);
        draw_rect_outline(pixels, stride, button, 12, 2, completed ? UI_SUCCESS : UI_DANGER);
    } else {
        draw_dialog_button(pixels, stride, confirm, confirm_label, UI_ACCENT, UI_ON_ACCENT, false);
    }
    draw_dialog_button(pixels, stride, ptc_ui_cancel_rect(model->overlay), ptc_ui_text(PTC_UI_T_B_CANCEL), UI_RAISED, UI_INK, true);
    if (model->overlay == PTC_UI_OVERLAY_CONFIRM &&
        (model->operation == PTC_UI_OPERATION_ENABLE_ALBUM_RESTRICTION ||
         model->operation == PTC_UI_OPERATION_RESTORE_ALBUM_ENTRY ||
         model->operation == PTC_UI_OPERATION_FORCE_RESTORE_ALBUM_ENTRY)) {
        PtcUiRect selected = model->overlay_selection == 0
            ? ptc_ui_cancel_rect(model->overlay) : ptc_ui_confirm_rect(model->overlay);
        draw_focus_ring(pixels, stride, to_uirect(selected), 12);
    }
}

void format_event_time(int64_t timestamp, bool full, char *out, size_t out_size)
{
    uint16_t year = 0;
    uint8_t month = 0;
    uint8_t day = 0;
    uint16_t event_day;
    uint16_t today;
    uint16_t minute;
    if (!out || out_size == 0) return;
    snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_TIME_UNKNOWN));
    if (timestamp <= 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_TIME_UNKNOWN));
        return;
    }
    {
        time_t event_time = (time_t)timestamp;
        time_t now_time = (time_t)ptc_ui_render_now();
        struct tm event_local;
        struct tm today_local;
        if (localtime_r(&event_time, &event_local) == NULL ||
            localtime_r(&now_time, &today_local) == NULL ||
            !ptc_day_index_from_date((uint16_t)(event_local.tm_year + 1900),
                (uint8_t)(event_local.tm_mon + 1), (uint8_t)event_local.tm_mday, &event_day) ||
            !ptc_day_index_from_date((uint16_t)(today_local.tm_year + 1900),
                (uint8_t)(today_local.tm_mon + 1), (uint8_t)today_local.tm_mday, &today)) return;
        minute = (uint16_t)(event_local.tm_hour * 60 + event_local.tm_min);
    }
    if (full && ptc_date_from_day_index(event_day, &year, &month, &day)) {
        snprintf(out, out_size, "%u-%02u-%02u %02u:%02u", year, month, day, minute / 60, minute % 60);
    } else if (event_day == today) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_TODAY_02U_02U), minute / 60, minute % 60);
    } else if ((uint16_t)(event_day + 1u) == today) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_YESTERDAY_02U_02U), minute / 60, minute % 60);
    } else if (ptc_date_from_day_index(event_day, &year, &month, &day)) {
        snprintf(out, out_size, "%u-%02u-%02u %02u:%02u", year, month, day, minute / 60, minute % 60);
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_TIME_UNKNOWN));
    }
}

void draw_notice(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    PtcUiNoticeProjection notice;
    ptc_ui_project_notice(model, &notice);
    if (!notice.visible) return;
    bool danger = notice.level == PTC_UI_NOTICE_DANGER;
    bool warning = notice.level == PTC_UI_NOTICE_WARNING;
    uint32_t accent = danger ? UI_DANGER : (warning ? UI_WARNING : UI_SUCCESS);

    /* 状态胶囊显示摘要，详情由家长主动打开。 */
    PtcUiRect n_rect = ptc_ui_notice_rect_for_model(model);
    UiRect box = to_uirect(n_rect);
    int radius = box.height / 2;
    draw_round_rect_shadow(pixels, stride, box, radius, 12, 40, 3);
    fill_round_rect(pixels, stride, box, radius, danger ? UI_DANGER_SOFT : (warning ? UI_WARNING_SOFT : UI_SURFACE));
    draw_rect_outline(pixels, stride, box, radius, 1, danger ? UI_DANGER_BORDER : (warning ? UI_WARNING_BORDER : UI_BORDER));

    PtcUiRect icon_rect = ptc_ui_notice_status_icon_rect(n_rect.y);
    int icon_cx = n_rect.x + 14 + icon_rect.w / 2;
    int icon_cy = icon_rect.y + icon_rect.h / 2;
    draw_status_symbol(pixels, stride, icon_cx, icon_cy, accent, danger ? 3 : (warning ? 2 : 1));

    if (notice.has_details) {
        UiRect detail_btn = to_uirect(ptc_ui_notice_details_rect_for_model(model));
        fill_round_rect(pixels, stride, detail_btn, 8, danger ? UI_DANGER_SOFT : (warning ? UI_WARNING_SOFT : UI_ACCENT_SOFT));
        draw_rect_outline(pixels, stride, detail_btn, 8, 1, danger ? UI_DANGER_BORDER : (warning ? UI_WARNING_BORDER : UI_ACCENT));
        draw_text_center(pixels, stride, detail_btn, ptc_ui_text(PTC_UI_T_X_DETAILS), 13, danger ? UI_DANGER : (warning ? UI_WARNING_TEXT : UI_ACCENT));
    }

    int max_text_w = box.width - 50 - (notice.has_details ? 88 : 16);
    char fitted_msg[128];
    fit_text(fitted_msg, sizeof(fitted_msg), notice.summary, 15, max_text_w);
    int baseline = box.y + (box.height + 15) / 2 - 2;
    draw_text(pixels, stride, box.x + 44, baseline, fitted_msg, 15, danger ? UI_DANGER : UI_INK);
}

void draw_notice_details_dialog(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    UiRect dialog;
    PtcUiModel shell_model = *model;
    shell_model.overlay_title[0] = '\0';
    shell_model.overlay_body[0] = '\0';
    PtcUiNoticeProjection notice;
    ptc_ui_project_notice(model, &notice);
    bool danger = notice.level == PTC_UI_NOTICE_DANGER;
    bool warning = notice.level == PTC_UI_NOTICE_WARNING;
    uint32_t accent = danger ? UI_DANGER : (warning ? UI_WARNING : UI_SUCCESS);

    draw_dialog_shell(pixels, stride, &shell_model, &dialog, 780, 420);

    int icon_cx = dialog.x + 48;
    int icon_cy = dialog.y + 70;
    draw_status_symbol(pixels, stride, icon_cx, icon_cy, accent, danger ? 3 : (warning ? 2 : 1));

    const char *msg = notice.summary[0] ? notice.summary : ptc_ui_text(PTC_UI_T_OPERATION_STATUS_AND_FEEDBACK);
    char fitted_msg[192];
    fit_text(fitted_msg, sizeof(fitted_msg), msg, 20, dialog.width - 108);
    draw_text(pixels, stride, dialog.x + 72, dialog.y + 76, fitted_msg, 20, danger ? UI_DANGER : UI_INK);

    UiRect card = {dialog.x + 36, dialog.y + 104, dialog.width - 72, 230};
    fill_round_rect(pixels, stride, card, 12, UI_PAGE);
    draw_rect_outline(pixels, stride, card, 12, 1, UI_BORDER);

    int card_base = card.y + 36;
    if (notice.details[0]) {
        draw_text(pixels, stride, card.x + 20, card_base, ptc_ui_text(PTC_UI_T_DETAILED_INFORMATION_AND_TROUBLESHOOTING_GUIDELINES), 16, UI_ACCENT);
        card_base = draw_wrapped_text(pixels, stride, card.x + 20, card_base + 32,
            notice.details, 16, card.width - 40, 24, 4, UI_INK);
    } else {
        draw_text(pixels, stride, card.x + 20, card_base, ptc_ui_text(PTC_UI_T_OPERATION_COMPLETED_NO_FURTHER_DETAILS_AVAILABLE), 16, UI_MUTED);
        card_base += 32;
    }

    if (model->command_name[0]) {
        char execution[256];
        char cmd_buf[128], tr_buf[128];
        const char *cmd = model->command_name[0] ? ptc_ui_localize(model->command_name, cmd_buf, sizeof(cmd_buf)) : ptc_ui_text(PTC_UI_T_NONE);
        const char *tr = model->transport_label[0] ? ptc_ui_localize(model->transport_label, tr_buf, sizeof(tr_buf)) : ptc_ui_text(PTC_UI_T_DEFAULT);
        snprintf(execution, sizeof(execution), ptc_ui_text(PTC_UI_T_COMMAND_S_TRANSPORT_S), cmd, tr);
        draw_text(pixels, stride, card.x + 20, card.y + card.height - 24, execution, 14, UI_MUTED);
    }

    PtcUiRect btn_rect = ptc_ui_cancel_rect(model->overlay);
    draw_dialog_button(pixels, stride, btn_rect, ptc_ui_text(PTC_UI_T_A_B_CLOSE), UI_ACCENT, UI_ON_ACCENT, false);
}

void home_button(uint32_t *pixels, uint32_t stride, PtcUiRect target,
    const char *label, bool primary, bool selected, bool disabled)
{
    UiRect box = to_uirect(target);
    uint32_t fill = primary ? UI_ACCENT : (selected ? UI_ACCENT_SOFT : UI_SURFACE);
    draw_control_surface(pixels, stride, box, 12, fill, primary ? UI_ACCENT : UI_CONTROL,
                         selected && !disabled, disabled);
    draw_button_label(pixels, stride, box, label, target.h <= 48 ? 18 : 22,
        disabled ? UI_DISABLED : (primary ? UI_ON_ACCENT : UI_ACCENT));
}
