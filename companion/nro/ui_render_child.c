#include "ui_render_internal.h"
#include "../../common/rules/rules.h"
#include "../../common/time/ptc_time.h"

/* ---------- Pure CPU Vector Icons (no emoji dependencies) ---------- */

static void draw_child_calendar_icon(uint32_t *pixels, uint32_t stride, int cx, int cy, uint32_t color)
{
    draw_rect_outline(pixels, stride, (UiRect){cx - 8, cy - 7, 16, 14}, 3, 2, color);
    draw_line(pixels, stride, cx - 8, cy - 2, cx + 8, cy - 2, 2, color);
    draw_line(pixels, stride, cx - 4, cy - 9, cx - 4, cy - 6, 2, color);
    draw_line(pixels, stride, cx + 4, cy - 9, cx + 4, cy - 6, 2, color);
}

static void draw_child_clock_icon(uint32_t *pixels, uint32_t stride, int cx, int cy, uint32_t color)
{
    draw_circle_outline(pixels, stride, cx, cy, 8, 2, color);
    draw_line(pixels, stride, cx, cy - 4, cx, cy, 2, color);
    draw_line(pixels, stride, cx, cy, cx + 3, cy + 2, 2, color);
}

static void draw_child_eye_icon(uint32_t *pixels, uint32_t stride, int cx, int cy, uint32_t color)
{
    draw_rect_outline(pixels, stride, (UiRect){cx - 7, cy - 4, 14, 8}, 4, 1, color);
    draw_circle_outline(pixels, stride, cx, cy, 2, 1, color);
}

static void draw_child_tv_icon(uint32_t *pixels, uint32_t stride, int cx, int cy, uint32_t color)
{
    draw_rect_outline(pixels, stride, (UiRect){cx - 7, cy - 5, 14, 9}, 2, 1, color);
    draw_line(pixels, stride, cx, cy + 4, cx, cy + 6, 1, color);
    draw_line(pixels, stride, cx - 3, cy + 6, cx + 3, cy + 6, 1, color);
}

static void draw_child_action_icon_mini(uint32_t *pixels, uint32_t stride, int cx, int cy,
                                        int kind, uint32_t color)
{
    if (kind == 0) {
        draw_rect_outline(pixels, stride, (UiRect){cx - 8, cy - 6, 16, 12}, 3, 2, color);
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 3; ++col)
                fill_round_rect(pixels, stride, (UiRect){cx - 5 + col * 4, cy - 3 + row * 5, 2, 2}, 1, color);
    } else if (kind == 1) {
        draw_circle_outline(pixels, stride, cx, cy, 7, 2, color);
        draw_line(pixels, stride, cx - 3, cy, cx + 3, cy, 2, color);
        draw_line(pixels, stride, cx, cy - 3, cx, cy + 3, 2, color);
    } else if (kind == 3) {
        draw_circle_outline(pixels, stride, cx, cy, 7, 2, color);
        draw_line(pixels, stride, cx - 3, cy, cx - 1, cy + 3, 2, color);
        draw_line(pixels, stride, cx - 1, cy + 3, cx + 4, cy - 3, 2, color);
    } else if (kind == 4) {
        draw_line(pixels, stride, cx - 7, cy - 5, cx, cy - 8, 2, color);
        draw_line(pixels, stride, cx, cy - 8, cx + 7, cy - 5, 2, color);
        draw_line(pixels, stride, cx - 7, cy - 5, cx - 5, cy + 3, 2, color);
        draw_line(pixels, stride, cx + 7, cy - 5, cx + 5, cy + 3, 2, color);
        draw_line(pixels, stride, cx - 5, cy + 3, cx, cy + 8, 2, color);
        draw_line(pixels, stride, cx + 5, cy + 3, cx, cy + 8, 2, color);
    } else {
        draw_child_calendar_icon(pixels, stride, cx, cy, color);
    }
}

static void draw_child_keycap(uint32_t *pixels, uint32_t stride, int x, int y, int size,
                              const char *key, bool inverted, bool disabled)
{
    uint32_t bg = disabled ? UI_RAISED : (inverted ? UI_RGB(ui_mix_rgb(UI_BLENDED(accent), 0xFFFFFF, 26)) : UI_KEY_GLYPH_BG);
    uint32_t bd = disabled ? UI_BORDER : (inverted ? UI_ON_ACCENT : UI_KEY_GLYPH_BORDER);
    uint32_t fg = disabled ? UI_DISABLED : (inverted ? UI_ON_ACCENT : UI_INK);
    int r = size / 2;
    fill_round_rect(pixels, stride, (UiRect){x, y, size, size}, r, bg);
    draw_rect_outline(pixels, stride, (UiRect){x, y, size, size}, r, 1, bd);
    if (strcmp(key, "+") == 0) {
        int cx = x + r, cy = y + r;
        draw_line(pixels, stride, cx - 4, cy, cx + 4, cy, 2, fg);
        draw_line(pixels, stride, cx, cy - 4, cx, cy + 4, 2, fg);
    } else if (strcmp(key, "-") == 0) {
        int cx = x + r, cy = y + r;
        draw_line(pixels, stride, cx - 4, cy, cx + 4, cy, 2, fg);
    } else {
        draw_text_center(pixels, stride, (UiRect){x, y, size, size}, key, 12, fg);
    }
}

/* ---------- Shared Clock & Projection Helpers ---------- */

static void child_local_clock(const PtcUiModel *model, int64_t *out_now, uint16_t *out_day, int *out_second)
{
    int64_t now = ptc_ui_render_now();
    uint16_t day = model ? model->day_index : 0;
    int second = ptc_ui_render_minute_of_day(now) * 60;
#ifdef PTC_UI_PREVIEW_ANIM_CLOCK_MS
    if (model && model->home_details_preview_second > 0) second = model->home_details_preview_second;
#endif
#ifndef PTC_UI_PREVIEW_WALL_TIME
    time_t clock_val = (time_t)now;
    struct tm *local = localtime(&clock_val);
    if (local) {
        second += local->tm_sec;
        if (!ptc_day_index_from_date(local->tm_year + 1900, local->tm_mon + 1, local->tm_mday, &day))
            day = UINT16_MAX;
    } else {
        day = UINT16_MAX;
    }
#endif
    *out_now = now;
    *out_day = day;
    *out_second = second;
}

void ui_render_overview(const PtcUiModel *model, PtcUiOverview *out)
{
    int64_t now = 0;
    uint16_t day = 0;
    int second = 0;
    child_local_clock(model, &now, &day, &second);
    ptc_ui_project_overview(model, now, day, second, out);
}

void draw_home_policy_row(uint32_t *pixels, uint32_t stride, UiRect box,
    const char *title, const char *detail, const char *badge, PtcPolicyDisplayState state)
{
    uint32_t fg = policy_display_color(state);
    uint32_t bg = state == PTC_POLICY_ACTIVE ? UI_DANGER_SOFT :
        state == PTC_POLICY_WAITING || state == PTC_POLICY_UNKNOWN || state == PTC_POLICY_EXHAUSTED ? UI_WARNING_SOFT : UI_RAISED;
    fill_round_rect(pixels, stride, box, 10, bg);
    draw_rect_outline(pixels, stride, box, 10, 1, UI_BORDER);
    char fitted_title[128], fitted_badge[128], fitted_detail[256];
    int width = box.width - 24;
    fit_text(fitted_badge, sizeof(fitted_badge), badge, 13, width / 2);
    int badge_w = measure_text(fitted_badge, 13);
    fit_text(fitted_title, sizeof(fitted_title), title, 16, width - badge_w - 10);
    draw_text(pixels, stride, box.x + 12, box.y + 22, fitted_title, 16, UI_INK);
    draw_text(pixels, stride, box.x + box.width - 12 - badge_w, box.y + 22, fitted_badge, 13, fg);
    fit_text(fitted_detail, sizeof(fitted_detail), detail, 13, width);
    draw_text(pixels, stride, box.x + 12, box.y + 43, fitted_detail, 13, state == PTC_POLICY_ACTIVE ? fg : UI_MUTED);
}

static void child_format_hhmm(int seconds, char *out, size_t size)
{
    if (seconds % 60)
        snprintf(out, size, "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else snprintf(out, size, "%02d:%02d", seconds / 3600, seconds / 60 % 60);
}

static void child_format_stop_reasons(unsigned reasons, char *out, size_t size)
{
    static const unsigned bits[] = {
        PTC_UI_STOP_BEDTIME, PTC_UI_STOP_SCHOOL, PTC_UI_STOP_EYE, PTC_UI_STOP_DOCK, PTC_UI_STOP_DAILY, PTC_UI_STOP_DAY_END
    };
    static const PtcUiTextId labels[] = {
        PTC_UI_T_DETAIL_STOP_BEDTIME, PTC_UI_T_DETAIL_STOP_SCHOOL, PTC_UI_T_DETAIL_REST,
        PTC_UI_T_DETAIL_STOP_DOCK, PTC_UI_T_DETAIL_STOP_DAILY, PTC_UI_T_DETAIL_DAY_END
    };
    out[0] = '\0';
    for (unsigned i = 0; i < sizeof(bits) / sizeof(bits[0]); ++i) {
        if (reasons & bits[i]) {
            size_t used = strlen(out);
            if (used < size) {
                snprintf(out + used, size - used, "%s%s", used ? " / " : "", ptc_ui_text(labels[i]));
            }
        }
    }
    if (!out[0]) snprintf(out, size, "%s", ptc_ui_text(PTC_UI_T_DETAIL_DAY_END));
}

static const char *child_pending_reason_text(PtcUiEstimatePending reason)
{
    static const PtcUiTextId ids[] = {
        PTC_UI_T_DETAIL_NO_PREDICTION, PTC_UI_T_DETAIL_ESTIMATE_STALE,
        PTC_UI_T_DETAIL_ESTIMATE_DATE, PTC_UI_T_DETAIL_ESTIMATE_REFRESH,
        PTC_UI_T_DETAIL_ESTIMATE_RECOVERY, PTC_UI_T_DETAIL_ESTIMATE_READBACK,
        PTC_UI_T_DETAIL_ESTIMATE_RUNTIME, PTC_UI_T_DETAIL_ESTIMATE_TEMP_UNLOCK
    };
    if ((unsigned)reason >= (unsigned)(sizeof(ids) / sizeof(ids[0]))) {
        return ptc_ui_text(PTC_UI_T_DETAIL_ESTIMATE_RUNTIME);
    }
    return ptc_ui_text(ids[reason]);
}

static PtcDayRule child_forecast_rule(const PtcUiModel *model, int offset, PtcUiChildForecastSource source)
{
    if (source == PTC_UI_CHILD_FORECAST_WEEKLY)
        return model->current_week[ptc_weekday_from_day_index(model->day_index + offset)];
    const PtcResultForecastDay *day = &model->forecast[offset];
    return (PtcDayRule){(PtcRuleMode)day->mode, day->minutes};
}

static const char *child_forecast_source_key(const PtcUiModel *model, int offset, PtcUiChildForecastSource source)
{
    if (source == PTC_UI_CHILD_FORECAST_WEEKLY) return "weekly";
    return model->forecast[offset].rule_source;
}

static const char *child_forecast_special_tag(const PtcUiModel *model, int offset,
                                              PtcUiChildForecastSource source, bool is_weekend)
{
    const char *src = child_forecast_source_key(model, offset, source);
    if (src && strcmp(src, "today_override") == 0) return ptc_ui_text(PTC_UI_T_CHILD_DAY_TAG_TODAY);
    if (src && strcmp(src, "scheduled_override") == 0) return ptc_ui_text(PTC_UI_T_CHILD_DAY_TAG_SPECIAL);
    if (src && strcmp(src, "statutory_holiday") == 0) return ptc_ui_text(PTC_UI_T_CHILD_DAY_TAG_HOLIDAY);
    if (src && strcmp(src, "makeup_workday") == 0) return ptc_ui_text(PTC_UI_T_CHILD_DAY_TAG_MAKEUP);
    if (is_weekend) return ptc_ui_text(PTC_UI_T_CHILD_DAY_TAG_WKND);
    return "";
}

static bool child_day_bedtime_start(const PtcUiModel *model, uint16_t target_day, uint16_t *start_minute)
{
    if (!model || !model->bedtime_policy.enabled) return false;
    PtcRules rules;
    ptc_ui_build_plan_rules(model, PTC_UI_PLAN_SAVED, &rules);
    if (!rules.bedtime.enabled) return false;
    PtcEffectiveBedtime eff = ptc_bedtime_resolve_start_day(&rules, target_day,
        ptc_weekday_from_day_index(target_day));
    if (!eff.window.enabled) return false;
    *start_minute = eff.window.start_minute;
    return true;
}

/* ---------- Tier 1: Hero Left Semantic Panel + Right Projection Stage ---------- */

static void draw_break_texture(uint32_t *pixels, uint32_t stride, UiRect box)
{
    fill_rect(pixels, stride, box, UI_RGB(0xFFB743));
    for (int y = 0; y < box.height; ++y) {
        /* Include the stripe that enters through the left edge of a 1 px rest. */
        for (int x = (box.height - y) % 9 - 9; x < box.width; x += 9) {
            int left = x < 0 ? 0 : x;
            int right = x + 3 < box.width ? x + 3 : box.width;
            if (right > left) fill_rect(pixels, stride,
                (UiRect){box.x + left, box.y + y, right - left, 1}, UI_RGB(0xFFCF75));
        }
    }
}

/* Both rails use the same time scale. Subrows preserve alternating minutes
   even when a full day contains more segments than there are screen columns. */
int draw_usage_track(uint32_t *pixels, uint32_t stride, UiRect rail, const PtcUiTodayProjection *p, bool labels)
{
    int range = p->stop_second - p->now_second;
    if (range <= 0) return -1;
    int first_rest = -1;
    int samples = (p->segment_count + rail.width - 1) / rail.width;
    for (int i = 0; i < p->segment_count; ++i) {
        const PtcUiUsageSegment *seg = &p->segments[i];
        if (seg->resting && first_rest < 0) first_rest = i;
        int start = (seg->start_second - p->now_second) * rail.width * samples / range;
        int end = (seg->end_second - p->now_second) * rail.width * samples / range;
        for (int row = 0; row < samples; ++row) {
            int x = (start + samples - 1 - row) / samples;
            int right = (end + samples - 1 - row) / samples;
            if (right <= x) continue;
            int y = rail.height * row / samples;
            UiRect block = {rail.x + x, rail.y + y, right - x, rail.height * (row + 1) / samples - y};
            if (seg->resting) draw_break_texture(pixels, stride, block);
            else fill_rect(pixels, stride, block, UI_ACCENT);
            if (!labels || samples > 1 || block.width < 24) continue;
            int duration = seg->end_second - seg->start_second;
            char label[64];
            if (duration % 60) snprintf(label, sizeof(label), "%02d:%02d", duration / 60, duration % 60);
            else snprintf(label, sizeof(label), ptc_ui_text(seg->resting ?
                PTC_UI_T_CHILD_SEG_REST_FULL : PTC_UI_T_CHILD_SEG_PLAY_FULL), (unsigned)duration / 60);
            if (measure_text(label, 14) + 12 <= block.width)
                draw_text_center(pixels, stride, block, label, 14, seg->resting ? UI_RGB(0x342004) : UI_ON_ACCENT);
        }
    }
    return first_rest;
}

static void draw_child_event(uint32_t *pixels, uint32_t stride, UiRect cell, int second,
                             const char *label, uint32_t fg, uint32_t bg)
{
    char time[16];
    child_format_hhmm(second, time, sizeof(time));
    fill_round_rect(pixels, stride, cell, 12, bg);
    draw_text_bold(pixels, stride, cell.x + 14, cell.y + 33, time, 23, fg);
    draw_wrapped_text(pixels, stride, cell.x + 14, cell.y + 57, label, 14, cell.width - 28, 18, 2, UI_INK);
}

static void draw_child_rule_strip(uint32_t *pixels, uint32_t stride, const PtcUiModel *model,
                                  const PtcUiOverview *overview, const PtcUiTodayProjection *p,
                                  int x, int y, int max_right)
{
    typedef struct {
        int icon; /* 0=eye, 1=moon, 2=tv, 3=school */
        uint32_t bg, bd, fg;
        char text[64];
    } RuleChip;
    RuleChip chips[4];
    int chip_count = 0;

    if (p->fresh) {
        if (model->eye_care_policy.enabled) {
            bool resting = strcmp(model->eye_care_phase, "resting") == 0;
            chips[chip_count].icon = 0;
            chips[chip_count].bg = resting ? UI_WARNING_SOFT : UI_RAISED;
            chips[chip_count].bd = resting ? UI_WARNING_BORDER : UI_BORDER;
            chips[chip_count].fg = resting ? UI_WARNING_TEXT : UI_MUTED;
            if (resting) {
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_CHILD_STEP_REST_NOW));
            } else {
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_EYE_FMT),
                         (unsigned)model->eye_care_policy.play_minutes,
                         (unsigned)model->eye_care_policy.rest_minutes);
            }
            ++chip_count;
        }
        if (model->bedtime_policy.enabled) {
            uint16_t start_min = 0;
            bool has_bed = child_day_bedtime_start(model, model->day_index, &start_min);
            if (has_bed || model->bedtime_active || model->bedtime_skipped) {
                chips[chip_count].icon = 1;
                if (model->bedtime_skipped) {
                    chips[chip_count].bg = UI_SUCCESS_SOFT;
                    chips[chip_count].bd = UI_SUCCESS_BORDER;
                    chips[chip_count].fg = UI_SUCCESS;
                    snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                             ptc_ui_text(PTC_UI_T_CHILD_RULE_BED_SKIPPED));
                } else {
                    chips[chip_count].bg = UI_NIGHT_SOFT;
                    chips[chip_count].bd = UI_NIGHT_BORDER;
                    chips[chip_count].fg = UI_NIGHT;
                    if (has_bed) {
                        snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                                 ptc_ui_text(PTC_UI_T_CHILD_RULE_BED_FMT),
                                 (unsigned)(start_min / 60), (unsigned)(start_min % 60));
                    } else {
                        snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                                 ptc_ui_text(PTC_UI_T_BEDTIME_SCHEDULE));
                    }
                }
                ++chip_count;
            }
        }
        if (model->school_policy.enabled) {
            chips[chip_count].icon = 3;
            if (model->school_status.current.active) {
                chips[chip_count].bg = UI_DANGER_SOFT;
                chips[chip_count].bd = UI_DANGER_BORDER;
                chips[chip_count].fg = UI_DANGER;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_ACTIVE_FMT),
                         (unsigned)(model->school_status.current.end_minute / 60u),
                         (unsigned)(model->school_status.current.end_minute % 60u));
            } else if (model->school_status.skipped.active) {
                chips[chip_count].bg = UI_SUCCESS_SOFT;
                chips[chip_count].bd = UI_SUCCESS_BORDER;
                chips[chip_count].fg = UI_SUCCESS;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_SKIPPED));
            } else if (model->school_status.next.active) {
                const PtcScheduleWindow *next = &model->school_status.next;
                unsigned hour = next->start_minute / 60u;
                unsigned minute = next->start_minute % 60u;
                uint16_t year;
                uint8_t month, day;
                chips[chip_count].bg = UI_ACCENT_SOFT;
                chips[chip_count].bd = UI_ACCENT;
                chips[chip_count].fg = UI_ACCENT;
                if (next->start_day_index == model->day_index) {
                    snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                             ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_NEXT_FMT), hour, minute);
                } else if ((unsigned)next->start_day_index == (unsigned)model->day_index + 1u) {
                    snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                             ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_TOMORROW_FMT), hour, minute);
                } else if (ptc_date_from_day_index(next->start_day_index, &year, &month, &day)) {
                    snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                             ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_DATE_FMT), (unsigned)month, (unsigned)day, hour, minute);
                } else {
                    snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s", ptc_ui_text(PTC_UI_T_SCHOOL_TITLE));
                }
            } else {
                chips[chip_count].bg = UI_RAISED;
                chips[chip_count].bd = UI_BORDER;
                chips[chip_count].fg = UI_MUTED;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_NONE));
            }
            ++chip_count;
        }
        if (model->dock_policy.force_docked || model->dock_policy.undocked_limit_enabled) {
            bool is_tv = strcmp(model->operation_mode, "docked") == 0;
            chips[chip_count].icon = 2;
            if (is_tv || model->dock_waived_today) {
                chips[chip_count].bg = UI_SUCCESS_SOFT;
                chips[chip_count].bd = UI_SUCCESS_BORDER;
                chips[chip_count].fg = UI_SUCCESS;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_DOCK_TV));
            } else if (model->dock_policy.force_docked || model->dock_restriction_active) {
                chips[chip_count].bg = UI_DANGER_SOFT;
                chips[chip_count].bd = UI_DANGER_BORDER;
                chips[chip_count].fg = UI_DANGER;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_DOCK_ONLY));
            } else if (model->undocked_usage_available) {
                unsigned rem = model->undocked_remaining_minutes > 0 ? (unsigned)model->undocked_remaining_minutes : 0;
                chips[chip_count].bg = UI_WARNING_SOFT;
                chips[chip_count].bd = UI_WARNING_BORDER;
                chips[chip_count].fg = UI_WARNING_TEXT;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text),
                         ptc_ui_text(PTC_UI_T_CHILD_RULE_DOCK_REM_FMT), rem);
            } else {
                chips[chip_count].bg = UI_RAISED;
                chips[chip_count].bd = UI_BORDER;
                chips[chip_count].fg = UI_MUTED;
                snprintf(chips[chip_count].text, sizeof(chips[chip_count].text), "%s",
                         ptc_ui_text(PTC_UI_T_DOCK_TITLE));
            }
            ++chip_count;
        }
    }

    if (chip_count == 0) {
        char fitted[160];
        const char *msg = !p->fresh ? ptc_ui_text(PTC_UI_T_OVERVIEW_REFRESH) :
            (overview->available ? ptc_ui_text(PTC_UI_T_CHILD_RULE_NONE) : ptc_ui_text(PTC_UI_T_CHILD_ACT_NEED_PARENT));
        fit_text(fitted, sizeof(fitted), msg, 12, max_right - x);
        draw_text(pixels, stride, x, y + 17, fitted, 12, UI_MUTED);
        return;
    }

    int cursor_x = x;
    for (int i = 0; i < chip_count; ++i) {
        int tw = measure_text(chips[i].text, 12);
        int pw = tw + 34;
        if (cursor_x + pw > max_right) {
            int avail = max_right - cursor_x - 34;
            if (avail < 36) break;
            char shrunk[64];
            fit_text(shrunk, sizeof(shrunk), chips[i].text, 12, avail);
            snprintf(chips[i].text, sizeof(chips[i].text), "%s", shrunk);
            tw = measure_text(chips[i].text, 12);
            pw = tw + 34;
        }
        UiRect pill = {cursor_x, y, pw, 24};
        fill_round_rect(pixels, stride, pill, 12, chips[i].bg);
        draw_rect_outline(pixels, stride, pill, 12, 1, chips[i].bd);
        int icx = pill.x + 13;
        int icy = pill.y + 12;
        if (chips[i].icon == 0) draw_child_eye_icon(pixels, stride, icx, icy, chips[i].fg);
        else if (chips[i].icon == 1) draw_icon_moon(pixels, stride, icx, icy, 5, chips[i].fg, chips[i].bg);
        else if (chips[i].icon == 3) draw_icon_school(pixels, stride, icx, icy, chips[i].fg);
        else draw_child_tv_icon(pixels, stride, icx, icy, chips[i].fg);
        draw_text_bold(pixels, stride, pill.x + 24, pill.y + 16, chips[i].text, 12, chips[i].fg);
        cursor_x += pw + 6;
    }
}

bool ui_tv_can_resume(const PtcUiModel *model, const PtcUiTodayProjection *p)
{
    return p->simulation_available && p->stop_reasons == PTC_UI_STOP_DOCK &&
        strcmp(model->operation_mode, "undocked") == 0 && p->conditions[2] != PTC_UI_CONDITION_UNKNOWN &&
        (p->total_unlimited || p->total_at_stop > 0);
}

static void draw_child_projection_stage(uint32_t *pixels, uint32_t stride, const PtcUiModel *model,
                                        const PtcUiOverview *overview, const PtcUiTodayProjection *p, UiRect box,
                                        const PtcUiHomeDetailsStatus *status, bool can_redeem)
{
    const bool tv_can_resume = ui_tv_can_resume(model, p);
    const int pad_x = 20;
    const int rx = box.x + pad_x;
    const int rw = box.width - pad_x * 2;
    const bool has_segments = p->simulation_available && p->segment_count > 0 &&
        (model->hot_reload_status != PTC_UI_HOT_RELOAD_PENDING || model->hot_reload_capture_restart) &&
        model->hot_reload_status != PTC_UI_HOT_RELOAD_RECOVERY_REQUIRED;

    bool is_tv = status->policies.mode == PTC_UI_T_DOCK_TV_BADGE;
    bool is_handheld = status->policies.mode == PTC_UI_T_DOCK_HANDHELD_BADGE;
    const char *proj_title = is_tv ? ptc_ui_text(PTC_UI_T_CHILD_PROJ_TITLE_TV) :
        (is_handheld ? ptc_ui_text(PTC_UI_T_CHILD_PROJ_TITLE_HANDHELD) : ptc_ui_text(PTC_UI_T_DETAIL_PREDICTION));

    draw_child_clock_icon(pixels, stride, rx + 9, box.y + 27, UI_ACCENT);
    int title_max_w = rw - 28;
    char fitted_title[128];
    fit_text(fitted_title, sizeof(fitted_title), proj_title, 17, title_max_w);
    draw_text_bold(pixels, stride, rx + 26, box.y + 33, fitted_title, 17, UI_INK);

    int footer_y = box.y + box.height - 46;
    draw_line(pixels, stride, rx, footer_y, rx + rw, footer_y, 1, UI_BORDER);
    if (has_segments) {
        char start[16], stop[16], reasons[160], summary[160];
        child_format_hhmm(p->now_second, start, sizeof(start));
        child_format_hhmm(p->stop_second, stop, sizeof(stop));
        child_format_stop_reasons(p->stop_reasons, reasons, sizeof(reasons));
        const char *play = ptc_ui_text(PTC_UI_T_CHILD_STEP_BADGE_PLAY);
        const char *rest = ptc_ui_text(PTC_UI_T_CHILD_STEP_BADGE_REST);
        int rest_x = rx + rw - measure_text(rest, 14);
        int play_x = rest_x - 52 - measure_text(play, 14);
        draw_break_texture(pixels, stride, (UiRect){rest_x - 26, box.y + 20, 20, 13});
        fill_rect(pixels, stride, (UiRect){play_x - 26, box.y + 20, 20, 13}, UI_ACCENT);
        draw_text(pixels, stride, play_x, box.y + 32, play, 14, UI_INK);
        draw_text(pixels, stride, rest_x, box.y + 32, rest, 14, UI_INK);
        UiRect rail = {rx, box.y + 52, rw, 42};
        int first = draw_usage_track(pixels, stride, rail, p, true);
        draw_text(pixels, stride, rx, box.y + 114, start, 13, UI_MUTED);
        draw_text(pixels, stride, rx + rw - measure_text(stop, 13), box.y + 114, stop, 13, UI_MUTED);
        const PtcUiUsageSegment *pause = first >= 0 ? &p->segments[first] : NULL;
        bool resumes = pause && pause->end_second < p->stop_second;
        int count = 1 + (pause != NULL) + resumes;
        int step = (rw + 12) / count;
        UiRect cell = {rx, box.y + 126, step - 12, 90};
        if (pause) {
            draw_child_event(pixels, stride, cell, pause->start_second,
                ptc_ui_text(first == 0 ? PTC_UI_T_CHILD_STEP_REST_NOW : PTC_UI_T_DETAIL_REST),
                UI_WARNING_TEXT, UI_WARNING_SOFT);
            cell.x += step;
            if (resumes) {
                draw_child_event(pixels, stride, cell, pause->end_second,
                    ptc_ui_text(PTC_UI_T_DETAIL_RESUME), UI_ACCENT, UI_ACCENT_SOFT);
                cell.x += step;
            }
        }
        cell.width = rx + rw - cell.x;
        bool night = (p->stop_reasons & PTC_UI_STOP_BEDTIME) != 0;
        draw_child_event(pixels, stride, cell, p->stop_second, reasons,
            night ? UI_NIGHT : UI_INK, night ? UI_NIGHT_SOFT : UI_RAISED);
        if (tv_can_resume && !p->total_unlimited) {
            snprintf(summary, sizeof(summary), ptc_ui_text(PTC_UI_T_CHILD_STEP_TV_FOOTER_FMT), (unsigned)p->total_at_stop);
        } else {
            snprintf(summary, sizeof(summary), "%s", ptc_ui_text(PTC_UI_T_DETAIL_ESTIMATE));
        }
        int sw = measure_text(summary, 12);
        draw_text(pixels, stride, rx + rw - sw, footer_y + 27, summary, 12, UI_MUTED);
        draw_child_rule_strip(pixels, stride, model, overview, p, rx, footer_y + 11, rx + rw - sw - 14);
    } else {
        UiRect card = {rx, box.y + 52, rw, footer_y - (box.y + 52) - 12};
        bool hot_reload_pending = model->hot_reload_status == PTC_UI_HOT_RELOAD_PENDING &&
            !model->hot_reload_capture_restart;
        bool hot_reload_recovery = model->hot_reload_status == PTC_UI_HOT_RELOAD_RECOVERY_REQUIRED;
        bool reconfirm = ptc_ui_runtime_fingerprint_reconfirmation_needed(model);
        bool protection_or_failed = !reconfirm &&
            (strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0);
        bool manual_disabled = !reconfirm && model->disable_flag_present;
        bool is_pending = !p->fresh || !overview->blocked;
        bool is_night = overview->blocked && overview->reasons == PTC_UI_STOP_BEDTIME;
        bool is_dock = overview->blocked && (overview->reasons & PTC_UI_STOP_DOCK);
        bool is_urgent_recovery = hot_reload_recovery || (!is_pending && !is_night && !is_dock);
        uint32_t cbg = is_urgent_recovery ? UI_DANGER_SOFT :
            (is_pending ? UI_WARNING_SOFT : (is_night ? UI_NIGHT_SOFT : (is_dock ? UI_ACCENT_SOFT : UI_DANGER_SOFT)));
        uint32_t cbd = is_urgent_recovery ? UI_DANGER_BORDER :
            (is_pending ? UI_WARNING_BORDER : (is_night ? UI_NIGHT_BORDER : (is_dock ? UI_ACCENT : UI_DANGER_BORDER)));
        uint32_t cfg = is_urgent_recovery ? UI_DANGER :
            (is_pending ? UI_WARNING_TEXT : (is_night ? UI_NIGHT : (is_dock ? UI_ACCENT : UI_DANGER)));
        fill_round_rect(pixels, stride, card, 14, cbg);
        draw_rect_outline(pixels, stride, card, 14, 1, cbd);

        const char *headline = overview->title;
        const char *subtext = overview->hint;
        char reasons[192], guidance[320];
        if (hot_reload_recovery) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_HOT_RELOAD_RECOVERY_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_HOT_RELOAD_RECOVERY_SUB);
        } else if (hot_reload_pending) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_HOT_RELOAD_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_HOT_RELOAD_SUB);
        } else if (reconfirm) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_RECONFIRM_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_RECONFIRM_SUB);
        } else if (model->recovery_active) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_RECOVERY_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_RECOVERY_SUB);
        } else if (manual_disabled) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_DISABLED_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_DISABLED_SUB);
        } else if (protection_or_failed) {
            headline = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_PROTECTION_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_GUIDE_PROTECTION_SUB);
        } else if (!p->fresh) {
            if (model->waiting) {
                headline = ptc_ui_text(PTC_UI_T_READING_TODAY_S_GAME_STATUS);
                subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_LOADING_SUB);
            } else {
                subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_PENDING_SUB);
            }
        } else if (model->apply_pending_confirmation) {
            subtext = child_pending_reason_text(PTC_UI_ESTIMATE_READBACK);
        } else if (overview->blocked && p->pending_reason != PTC_UI_ESTIMATE_TEMPORARY_UNLOCK) {
            child_format_stop_reasons(overview->reasons, reasons, sizeof(reasons));
            headline = reasons;
            if (overview->reasons == PTC_UI_STOP_DAILY && can_redeem) {
                subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_DAILY_SUB);
            } else if (overview->reasons & PTC_UI_STOP_DOCK) {
                unsigned other = overview->reasons & ~PTC_UI_STOP_DOCK;
                if (other) {
                    char limits[160];
                    child_format_stop_reasons(other, limits, sizeof(limits));
                    snprintf(guidance, sizeof(guidance), ptc_ui_text(PTC_UI_T_DETAIL_SIM_TV_OTHER_FMT), limits);
                    subtext = guidance;
                } else if (tv_can_resume && !p->total_unlimited) {
                    snprintf(guidance, sizeof(guidance), ptc_ui_text(PTC_UI_T_DETAIL_SIM_FOOTER_FMT), (unsigned)p->total_at_stop);
                    subtext = guidance;
                } else subtext = ptc_ui_text(tv_can_resume ? PTC_UI_T_DETAIL_SIM_TV_UNLIMITED : PTC_UI_T_CHILD_UNAVAIL_DOCK_SUB);
            } else if (overview->reasons & PTC_UI_STOP_BEDTIME) {
                subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_BED_SUB);
            } else if (overview->reasons == PTC_UI_STOP_EYE) {
                subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_PENDING_SUB);
            }
        } else if (p->pending_reason == PTC_UI_ESTIMATE_TEMPORARY_UNLOCK) {
            headline = ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_TITLE);
            subtext = ptc_ui_text(PTC_UI_T_CHILD_UNAVAIL_TEMP_UNLOCK_SUB);
        } else {
            headline = child_pending_reason_text(p->pending_reason);
        }

        char fitted_head[160];
        fit_text(fitted_head, sizeof(fitted_head), headline, 20, card.width - 44);
        draw_text_bold(pixels, stride, card.x + 22, card.y + 46, fitted_head, 20, cfg);
        draw_wrapped_text(pixels, stride, card.x + 22, card.y + 82, subtext, 15, card.width - 44, 22, 3, UI_INK);

        if (!p->fresh) {
            char known[512] = "";
            if (model->eye_care_policy.enabled) snprintf(known, sizeof(known), "%s", status->eye);
            if (status->policies.bedtime.state != PTC_POLICY_UNKNOWN && status->policies.bedtime.state != PTC_POLICY_OFF) {
                size_t used = strlen(known);
                snprintf(known + used, sizeof(known) - used, "%s%s", used ? "   /   " : "", status->policies.bedtime.detail);
            }
            fit_text(guidance, sizeof(guidance), known, 14, rw);
            draw_text(pixels, stride, rx, footer_y + 28, guidance, 14, UI_INK);
        } else draw_child_rule_strip(pixels, stride, model, overview, p, rx, footer_y + 11, rx + rw);
    }
}

static void draw_child_balance(uint32_t *pixels, uint32_t stride, const PtcUiModel *model,
                               const PtcUiOverview *overview, uint32_t base)
{
    UiRect box = to_uirect(ptc_ui_child_balance_rect());
    int x = box.x + 20, width = box.width - 40;
    uint32_t track = UI_RGB(ui_mix_rgb(base, 0xFFFFFF, 19));
    draw_line(pixels, stride, x, box.y, x + width, box.y, 1, track);
    char value[64], played[80], source[96], label[64];
    bool limited = overview->total_known && !overview->total_unlimited;
    int total = limited ? model->forecast[0].minutes : 0;
    if (limited) snprintf(value, sizeof(value), ptc_ui_text(PTC_UI_T_CHILD_BAL_FRAC),
        (unsigned)overview->total_remaining, (unsigned)total);
    else snprintf(value, sizeof(value), "%s", overview->balance);
    int vw = measure_text(value, 18);
    fit_text(label, sizeof(label), ptc_ui_text(PTC_UI_T_CHILD_BAL_SHORT), 14, ui_leading_width(width, vw, 10));
    draw_text(pixels, stride, x, box.y + 30, label, 14, UI_HERO_SECONDARY);
    draw_text_bold(pixels, stride, x + width - vw, box.y + 30, value, 18, UI_ON_HERO);
    if (total > 0) {
        UiRect bar = {x, box.y + 44, width, 10};
        fill_round_rect(pixels, stride, bar, 5, track);
        bar.width = (width * overview->total_remaining + total - 1) / total;
        if (bar.width > 0) fill_round_rect(pixels, stride, bar, 5, UI_RGB(0x65E7BD));
    }
    if (!overview->fresh) return;
    const char *src = model->forecast_available && model->forecast[0].day_index == model->day_index ?
        model->forecast[0].rule_source : NULL;
    if (!src || !src[0]) src = model->rule_source;
    if (model->played_minutes_available && model->played_minutes >= 0)
        snprintf(played, sizeof(played), ptc_ui_text(PTC_UI_T_CHILD_PLAYED_SHORT), model->played_minutes);
    else snprintf(played, sizeof(played), "%s", ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED));
    fit_text(source, sizeof(source), ui_rule_source_label(src), 13,
        ui_leading_width(width, measure_text(played, 13), 10));
    draw_text(pixels, stride, x, box.y + 80, played, 13, UI_HERO_SECONDARY);
    draw_text(pixels, stride, x + width - measure_text(source, 13), box.y + 80, source, 13, UI_HERO_SECONDARY);
}

static void draw_child_today_hero(uint32_t *pixels, uint32_t stride, const PtcUiModel *model,
    const PtcUiOverview *overview, const PtcUiTodayProjection *p, const PtcUiHomeDetailsStatus *status,
    bool parent_step, bool can_redeem)
{
    UiRect top = to_uirect(ptc_ui_child_hero_rect());
    UiRect left = {top.x, top.y, ptc_ui_child_balance_rect().w, top.height};
    UiRect right = {top.x + left.width, top.y, top.width - left.width, top.height};
    int x = left.x + 22, width = left.width - 44;
    bool playable = overview->available && !parent_step;
    bool pending = !p->fresh || p->pending_reason != PTC_UI_ESTIMATE_READINGS || parent_step;
    unsigned reasons = pending ? 0 : overview->reasons;
    bool night = (reasons & PTC_UI_STOP_BEDTIME) != 0;
    bool school = (reasons & PTC_UI_STOP_SCHOOL) != 0;
    bool resting = reasons == PTC_UI_STOP_EYE;
    bool exhausted = reasons == PTC_UI_STOP_DAILY;
    uint32_t tone = night ? 0x372268 : resting ? 0x603208 : reasons ? 0x751B35 : 0x263448;
    uint32_t base = ui_mix_rgb(UI_BLENDED(hero), tone, playable ? 8 : 74);
    uint32_t edge = ui_mix_rgb(base, 0x070F22, 28);
    uint32_t dot = UI_RGB(playable ? 0x65E7BD : night ? 0xCEBAFF : resting || !reasons ? 0xFFBF52 : 0xFFA8B3);
    draw_card_shadow(pixels, stride, top, 16);
    fill_round_rect(pixels, stride, top, 16, UI_SURFACE);
    fill_round_rect_gradient(pixels, stride, left, 16, UI_RGB(base), UI_RGB(edge));
    fill_round_rect_gradient(pixels, stride, (UiRect){right.x - 16, left.y, 16, left.height}, 0, UI_RGB(base), UI_RGB(edge));

    const char *title = overview->title;
    const char *label = ptc_ui_text(PTC_UI_T_CHILD_HERO_PENDING);
    const char *value = overview->value;
    const char *unit = NULL;
    char number[24], event[192] = "", fitted[192];
    if (playable) {
        label = ptc_ui_text(PTC_UI_T_CHILD_HERO_PLAYABLE);
        snprintf(number, sizeof(number), "%u", (unsigned)p->continuous_seconds / 60);
        value = number;
        unit = ptc_ui_text(PTC_UI_T_MIN);
        char time[16], reason[144];
        child_format_hhmm(p->now_second + p->continuous_seconds, time, sizeof(time));
        child_format_stop_reasons(p->segment_count > 1 ? PTC_UI_STOP_EYE : p->stop_reasons, reason, sizeof(reason));
        snprintf(event, sizeof(event), "%s  %s", time, reason);
    } else if (parent_step) {
        label = ptc_ui_text(PTC_UI_T_CHILD_HERO_NEXT_STEP);
        value = ptc_ui_text(PTC_UI_T_CHILD_HERO_GO_PARENT);
        if (model->hot_reload_status == PTC_UI_HOT_RELOAD_RECOVERY_REQUIRED) {
            title = ptc_ui_text(PTC_UI_T_REQUIRES_RECOVERY);
            value = ptc_ui_text(PTC_UI_T_CHILD_HERO_REBOOT_HOST);
        } else if (model->hot_reload_status == PTC_UI_HOT_RELOAD_PENDING) title = ptc_ui_text(PTC_UI_T_TO_BE_LOADED);
    } else if (!p->fresh) {
        value = ptc_ui_text(model->waiting ? PTC_UI_T_SYNCING : PTC_UI_T_CHILD_REFRESH);
    } else if (p->pending_reason == PTC_UI_ESTIMATE_TEMPORARY_UNLOCK) {
        label = ptc_ui_text(PTC_UI_T_CHILD_HERO_TEMP_UNLOCK);
    } else if (resting) {
        label = ptc_ui_text(PTC_UI_T_CHILD_HERO_REST_LEFT);
    } else if (reasons) {
        label = ptc_ui_text(PTC_UI_T_CHILD_HERO_BLOCKED);
        if (night || school) {
            label = ptc_ui_text(night ? PTC_UI_T_BEDTIME_ACTIVE : PTC_UI_T_SCHOOL_ACTIVE);
            bool known = night ? status->policies.bedtime.state == PTC_POLICY_ACTIVE :
                model->school_status.current.start_day_index == model->day_index &&
                model->school_status.current.end_minute * 60 > p->now_second;
            if (known) {
                unsigned end = night ? model->bedtime_end_minute : model->school_status.current.end_minute;
                snprintf(number, sizeof(number), "%02u:%02u", end / 60, end % 60);
                value = number;
                snprintf(event, sizeof(event), ptc_ui_text(PTC_UI_T_SCHOOL_END), end / 60, end % 60);
            } else value = ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED);
        } else if (exhausted) value = ptc_ui_text(PTC_UI_T_CHILD_HERO_ENDED);
        else if (reasons & PTC_UI_STOP_EYE) {
            value = ptc_ui_text(PTC_UI_T_DETAIL_REST);
            char other[128];
            child_format_stop_reasons(reasons & ~PTC_UI_STOP_EYE, other, sizeof(other));
            snprintf(event, sizeof(event), "%s  %s", ptc_ui_text(PTC_UI_T_CHILD_OTHER_LIMITS), other);
        }
        else {
            title = ptc_ui_text(PTC_UI_T_DETAIL_STOP_DOCK);
            value = ptc_ui_text(status->policies.mode);
        }
    }
    fit_text(fitted, sizeof(fitted), title, 14, width - 34);
    UiRect pill = {x, left.y + 13, measure_text(fitted, 14) + 34, 27};
    fill_round_rect(pixels, stride, pill, 13, UI_RGB(ui_mix_rgb(base, 0xFFFFFF, 9)));
    fill_round_rect(pixels, stride, (UiRect){x + 10, pill.y + 10, 8, 8}, 4, dot);
    draw_text_bold(pixels, stride, x + 24, pill.y + 19, fitted, 14, UI_ON_HERO);
    fit_text(fitted, sizeof(fitted), label, 15, width);
    draw_text(pixels, stride, x, left.y + 63, fitted, 15, UI_HERO_SECONDARY);
    int size = ui_large_value_size(value, unit, 20, width, 58, 10);
    if (!size) {
        size = 36;
        while (size > 16 && measure_text(value, size) + 1 > width) size -= 2;
    }
    fit_text(fitted, sizeof(fitted), value, size, width - 1);
    draw_text_bold(pixels, stride, x, left.y + 128, fitted, size, UI_ON_HERO);
    if (unit) draw_text_bold(pixels, stride, x + measure_text(fitted, size) + 8, left.y + 126, unit, 20, UI_HERO_SECONDARY);
    const char *feedback = event;
    if (!event[0] && ptc_ui_operation_feedback_visible(model)) feedback = model->message;
    else if (parent_step || model->recovery_active || model->apply_pending_confirmation)
        feedback = ptc_ui_runtime_notice_summary(model);
    fit_text(fitted, sizeof(fitted), feedback, 13, width);
    draw_text(pixels, stride, x, left.y + 158, fitted, 13, UI_HERO_SECONDARY);
    draw_child_balance(pixels, stride, model, overview, edge);
    draw_child_projection_stage(pixels, stride, model, overview, p, right, status, can_redeem);
    draw_rect_outline(pixels, stride, top, 16, 1, UI_BORDER);
}

/* ---------- Tier 2: Spacious Full-Width 7-Day Plan Calendar ---------- */

static void draw_child_forecast_columns(uint32_t *pixels, uint32_t stride, const PtcUiModel *model,
                                        const PtcUiOverview *overview, UiRect container, int64_t now)
{
    draw_card_shadow(pixels, stride, container, 16);
    fill_round_rect(pixels, stride, container, 16, UI_SURFACE);
    draw_rect_outline(pixels, stride, container, 16, 1, UI_BORDER);

    /* Header row */
    draw_child_calendar_icon(pixels, stride, container.x + 26, container.y + 19, UI_ACCENT);
    int title_x = container.x + 44;
    int heading_width = container.width - 60;
    char title[192], summary[160], detail[160];
    int focused_offset = model->child_actions_focused || model->header_language_focused ? -1 : model->child_forecast_focus - 1;
    int active_offset = focused_offset >= 0 ? focused_offset : 0;
    PtcUiChildForecastSource active_source = ptc_ui_child_forecast_source(model, active_offset, now);
    const char *summary_text = ptc_ui_text(PTC_UI_T_REST_AS_PLANNED);
    uint32_t summary_col = UI_MUTED;

    if (focused_offset >= 0 && active_source != PTC_UI_CHILD_FORECAST_UNKNOWN) {
        PtcDayRule rule = child_forecast_rule(model, focused_offset, active_source);
        uint16_t target_day = model->day_index + (uint16_t)focused_offset;
        char date[32], quota[40], bed_part[40] = "", sch_part[40] = "";
        uint16_t bed_min = 0;
        ptc_format_date(target_day, date);
        if (rule.mode == PTC_RULE_MODE_LIMIT)
            snprintf(quota, sizeof(quota), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)rule.minutes);
        else
            snprintf(quota, sizeof(quota), "%s", ptc_ui_text(rule.mode == PTC_RULE_MODE_UNLIMITED ?
                PTC_UI_T_ADJUST_BADGE_UNLIMITED : PTC_UI_T_DISABLED));
        if (child_day_bedtime_start(model, target_day, &bed_min)) {
            char bed_lbl[32];
            snprintf(bed_lbl, sizeof(bed_lbl), ptc_ui_text(PTC_UI_T_CHILD_DAY_BED_FMT),
                     (unsigned)(bed_min / 60), (unsigned)(bed_min % 60));
            snprintf(bed_part, sizeof(bed_part), " / %s", bed_lbl);
        } else snprintf(bed_part, sizeof(bed_part), " / %s", ptc_ui_text(PTC_UI_T_CHILD_NO_BED));
        if (model->school_policy.enabled && model->school_status.available) {
            char sch_lbl[32];
            snprintf(sch_lbl, sizeof(sch_lbl), ptc_ui_text(PTC_UI_T_CHILD_DAY_SCHOOL_FMT),
                     (unsigned)model->school_status.forecast_count[focused_offset]);
            snprintf(sch_part, sizeof(sch_part), " / %s", sch_lbl);
        } else snprintf(sch_part, sizeof(sch_part), " / %s", ptc_ui_text(model->school_policy.enabled ?
            PTC_UI_T_STATUS_TO_CONFIRM : PTC_UI_T_CHILD_RULE_SCHOOL_NONE));
        snprintf(detail, sizeof(detail), "%s%s / %s%s%s",
                 ptc_ui_text(PTC_UI_T_CHILD_VIEWING_PREFIX), date, quota, bed_part, sch_part);
        summary_text = detail;
        summary_col = UI_ACCENT;
    } else if (!overview->fresh) {
        summary_text = ptc_ui_text(PTC_UI_T_REFRESH_STATUS_TO_VIEW_FORECAST_DATA);
    } else if (model->school_policy.enabled) {
        unsigned school_days = 0;
        for (int i = 0; i < 7; ++i) {
            if (model->school_status.forecast_count[i] > 0) ++school_days;
        }
        if (school_days > 0) {
            snprintf(detail, sizeof(detail), ptc_ui_text(PTC_UI_T_CHILD_FORECAST_SCHOOL_COUNT), school_days);
            summary_text = detail;
            summary_col = UI_ACCENT;
        }
    }

    fit_text(summary, sizeof(summary), summary_text, 13, heading_width * 2 / 3);
    int summary_width = measure_text(summary, 13);
    int summary_x = container.x + container.width - 16 - summary_width;
    fit_text(title, sizeof(title), ptc_ui_text(PTC_UI_T_7_DAY_PLAN_BEDTIME_FORECAST), 16,
             ui_leading_width(heading_width, summary_width, 16));
    draw_text_bold(pixels, stride, title_x, container.y + 25, title, 16, UI_INK);
    draw_text(pixels, stride, summary_x, container.y + 25, summary, 13, summary_col);

    /* Compute max quota across known limited days for proportional bars */
    int max_min = 120;
    for (int i = 0; i < (int)PTC_RESULT_FORECAST_DAYS; ++i) {
        PtcUiChildForecastSource src = ptc_ui_child_forecast_source(model, i, now);
        if (src != PTC_UI_CHILD_FORECAST_UNKNOWN) {
            PtcDayRule r = child_forecast_rule(model, i, src);
            if (r.mode == PTC_RULE_MODE_LIMIT && (int)r.minutes > max_min) max_min = r.minutes;
        }
    }

    for (int i = 0; i < (int)PTC_RESULT_FORECAST_DAYS; ++i) {
        UiRect card = to_uirect(ptc_ui_child_forecast_day_rect(i, 1));
        uint16_t target_day = model->day_index + (uint16_t)i;
        PtcUiChildForecastSource source = ptc_ui_child_forecast_source(model, i, now);
        bool unknown = source == PTC_UI_CHILD_FORECAST_UNKNOWN;

        uint16_t yr = 0;
        uint8_t mo = 0, da = 0;
        bool date_ok = ptc_date_from_day_index(target_day, &yr, &mo, &da);
        uint8_t w = ptc_weekday_from_day_index(target_day);
        bool is_weekend = (w == 0 || w == 6);
        bool is_today = (i == 0);
        bool is_tomorrow = (i == 1);
        bool focused = (focused_offset == i);

        /* Today is the primary accent highlight; weekends soft green; normal days neutral. */
        uint32_t card_bg = is_today ? UI_ACCENT_SOFT :
            (is_weekend ? UI_SUCCESS_SOFT : UI_RAISED);
        uint32_t border_col = is_today ? UI_ACCENT :
            (is_weekend ? UI_SUCCESS_BORDER : UI_BORDER);
        draw_control_surface(pixels, stride, card, 12, card_bg, border_col, focused && !unknown, unknown);
        const char *day_title = is_today ? ptc_ui_text(PTC_UI_T_CHILD_TODAY_SHORT) :
            is_tomorrow ? ptc_ui_text(PTC_UI_T_CHILD_TOMORROW_SHORT) : ptc_ui_weekday_label(w);
        char date[16], heading[48];
        if (date_ok && overview->fresh && i <= UINT16_MAX - model->day_index)
            snprintf(date, sizeof(date), "%02u/%02u", mo, da);
        else snprintf(date, sizeof(date), "--/--");
        int date_width = measure_text(date, 12);
        fit_text(heading, sizeof(heading), overview->fresh || is_today ? day_title : "", 14,
            ui_leading_width(card.width - 24, date_width, 6));
        draw_text_bold(pixels, stride, card.x + 12, card.y + 23, heading, 14, is_today ? UI_ACCENT : UI_INK);
        draw_text(pixels, stride, card.x + card.width - 12 - date_width, card.y + 23, date, 12, UI_MUTED);
        const char *origin = ptc_ui_text(unknown ? PTC_UI_T_UNKNOWN_2 :
            source == PTC_UI_CHILD_FORECAST_WEEKLY ? PTC_UI_T_CHILD_BASELINE : PTC_UI_T_CHILD_CONFIRMED);
        draw_text_center(pixels, stride, (UiRect){card.x + 6, card.y + 30, card.width - 12, 18}, origin, 13, UI_MUTED);
        if (unknown) {
            draw_text_center(pixels, stride, (UiRect){card.x + 6, card.y + 54, card.width - 12, 30},
                ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED), 14, UI_MUTED);
            continue;
        }

        /* Quota Value */
        PtcDayRule rule = child_forecast_rule(model, i, source);
        uint32_t val_color = rule.mode == PTC_RULE_MODE_UNLIMITED ? UI_SUCCESS :
            (is_today ? UI_ACCENT : (rule.mode == PTC_RULE_MODE_LIMIT ? UI_INK : UI_MUTED));
        if (rule.mode == PTC_RULE_MODE_LIMIT) {
            char num[16];
            const char *unit = ptc_ui_text(PTC_UI_T_MIN);
            snprintf(num, sizeof(num), "%u", (unsigned)rule.minutes);
            int nsz = 28;
            while (nsz > 18 && measure_text(num, nsz) + measure_text(unit, 13) + 4 > card.width - 24) nsz -= 2;
            int vw = measure_text(num, nsz);
            int uw = measure_text(unit, 13);
            int tx = card.x + (card.width - (vw + uw + 3)) / 2;
            draw_text_bold(pixels, stride, tx, card.y + 78, num, nsz, val_color);
            draw_text(pixels, stride, tx + vw + 3, card.y + 76, unit, 13, UI_MUTED);
        } else {
            char fitted[64];
            const char *lbl = ptc_ui_text(rule.mode == PTC_RULE_MODE_UNLIMITED ?
                PTC_UI_T_ADJUST_BADGE_UNLIMITED : PTC_UI_T_DISABLED);
            fit_text(fitted, sizeof(fitted), lbl, 21, card.width - 14);
            draw_text_center(pixels, stride, (UiRect){card.x + 6, card.y + 54, card.width - 12, 30}, fitted, 21, val_color);
        }

        /* Bottom Bar Area: Today dual-segment played/left vs Other days bedtime + comparison bar */
        UiRect bar = {card.x + 12, card.y + card.height - 18, card.width - 24, 8};
        if (is_today && overview->fresh && rule.mode == PTC_RULE_MODE_LIMIT && rule.minutes > 0 &&
            overview->total_known && model->played_minutes_available && model->played_minutes >= 0) {
            char rem_s[32], used_s[32], f_rem[32], f_used[32];
            snprintf(rem_s, sizeof(rem_s), ptc_ui_text(PTC_UI_T_CHILD_DAY_REM_FMT), (unsigned)overview->total_remaining);
            snprintf(used_s, sizeof(used_s), ptc_ui_text(PTC_UI_T_CHILD_DAY_PLAYED_FMT), model->played_minutes);
            fit_text(f_used, sizeof(f_used), used_s, 11, bar.width / 2 + 6);
            fit_text(f_rem, sizeof(f_rem), rem_s, 11, ui_leading_width(bar.width, measure_text(f_used, 11), 4));
            int rw_rem = measure_text(f_rem, 11);
            int rw_used = measure_text(f_used, 11);
            draw_text_bold(pixels, stride, bar.x, bar.y - 6, f_rem, 11,
                           overview->total_remaining == 0 ? UI_DANGER : UI_ACCENT);
            if (bar.x + rw_rem + 4 <= bar.x + bar.width - rw_used) {
                draw_text(pixels, stride, bar.x + bar.width - rw_used, bar.y - 6, f_used, 11, UI_MUTED);
            }
            fill_round_rect(pixels, stride, bar, 4, UI_BORDER);
            if (overview->total_remaining > 0) {
                int fw = (bar.width * overview->total_remaining + rule.minutes - 1) / rule.minutes;
                fill_round_rect(pixels, stride, (UiRect){bar.x, bar.y, fw, bar.height}, 4, UI_ACCENT);
            }
        } else {
            uint16_t bed_min = 0;
            bool has_bed = child_day_bedtime_start(model, target_day, &bed_min);
            const char *tag = child_forecast_special_tag(model, i, source, is_weekend);
            int right_edge = bar.x + bar.width;
            if (tag && tag[0]) {
                char f_tag[32];
                fit_text(f_tag, sizeof(f_tag), tag, 11, bar.width / 2);
                int tw = measure_text(f_tag, 11);
                draw_text_bold(pixels, stride, right_edge - tw, bar.y - 6, f_tag, 11,
                               is_weekend ? UI_SUCCESS : UI_ACCENT);
                right_edge -= (tw + 6);
            }
            int left_x = bar.x;
            if (has_bed) {
                char bed_t[16];
                snprintf(bed_t, sizeof(bed_t), "%02u:%02u", (unsigned)(bed_min / 60), (unsigned)(bed_min % 60));
                int bed_width = 13 + measure_text(bed_t, 11);
                if (bed_width <= right_edge - left_x) {
                    draw_icon_moon(pixels, stride, left_x + 5, bar.y - 10, 4, UI_NIGHT, card_bg);
                    draw_text(pixels, stride, left_x + 13, bar.y - 6, bed_t, 11, UI_MUTED);
                    left_x += bed_width + 6;
                }
            }
            if (model->school_policy.enabled && model->school_status.forecast_count[i] > 0 && right_edge - left_x >= 32) {
                char sch_t[24];
                snprintf(sch_t, sizeof(sch_t), ptc_ui_text(PTC_UI_T_CHILD_DAY_SCHOOL_FMT),
                         (unsigned)model->school_status.forecast_count[i]);
                char fitted_s[24];
                fit_text(fitted_s, sizeof(fitted_s), sch_t, 11, right_edge - left_x);
                if (fitted_s[0]) draw_text(pixels, stride, left_x, bar.y - 6, fitted_s, 11, UI_ACCENT);
            }

            if (is_today || rule.mode != PTC_RULE_MODE_LIMIT || !rule.minutes) continue;
            fill_round_rect(pixels, stride, bar, 4, is_weekend ? UI_SURFACE : UI_BORDER);
            int bar_width = (bar.width * rule.minutes + max_min - 1) / max_min;
            fill_round_rect(pixels, stride, (UiRect){bar.x, bar.y, bar_width, bar.height}, 4,
                is_weekend ? UI_SUCCESS : UI_CONTROL);
        }
    }
}

/* ---------- Tier 3: Subtle Single-Row Action Bar ---------- */

static void draw_child_action_pill(uint32_t *pixels, uint32_t stride, PtcUiRect target,
                                   const char *key, const char *label, int icon_kind,
                                   bool highlighted, bool completed,
                                   bool selected, bool disabled)
{
    UiRect box = to_uirect(target);
    uint32_t bg = highlighted ? UI_ACCENT : UI_SURFACE;
    uint32_t bd = highlighted ? UI_ACCENT : UI_BORDER;
    uint32_t fg = disabled ? UI_DISABLED : highlighted ? UI_ON_ACCENT : UI_INK;
    uint32_t ic = completed ? UI_SUCCESS : disabled ? UI_DISABLED : highlighted ? UI_ON_ACCENT : UI_ACCENT;

    draw_control_surface(pixels, stride, box, 12, bg, bd, selected, disabled);

    int cy = box.y + box.height / 2;
    int text_x;
    if (key && key[0]) {
        int key_size = 22;
        draw_child_keycap(pixels, stride, box.x + 12, cy - key_size / 2, key_size, key, highlighted && !disabled, disabled);
        draw_child_action_icon_mini(pixels, stride, box.x + 48, cy, icon_kind, ic);
        text_x = box.x + 64;
    } else {
        draw_child_action_icon_mini(pixels, stride, box.x + 22, cy, icon_kind, ic);
        text_x = box.x + 38;
    }

    char fitted[96];
    int text_max = box.x + box.width - 12 - text_x;
    fit_text(fitted, sizeof(fitted), label, 15, text_max);
    draw_text_bold(pixels, stride, text_x, cy + 5, fitted, 15, fg);
}

void draw_child(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    int64_t now = 0;
    uint16_t day = 0;
    int second = 0;
    PtcUiTodayProjection projection;
    PtcUiOverview overview;
    char buffer[128], hint[160], fitted_hint[160];

    child_local_clock(model, &now, &day, &second);
    ptc_ui_project_today(model, now, day, second, &projection);
    ptc_ui_project_overview(model, now, day, second, &overview);

    PtcUiHomeDetailsStatus status;
    ptc_ui_project_home_details_status(model, now, day, second, &status);
    bool enabled[4];
    for (int i = 0; i < 4; ++i) {
        PtcUiRect rect = ptc_ui_child_action_rect(i);
        enabled[i] = ptc_ui_hit_test_at(model, rect.x + rect.w / 2, rect.y + rect.h / 2, now).kind ==
            ptc_ui_child_action_kind(i);
    }
    bool code_unavailable = overview.total_unlimited;

    /* Header */
    draw_header_limited(pixels, stride, ptc_ui_text(PTC_UI_T_SELF_DISCIPLINE_IS_FREEDOM),
                        ptc_ui_text(PTC_UI_T_ARRANGE_TIME_REASONABLY_AND_BE_THE_MASTER),
                        ptc_ui_header_language_rect().x - 124 - 16);
    draw_time_status_bar(pixels, stride, model);
    draw_language_switcher_badge(pixels, stride, to_uirect(ptc_ui_header_language_rect()),
                                 model->header_language_focused);

    bool hot_reload_pending = model->hot_reload_status == PTC_UI_HOT_RELOAD_PENDING &&
        !model->hot_reload_capture_restart;
    bool reconfirm_needed = ptc_ui_runtime_fingerprint_reconfirmation_needed(model);
    bool parent_action_needed = hot_reload_pending ||
        model->hot_reload_status == PTC_UI_HOT_RELOAD_RECOVERY_REQUIRED ||
        reconfirm_needed || model->disable_flag_present ||
        strcmp(model->setup_phase, "protection") == 0 ||
        strcmp(model->setup_phase, "failed") == 0;
    bool redeem_recommended = enabled[0] && overview.total_known && overview.reasons == PTC_UI_STOP_DAILY &&
        !parent_action_needed;
    bool parent_recommended = parent_action_needed || (overview.blocked && !redeem_recommended &&
        overview.reasons != PTC_UI_STOP_EYE && !model->temporary_unlocked && !model->apply_pending_confirmation);
    draw_child_today_hero(pixels, stride, model, &overview, &projection, &status, parent_action_needed, redeem_recommended);
    draw_child_forecast_columns(pixels, stride, model, &overview, to_uirect(ptc_ui_child_forecast_rect()), now);

    for (int i = 0; i < 4; ++i) {
        PtcUiHitKind kind = ptc_ui_child_action_kind(i);
        const char *key = "+";
        const char *label = ptc_ui_text(PTC_UI_T_CHILD_ACT_DETAILS);
        int icon = 2;
        bool highlighted = false;
        bool completed = false;
        bool unavailable = !enabled[i];

        if (kind == PTC_UI_HIT_CHILD_SUBMIT_CODE) {
            key = NULL;
            label = code_unavailable ? ptc_ui_text(PTC_UI_T_CHILD_ACT_CODE_UNLIM) : ptc_ui_text(PTC_UI_T_CHILD_ACT_CODE);
            icon = 0;
            highlighted = redeem_recommended;
        } else if (kind == PTC_UI_HIT_CHILD_BUFFER) {
            key = "X";
            if (enabled[i]) {
                snprintf(buffer, sizeof(buffer), ptc_ui_text(PTC_UI_T_CHILD_ACT_BUF_FMT), (unsigned)model->daily_buffer_minutes);
            } else {
                snprintf(buffer, sizeof(buffer), "%s",
                         ptc_ui_text(!overview.fresh ? PTC_UI_T_CHILD_BUF_PENDING :
                             model->daily_buffer_claimed ? PTC_UI_T_CHILD_ACT_BUF_USED : PTC_UI_T_CHILD_ACT_BUF_NONE));
            }
            label = buffer;
            completed = overview.fresh && model->daily_buffer_claimed;
            icon = completed ? 3 : 1;
        } else if (kind == PTC_UI_HIT_CHILD_PARENT) {
            key = "-";
            label = ptc_ui_text(PTC_UI_T_OVERVIEW_PARENT);
            icon = 4;
            highlighted = parent_recommended;
        }

        draw_child_action_pill(pixels, stride, ptc_ui_child_action_rect(i), key, label, icon,
                               highlighted, completed,
                               !model->header_language_focused && model->child_actions_focused && model->child_action_focus == i,
                               unavailable);
    }

    if (parent_recommended) {
        PtcUiRect prev_rect = ptc_ui_child_action_rect(2);
        PtcUiRect p_rect = ptc_ui_child_action_rect(3);
        int avail_w = p_rect.x - (prev_rect.x + prev_rect.w) - 24;
        if (avail_w > 48) {
            const char *callout = hot_reload_pending ? ptc_ui_text(PTC_UI_T_CHILD_ACT_LOAD_NEW_VERSION) :
                (reconfirm_needed ? ptc_ui_text(PTC_UI_T_CHILD_ACT_RECONFIRM_PARENT) :
                (parent_action_needed ? ptc_ui_text(PTC_UI_T_CHILD_ACT_PARENT_HANDLE) :
                 ptc_ui_text(PTC_UI_T_CHILD_ACT_NEED_PARENT)));
            char need_lbl[96];
            fit_text(need_lbl, sizeof(need_lbl), callout, 13, avail_w);
            int nw = measure_text(need_lbl, 13);
            draw_text(pixels, stride, p_rect.x - nw - 12, p_rect.y + p_rect.h / 2 + 5, need_lbl, 13,
                      parent_action_needed ? UI_WARNING_TEXT : UI_MUTED);
        }
    }

    /* Footer */
    PtcUiRect primary = ptc_ui_child_footer_rect(0);
    bool primary_enabled = ptc_ui_hit_test_at(model, primary.x + primary.w / 2, primary.y + primary.h / 2, now).kind != PTC_UI_HIT_NONE;
    draw_button_label(pixels, stride, to_uirect(primary),
                      ptc_ui_text((model->child_actions_focused || model->header_language_focused || model->child_forecast_focus > 0)
                          ? PTC_UI_T_OVERVIEW_FOCUS : PTC_UI_T_A_ENTER_CODE),
                      18, primary_enabled ? UI_MUTED : UI_DISABLED);
    if (model->update_exit_pending) {
        snprintf(hint, sizeof(hint), "%s", ptc_ui_text(PTC_UI_T_EXITING_CANCEL_UPDATE_CHECK));
    } else if (model->show_parent_shortcut_hint && model->custom_shortcut_enabled)
        ptc_ui_format_custom_shortcut_hint(model->custom_shortcut_label, hint, sizeof(hint));
    else snprintf(hint, sizeof(hint), "%s", ptc_ui_text(PTC_UI_T_STATUS_AUTO_SYNCS_IN_BACKGROUND));
    fit_text(fitted_hint, sizeof(fitted_hint), hint, 18, ptc_ui_child_footer_rect(1).w - 24);
    draw_text_center(pixels, stride, to_uirect(ptc_ui_child_footer_rect(1)), fitted_hint, 18, UI_RGB(UI_BLENDED(text_secondary)));
    draw_button_label(pixels, stride, to_uirect(ptc_ui_child_footer_rect(2)), ptc_ui_text(PTC_UI_T_B_EXIT),
                      18, model->update_exit_pending ? UI_DISABLED : UI_MUTED);
    draw_refresh_footer_button(pixels, stride, ptc_ui_child_refresh_rect(),
        ptc_ui_text(PTC_UI_T_Y_REFRESH), !model->waiting && (!overview.fresh || !overview.total_known),
        ptc_ui_status_refresh_failed(model), false, model->waiting);
}
