#include "ui_state.h"
#include "ui_layout.h"
#include "../ui_language.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../../common/protocol/error_code.h"
#include "../../common/rules/holiday_calendar.h"
#include "../../common/time/ptc_time.h"

void ptc_ui_format_usage_history(const PtcUiModel *model, bool direct, char *out, size_t out_size)
{
    bool available = direct ? model->usage_direct_present && model->usage_direct_days_30 > 0 : model->usage_summary_available;
    if (!available) {
        snprintf(out, out_size, "%s", ptc_ui_text(direct ? PTC_UI_T_HISTORY_CONSOLE_UNKNOWN : PTC_UI_T_HISTORY_ESTIMATE_UNKNOWN));
        return;
    }
    snprintf(out, out_size, ptc_ui_text(direct ? PTC_UI_T_HISTORY_CONSOLE_FMT : PTC_UI_T_HISTORY_ESTIMATE_FMT),
        (unsigned long)(direct ? model->usage_direct_minutes_7 : model->usage_consumed_minutes_7),
        (unsigned)(direct ? model->usage_direct_days_7 : model->usage_known_days_7),
        (unsigned long)(direct ? model->usage_direct_minutes_30 : model->usage_consumed_minutes_30),
        (unsigned)(direct ? model->usage_direct_days_30 : model->usage_known_days_30),
        direct && !model->usage_latest_available ? ptc_ui_text(PTC_UI_T_HISTORY_READ_FAILED) : "");
}

static bool direct_grant_preview(const PtcUiModel *model, uint16_t minutes, uint64_t *base, uint64_t *target)
{
    const uint64_t minute_ns = UINT64_C(60000000000);
    uint64_t used_ceiling;
    if (!model->played_minutes_available || !model->forecast_available ||
        model->forecast[0].day_index != model->day_index || model->usage_ns > INT64_MAX ||
        model->forecast[0].minutes > 1440 ||
        (model->forecast[0].mode != PTC_RULE_MODE_LIMIT &&
         model->forecast[0].mode != PTC_RULE_MODE_UNLIMITED)) return false;
    *base = model->forecast[0].mode == PTC_RULE_MODE_LIMIT ? model->forecast[0].minutes : 0;
    used_ceiling = model->usage_ns / minute_ns + (model->usage_ns % minute_ns != 0);
    if (used_ceiling > *base) *base = used_ceiling;
    if (*base > 1440) *base = 1440;
    *target = *base + minutes;
    if (*target > 1440) *target = 1440;
    return true;
}

int ptc_ui_preview_effective_add_minutes(const PtcUiModel *model)
{
    uint64_t base, target;
    if (!model || model->operation != PTC_UI_OPERATION_ADD_TODAY_MINUTES) return -1;
    if (!model->usage_present) return model->draft_minutes;
    return direct_grant_preview(model, model->draft_minutes, &base, &target) ? (int)(target - base) : -1;
}

int ptc_ui_preview_added_remaining_minutes(const PtcUiModel *model, uint16_t minutes)
{
    if (model->usage_present) {
        const uint64_t minute_ns = UINT64_C(60000000000);
        uint64_t base, target;
        if (!direct_grant_preview(model, minutes, &base, &target)) return -1;
        return target * minute_ns > model->usage_ns
            ? (int)((target * minute_ns - model->usage_ns) / minute_ns) : 0;
    }
    if (model->remaining_available && model->remaining_minutes >= 0)
        return model->remaining_minutes + (int)minutes;
    return -1;
}

int ptc_ui_preview_remaining_minutes(const PtcUiModel *model)
{
    int remaining;
    if (!model) {
        return 0;
    }

    if (model->operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES) {
        return ptc_ui_preview_added_remaining_minutes(model, model->draft_minutes);
    }

    if (!model->played_minutes_available || model->played_minutes < 0) {
        return -1;
    }
    remaining = (int)model->draft_minutes;
    if (model->played_minutes_available && model->played_minutes >= 0) {
        remaining = (int)model->draft_minutes - model->played_minutes;
        if (remaining < 0) {
            remaining = 0;
        }
    }
    return remaining;
}

void ptc_ui_mark_status_updated(PtcUiModel *model, int64_t now)
{
    if (!model) {
        return;
    }
    model->status_updated_at = now > 0 ? now : 0;
}

int64_t ptc_ui_status_age_seconds(const PtcUiModel *model, int64_t now)
{
    if (!model || !model->status_loaded || model->status_updated_at <= 0) {
        return -1;
    }
    if (now < model->status_updated_at) return -1;
    if (now == model->status_updated_at) {
        return 0;
    }
    return now - model->status_updated_at;
}

bool ptc_ui_status_is_fresh(const PtcUiModel *model, int64_t now)
{
    int64_t age = ptc_ui_status_age_seconds(model, now);
    return model && age >= 0 && age <= 120 && model->error_code == 0 &&
        (!model->usage_present || !model->played_minutes_available ||
         (model->usage_captured_at > 0 && now >= model->usage_captured_at &&
          now - model->usage_captured_at <= 120)) &&
        strcmp(model->result_status, "error") != 0;
}

bool ptc_ui_status_refresh_failed(const PtcUiModel *model)
{
    return model && (model->home_details_refresh_failed || model->quota_refresh_failed ||
        model->error_code != 0 || strcmp(model->result_status, "error") == 0);
}

bool ptc_ui_status_needs_refresh(const PtcUiModel *model, int64_t now)
{
    if (!model || model->waiting) return false;
    return !ptc_ui_status_is_fresh(model, now) ||
        model->home_details_refresh_failed || model->quota_refresh_failed;
}

PtcUiChildForecastSource ptc_ui_child_forecast_source(const PtcUiModel *model, int offset, int64_t now)
{
    if (!ptc_ui_status_is_fresh(model, now) || ptc_ui_status_refresh_failed(model) || model->waiting ||
        offset < 0 || offset >= (int)PTC_RESULT_FORECAST_DAYS ||
        offset > UINT16_MAX - model->day_index) return PTC_UI_CHILD_FORECAST_UNKNOWN;
#ifndef PTC_UI_PREVIEW_WALL_TIME
    /* The first column is today, even during the 120 s straddling midnight. */
    time_t clock = (time_t)now;
    struct tm *local = localtime(&clock);
    uint16_t day;
    if (!local || !ptc_day_index_from_date(local->tm_year + 1900, local->tm_mon + 1, local->tm_mday, &day) ||
        day != model->day_index) return PTC_UI_CHILD_FORECAST_UNKNOWN;
#endif
    if (model->forecast_available && model->forecast[offset].day_index == model->day_index + offset)
        return PTC_UI_CHILD_FORECAST_CONFIRMED;
    if (offset > 0 && model->weekly_baseline_available) return PTC_UI_CHILD_FORECAST_WEEKLY;
    return PTC_UI_CHILD_FORECAST_UNKNOWN;
}

void ptc_ui_move_child_forecast_focus(PtcUiModel *model, int direction, int64_t now)
{
    const int start = model->child_forecast_focus - 1;
    const int step = direction < 0 ? -1 : 1;
    for (int i = start + step; i >= 0 && i < (int)PTC_RESULT_FORECAST_DAYS; i += step) {
        if (ptc_ui_child_forecast_source(model, i, now) != PTC_UI_CHILD_FORECAST_UNKNOWN) {
            model->child_forecast_focus = i + 1;
            return;
        }
    }
    if (ptc_ui_child_forecast_source(model, start, now) == PTC_UI_CHILD_FORECAST_UNKNOWN)
        model->child_forecast_focus = 0;
}

static int today_min(int a, int b) { return a < b ? a : b; }

static bool today_status_fresh(const PtcUiModel *model, int64_t now, uint16_t day)
{
    return model && ptc_ui_status_is_fresh(model, now) &&
        !ptc_ui_status_refresh_failed(model) && !model->waiting && day == model->day_index;
}

void ptc_ui_project_home_details_status(const PtcUiModel *model, int64_t now,
    uint16_t day, int second, PtcUiHomeDetailsStatus *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->fresh = second >= 0 && second < 86400 && today_status_fresh(model, now, day);
    out->eye_badge = PTC_UI_T_TO_BE_CONFIRMED;
    snprintf(out->quota, sizeof(out->quota), "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM));
    snprintf(out->usage, sizeof(out->usage), "%s: %s", ptc_ui_text(PTC_UI_T_CONSOLE_USAGE),
        ptc_ui_text(out->fresh ? PTC_UI_T_UNAVAILABLE : PTC_UI_T_STATUS_TO_CONFIRM));
    snprintf(out->buffer, sizeof(out->buffer), "%s", ptc_ui_text(PTC_UI_T_AUTONOMY_STATUS_PENDING));
    snprintf(out->eye, sizeof(out->eye), "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH));
    bool display_usable = model && day == model->day_index && second >= 0 && second < 86400 &&
        ptc_ui_status_age_seconds(model, now) >= 0;
    ptc_ui_project_policy_status(display_usable ? model : NULL, now, day, second, &out->policies);
    if (!out->fresh) {
        if (display_usable && model->eye_care_policy.enabled)
            ptc_ui_format_eye_care_cycle(model, now, out->eye, sizeof(out->eye));
        return;
    }

    out->usage_available = model->played_minutes_available && model->played_minutes >= 0;
    if (out->usage_available) snprintf(out->usage, sizeof(out->usage),
        ptc_ui_text(model->usage_present ? PTC_UI_T_CONSOLE_USAGE_U_MIN : PTC_UI_T_DETAIL_USED_LABEL),
        (unsigned)model->played_minutes);
    if (model->forecast_available && model->forecast[0].day_index == day) {
        const PtcResultForecastDay *quota = &model->forecast[0];
        if (quota->mode == PTC_RULE_MODE_UNLIMITED) {
            snprintf(out->quota, sizeof(out->quota), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
            out->usage_progress_percent = 100;
        } else if (quota->mode == PTC_RULE_MODE_LIMIT && quota->minutes <= 1440) {
            snprintf(out->quota, sizeof(out->quota), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)quota->minutes);
            if (out->usage_available && quota->minutes > 0) {
                int64_t percent = (int64_t)model->played_minutes * 100 / quota->minutes;
                out->usage_progress_percent = percent > 100 ? 100 : (int)percent;
            }
        }
    }
    if (model->daily_buffer_available && model->daily_buffer_minutes > 0)
        snprintf(out->buffer, sizeof(out->buffer), ptc_ui_text(PTC_UI_T_DETAIL_BUFFER_CLAIMABLE_FMT),
            (unsigned)model->daily_buffer_minutes);
    else snprintf(out->buffer, sizeof(out->buffer), "%s", ptc_ui_text(
        model->daily_buffer_minutes == 0 ? PTC_UI_T_AUTONOMY_STATUS_OFF : PTC_UI_T_THERE_ARE_NO_AUTONOMOUS_BUFFERS_TO_CLAIM));

    ptc_ui_format_eye_care_cycle(model, now, out->eye, sizeof(out->eye));
    if (!model->eye_care_policy.enabled || strcmp(model->eye_care_phase, "off") == 0) {
        out->eye_badge = PTC_UI_T_DISABLED_2;
        out->eye_state = PTC_POLICY_OFF;
    } else if (strcmp(model->eye_care_phase, "playing") == 0 &&
        model->eye_care_used_minutes < model->eye_care_policy.play_minutes) {
        out->eye_badge = PTC_UI_T_DETAIL_TAG_ACTIVE;
        out->eye_state = PTC_POLICY_AVAILABLE;
    } else if (strcmp(model->eye_care_phase, "resting") == 0 && model->eye_care_break_id &&
        (int64_t)model->eye_care_rest_remaining_seconds > ptc_ui_status_age_seconds(model, now)) {
        out->eye_badge = PTC_UI_T_EYE_CARE_BADGE_RESTING;
        out->eye_state = PTC_POLICY_WAITING;
    } else if (strcmp(model->eye_care_phase, "paused") == 0) {
        out->eye_badge = PTC_UI_T_ADJUST_BADGE_PAUSED;
        out->eye_state = PTC_POLICY_PENDING;
    }
}

static void today_segment(PtcUiTodayProjection *out, int start, int end, bool resting)
{
    if (end <= start || out->segment_count >= PTC_UI_USAGE_SEGMENTS_MAX) return;
    out->segments[out->segment_count++] = (PtcUiUsageSegment){start, end, resting};
}

void ptc_ui_project_today(const PtcUiModel *model, int64_t now,
    uint16_t local_day_index, int second_of_day, PtcUiTodayProjection *out)
{
    PtcRules rules;
    int bedtime_second = 86400, total, dock, eye, cursor, first_rest = 0;
    bool dock_counts, eye_on;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->continuous_seconds = -1;
    out->total_at_stop = -1;
    if (!model || second_of_day < 0 || second_of_day >= 86400) return;
    out->now_second = out->stop_second = second_of_day;
    ptc_ui_build_plan_rules(model, PTC_UI_PLAN_SAVED, &rules);
    out->fresh = today_status_fresh(model, now, local_day_index);
    if (ptc_ui_status_refresh_failed(model) || model->waiting) out->pending_reason = PTC_UI_ESTIMATE_REFRESH;
    else if (local_day_index != model->day_index) out->pending_reason = PTC_UI_ESTIMATE_DATE;
    else if (ptc_ui_status_age_seconds(model, now) > 120) out->pending_reason = PTC_UI_ESTIMATE_STALE;

    /* Overnight intervals belong to their start day, including calendar overrides. */
    if (rules.bedtime.enabled) for (int i = -1; i <= 0; ++i) {
        if (i == -1 && local_day_index == 0) continue;
        uint16_t day = (uint16_t)(local_day_index + i);
        PtcEffectiveBedtime b = ptc_bedtime_resolve_start_day(&rules, day,
            ptc_weekday_from_day_index(day));
        if (!b.window.enabled) continue;
        int start = i * 86400 + b.window.start_minute * 60;
        int end = (i + 1) * 86400 + b.window.end_minute * 60;
        uint64_t id = ptc_bedtime_window_instance_id(day, b.window.start_minute);
        bool skipped = out->fresh && ((model->bedtime_skipped_window_available &&
            model->bedtime_skipped_window_instance_id == id) ||
            (model->bedtime_active && model->bedtime_skipped && model->bedtime_window_instance_id == id));
        start = start < 0 ? 0 : start;
        end = end > 86400 ? 86400 : end;
        if (end <= start) continue;
        out->sleep[out->sleep_count++] = (PtcUiSleepInterval){start, end, skipped};
        if (!skipped && end > second_of_day)
            bedtime_second = today_min(bedtime_second, start < second_of_day ? second_of_day : start);
    }
    if (!out->fresh) return;
    int school_second = 86400;
    bool school_crossed = false;
    if (model->school_status.next.active && model->school_status.next.start_day_index == local_day_index) {
        int start = model->school_status.next.start_minute * 60;
        if (start < second_of_day) {
            school_second = second_of_day;
            school_crossed = true;
        } else {
            school_second = start;
        }
    }
    const int schedule_second = today_min(bedtime_second, school_second);
    /* Forecast carries today's allowance even while the system timer is capped
       by a health rule or temporarily unlocked. Neither changes that allowance. */
    out->total_unlimited = model->forecast_available && model->forecast[0].day_index == local_day_index &&
        model->forecast[0].mode == PTC_RULE_MODE_UNLIMITED;
    if (out->total_unlimited) out->total_known = true;
    else if (model->forecast_available && model->forecast[0].day_index == local_day_index &&
        model->forecast[0].mode == PTC_RULE_MODE_LIMIT && model->forecast[0].minutes <= 1440 &&
        model->played_minutes_available && model->played_minutes >= 0) {
        out->total_known = true;
        out->total_remaining = model->forecast[0].minutes - model->played_minutes;
        if (out->total_remaining < 0) out->total_remaining = 0;
    }
    bool dock_on = rules.dock_policy.force_docked || rules.dock_policy.undocked_limit_enabled;
    out->undocked_unlimited = !dock_on || model->dock_waived_today;
    out->undocked_known = out->undocked_unlimited || (model->dock_available &&
        (rules.dock_policy.force_docked || model->undocked_usage_available));
    if (!out->undocked_unlimited && out->undocked_known)
        out->undocked_remaining = rules.dock_policy.force_docked ? 0 :
            (model->undocked_remaining_minutes > 0 ? model->undocked_remaining_minutes : 0);
    if (model->daily_restriction_active || (out->total_known && !out->total_unlimited && out->total_remaining == 0))
        out->active_reasons |= PTC_UI_STOP_DAILY;
    if (model->bedtime_active && !model->bedtime_skipped) out->active_reasons |= PTC_UI_STOP_BEDTIME;
    if (model->school_status.current.active) out->active_reasons |= PTC_UI_STOP_SCHOOL;
    if (rules.eye_care.enabled && strcmp(model->eye_care_phase, "resting") == 0)
        out->active_reasons |= PTC_UI_STOP_EYE;
    if (model->dock_restriction_active) out->active_reasons |= PTC_UI_STOP_DOCK;
    out->conditions[0] = out->active_reasons & PTC_UI_STOP_DAILY ? PTC_UI_CONDITION_BLOCK :
        !out->total_known ? PTC_UI_CONDITION_UNKNOWN : out->total_unlimited ? PTC_UI_CONDITION_OFF : PTC_UI_CONDITION_PASS;
    bool school_skipped_now = model->school_status.skipped.active &&
        model->school_status.skipped.start_day_index == local_day_index &&
        second_of_day >= model->school_status.skipped.start_minute * 60 &&
        second_of_day < model->school_status.skipped.end_minute * 60;
    out->conditions[1] = !rules.bedtime.enabled && !rules.school.enabled ? PTC_UI_CONDITION_OFF :
        out->active_reasons & (PTC_UI_STOP_BEDTIME | PTC_UI_STOP_SCHOOL) ? PTC_UI_CONDITION_BLOCK :
        (model->bedtime_skipped || school_skipped_now) ? PTC_UI_CONDITION_WAIVED : PTC_UI_CONDITION_PASS;
    out->conditions[2] = !rules.eye_care.enabled ? PTC_UI_CONDITION_OFF :
        out->active_reasons & PTC_UI_STOP_EYE ? PTC_UI_CONDITION_BLOCK :
        strcmp(model->eye_care_phase, "playing") == 0 ? PTC_UI_CONDITION_PASS : PTC_UI_CONDITION_UNKNOWN;
    out->conditions[3] = !dock_on ? PTC_UI_CONDITION_OFF :
        model->dock_waived_today ? PTC_UI_CONDITION_WAIVED :
        out->active_reasons & PTC_UI_STOP_DOCK ? PTC_UI_CONDITION_BLOCK :
        !model->dock_available || strcmp(model->operation_mode, "unknown") == 0 ? PTC_UI_CONDITION_UNKNOWN :
        strcmp(model->operation_mode, "docked") == 0 || out->undocked_known ? PTC_UI_CONDITION_PASS : PTC_UI_CONDITION_UNKNOWN;
    if (out->active_reasons) out->continuous_seconds = 0;
    if (model->recovery_active || model->apply_pending_confirmation || model->disable_flag_present ||
        model->temporary_unlocked || strcmp(model->setup_phase, "active") != 0) {
        out->pending_reason = model->recovery_active ? PTC_UI_ESTIMATE_RECOVERY :
            model->apply_pending_confirmation ? PTC_UI_ESTIMATE_READBACK :
            (!model->disable_flag_present && strcmp(model->setup_phase, "active") == 0 &&
             model->temporary_unlocked) ? PTC_UI_ESTIMATE_TEMPORARY_UNLOCK :
            PTC_UI_ESTIMATE_RUNTIME;
        for (int i = 0; i < 4; ++i)
            if (out->conditions[i] == PTC_UI_CONDITION_PASS) out->conditions[i] = PTC_UI_CONDITION_UNKNOWN;
        return;
    }
    if (model->waiting || !out->total_known || !model->dock_available ||
        (strcmp(model->operation_mode, "docked") != 0 && strcmp(model->operation_mode, "undocked") != 0)) return;
    dock_counts = dock_on && !model->dock_waived_today && strcmp(model->operation_mode, "undocked") == 0;
    if (dock_counts && !out->undocked_known) return;
    if (out->active_reasons & ~PTC_UI_STOP_EYE) {
        out->simulation_available = true;
        out->stop_reasons = out->active_reasons;
        out->total_at_stop = out->total_unlimited ? -1 : out->total_remaining;
        return;
    }
    eye_on = rules.eye_care.enabled;
    if (eye_on && rules.eye_care.play_minutes == 0) return;
    if (eye_on && strcmp(model->eye_care_phase, "resting") == 0) {
        int64_t remaining = model->eye_care_rest_remaining_seconds - ptc_ui_status_age_seconds(model, now);
        if (remaining <= 0 || !model->eye_care_break_id) return;
        first_rest = remaining > 86400 ? 86400 : (int)remaining;
    } else if (eye_on && (strcmp(model->eye_care_phase, "playing") != 0 ||
        model->eye_care_used_minutes >= rules.eye_care.play_minutes)) return;
    if ((model->blocked_today == 1 || model->restricted_now == 1) && !out->active_reasons) return;
    if (school_crossed) {
        out->pending_reason = PTC_UI_ESTIMATE_REFRESH;
        return;
    }
    total = out->total_unlimited ? INT_MAX : out->total_remaining * 60;
    dock = dock_counts ? out->undocked_remaining * 60 : INT_MAX;
    eye = eye_on ? (rules.eye_care.play_minutes - (first_rest ? 0 : model->eye_care_used_minutes)) * 60 : INT_MAX;
    cursor = second_of_day;
    out->simulation_available = true;
    if (first_rest) {
        int end = today_min(cursor + first_rest, schedule_second);
        today_segment(out, cursor, end, true);
        cursor = end;
    }
    while (cursor < 86400) {
        if (total == 0) out->stop_reasons |= PTC_UI_STOP_DAILY;
        if (dock == 0) out->stop_reasons |= PTC_UI_STOP_DOCK;
        if (cursor >= bedtime_second && bedtime_second < 86400) out->stop_reasons |= PTC_UI_STOP_BEDTIME;
        if (cursor >= school_second && school_second < 86400) out->stop_reasons |= PTC_UI_STOP_SCHOOL;
        if (out->stop_reasons) break;
        int duration = today_min(today_min(total, dock), today_min(eye, schedule_second - cursor));
        duration = today_min(duration, 86400 - cursor);
        if (out->continuous_seconds < 0) out->continuous_seconds = duration;
        today_segment(out, cursor, cursor + duration, false);
        cursor += duration;
        if (total != INT_MAX) total -= duration;
        if (dock != INT_MAX) dock -= duration;
        if (eye != INT_MAX) eye -= duration;
        if (!total) out->stop_reasons |= PTC_UI_STOP_DAILY;
        if (!dock) out->stop_reasons |= PTC_UI_STOP_DOCK;
        if (cursor >= bedtime_second && bedtime_second < 86400) out->stop_reasons |= PTC_UI_STOP_BEDTIME;
        if (cursor >= school_second && school_second < 86400) out->stop_reasons |= PTC_UI_STOP_SCHOOL;
        if (out->stop_reasons || cursor == 86400) break;
        if (eye == 0) {
            int end = today_min(cursor + rules.eye_care.rest_minutes * 60, schedule_second);
            end = today_min(end, 86400);
            if (end == cursor) { out->simulation_available = false; break; }
            today_segment(out, cursor, end, true);
            cursor = end;
            eye = rules.eye_care.play_minutes * 60;
        }
    }
    if (cursor == 86400) out->stop_reasons |= PTC_UI_STOP_DAY_END;
    out->stop_second = cursor;
    out->total_at_stop = total == INT_MAX ? -1 : total / 60;
}

void ptc_ui_project_overview(const PtcUiModel *model, int64_t now,
    uint16_t day, int second, PtcUiOverview *out)
{
    PtcUiTodayProjection p;
    memset(out, 0, sizeof(*out));
    out->state = PTC_POLICY_UNKNOWN;
    snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_PENDING));
    snprintf(out->value, sizeof(out->value), "%s", ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED));
    snprintf(out->balance, sizeof(out->balance), "%s", ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED));
    snprintf(out->hint, sizeof(out->hint), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_REFRESH));
    ptc_ui_project_today(model, now, day, second, &p);
    out->fresh = p.fresh;
    if (!p.fresh) return;
    out->total_known = p.total_known;
    out->total_unlimited = p.total_unlimited;
    out->total_remaining = p.total_remaining;
    out->reasons = p.active_reasons;
    if (p.total_known) {
        if (p.total_unlimited) snprintf(out->balance, sizeof(out->balance), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
        else snprintf(out->balance, sizeof(out->balance), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)p.total_remaining);
    }
    bool runtime = !model->disable_flag_present && !model->recovery_active &&
        !model->apply_pending_confirmation && !model->temporary_unlocked &&
        strcmp(model->setup_phase, "active") == 0;
    bool known = true;
    for (int i = 0; i < 4; ++i) if (p.conditions[i] == PTC_UI_CONDITION_UNKNOWN) known = false;
    out->blocked = p.active_reasons != 0;
    out->available = runtime && known && !out->blocked && p.simulation_available && p.continuous_seconds > 0;
    if (!runtime) {
        if (ptc_ui_runtime_fingerprint_reconfirmation_needed(model)) {
            snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(PTC_UI_T_RECONFIRM_BADGE));
            snprintf(out->hint, sizeof(out->hint), "%s", ptc_ui_text(PTC_UI_T_RECONFIRM_NOTICE_SUMMARY));
            return;
        }
        if (!model->disable_flag_present && !model->recovery_active &&
            !model->apply_pending_confirmation && strcmp(model->setup_phase, "active") == 0 &&
            model->temporary_unlocked) {
            out->state = PTC_POLICY_PENDING;
            snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_TITLE));
            snprintf(out->value, sizeof(out->value), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_VALUE));
            snprintf(out->hint, sizeof(out->hint), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_HINT));
            return;
        }
        PtcUiTextId title = model->disable_flag_present ? PTC_UI_T_CONTROL_IS_DISABLED :
            model->recovery_active ? PTC_UI_T_RECOVERING :
            model->apply_pending_confirmation ? PTC_UI_T_WAITING_FOR_EFFECT : PTC_UI_T_OVERVIEW_PENDING;
        snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(title));
        return;
    }
    if (out->blocked) {
        unsigned count = 0;
        for (unsigned bit = 1; bit <= PTC_UI_STOP_SCHOOL; bit <<= 1) if (p.active_reasons & bit) ++count;
        out->state = p.active_reasons == PTC_UI_STOP_EYE ? PTC_POLICY_WAITING : PTC_POLICY_ACTIVE;
        if (count > 1) {
            snprintf(out->title, sizeof(out->title), ptc_ui_text(PTC_UI_T_OVERVIEW_MULTI), count);
            snprintf(out->value, sizeof(out->value), ptc_ui_text(PTC_UI_T_OVERVIEW_COUNT), count);
        } else {
            PtcUiTextId title = p.active_reasons & PTC_UI_STOP_EYE ? PTC_UI_T_OVERVIEW_REST :
                p.active_reasons & PTC_UI_STOP_BEDTIME ? PTC_UI_T_BEDTIME_ACTIVE :
                p.active_reasons & PTC_UI_STOP_SCHOOL ? PTC_UI_T_SCHOOL_ACTIVE :
                p.active_reasons & PTC_UI_STOP_DOCK ? PTC_UI_T_DETAIL_STOP_DOCK : PTC_UI_T_DETAIL_STOP_DAILY;
            snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(title));
            snprintf(out->value, sizeof(out->value), "%s", ptc_ui_text(PTC_UI_T_DETAIL_BLOCKED));
            if (p.active_reasons == PTC_UI_STOP_EYE) {
                int remaining = (int)((int64_t)model->eye_care_rest_remaining_seconds - ptc_ui_status_age_seconds(model, now));
                if (!model->eye_care_break_id || model->eye_care_rest_remaining_seconds > model->eye_care_policy.rest_minutes * 60)
                    remaining = 0;
                if (remaining > 0) snprintf(out->value, sizeof(out->value), "%02d:%02d", remaining / 60, remaining % 60);
                else snprintf(out->value, sizeof(out->value), "%s", ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED));
            }
        }
        snprintf(out->hint, sizeof(out->hint), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_INDEPENDENT));
    } else if (out->available) {
        out->state = PTC_POLICY_AVAILABLE;
        snprintf(out->title, sizeof(out->title), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_AVAILABLE));
        if (p.simulation_available && p.continuous_seconds >= 0) {
            /* Continuous use stops at the first actual projected boundary; it
             * never reuses the daily balance as a promise of uninterrupted play. */
            snprintf(out->value, sizeof(out->value), ptc_ui_text(PTC_UI_T_U_MIN), (unsigned)(p.continuous_seconds / 60));
            snprintf(out->hint, sizeof(out->hint), "%s", ptc_ui_text(PTC_UI_T_OVERVIEW_CONTINUOUS));
        }
    }
}

static bool countdown_same_day(const PtcUiModel *model, int64_t now)
{
    if (ptc_ui_status_age_seconds(model, now) < 0) return false;
    time_t captured = (time_t)model->status_updated_at;
    time_t current = (time_t)now;
    struct tm *local = localtime(&captured);
    if (!local) return false;
    int year = local->tm_year, day = local->tm_yday;
    local = localtime(&current);
    return local && local->tm_year == year && local->tm_yday == day;
}

void ptc_ui_format_eye_care_cycle(const PtcUiModel *model, int64_t now,
    char *out, size_t out_size)
{
    PtcUiTextId id;
    PtcUiTextArg arg;
    if (!out || out_size == 0) return;
    out[0] = '\0';
    /* Expiry and failed refresh do not erase a known countdown. This display
       does not authorize actions or extrapolate play usage from wall time. */
    if (!countdown_same_day(model, now) || (!ptc_ui_status_is_fresh(model, now) &&
        strcmp(model->eye_care_phase, "playing") != 0 &&
        strcmp(model->eye_care_phase, "resting") != 0)) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH));
        return;
    }
    if (!model->eye_care_policy.enabled || strcmp(model->eye_care_phase, "off") == 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_OFF));
        return;
    }
    if (strcmp(model->eye_care_phase, "paused") == 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_PAUSED));
        return;
    }
    if (strcmp(model->eye_care_phase, "playing") == 0) {
        unsigned remaining = model->eye_care_used_minutes >= model->eye_care_policy.play_minutes
            ? 0u : (unsigned)(model->eye_care_policy.play_minutes - model->eye_care_used_minutes);
        if (remaining == 0) {
            snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH));
            return;
        }
        id = PTC_UI_T_EYE_CARE_PLAY_COUNTDOWN_NAMED;
        arg = PTC_UI_TEXT_NUMBER("minutes", remaining);
        (void)ptc_ui_text_format(id, out, out_size, &arg, 1);
        return;
    }
    if (strcmp(model->eye_care_phase, "resting") == 0) {
        int64_t remaining;
        int64_t age = ptc_ui_status_age_seconds(model, now);
        remaining = (int64_t)model->eye_care_rest_remaining_seconds - age;
        if (remaining <= 0 || model->eye_care_break_id == 0 ||
            model->eye_care_rest_remaining_seconds > model->eye_care_policy.rest_minutes * 60) {
            snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH));
            return;
        }
        id = PTC_UI_T_EYE_CARE_REST_COUNTDOWN_NAMED;
        char seconds[3];
        snprintf(seconds, sizeof(seconds), "%02u", (unsigned)(remaining % 60));
        PtcUiTextArg args[] = {
            PTC_UI_TEXT_NUMBER("minutes", remaining / 60),
            PTC_UI_TEXT_STRING("seconds", seconds)
        };
        (void)ptc_ui_text_format(id, out, out_size, args, 2);
        return;
    }
    snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_UNKNOWN));
}

const char *ptc_ui_today_action_unavailable_reason(const PtcUiModel *model,
    int index, int64_t now)
{
    if (index == 7) {
        if (!ptc_ui_status_is_fresh(model, now) || !model->dock_available)
            return ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM);
        if (model->dock_waived_today) return ptc_ui_text(PTC_UI_T_DOCK_WAIVED);
        return model->dock_policy.force_docked || model->dock_policy.undocked_limit_enabled
            ? NULL : ptc_ui_text(PTC_UI_T_DOCK_OFF);
    }
    if (index == 6) {
        int64_t age;
        if (!ptc_ui_status_is_fresh(model, now))
            return ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH);
        if (!model->eye_care_policy.enabled)
            return ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP_OFF);
        if (strcmp(model->eye_care_phase, "resting") != 0)
            return ptc_ui_text(PTC_UI_T_EYE_CARE_SKIP_NOT_RESTING);
        age = ptc_ui_status_age_seconds(model, now);
        if (model->eye_care_break_id == 0 ||
            (!model->disable_flag_present && (int64_t)model->eye_care_rest_remaining_seconds <= age))
            return ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH);
        if ((model->bedtime_active && !model->bedtime_skipped) || model->school_status.current.active ||
            model->daily_restriction_active)
            return ptc_ui_text(PTC_UI_T_EYE_CARE_LIMIT_PRIORITY);
        return NULL;
    }
    if (!ptc_ui_status_is_fresh(model, now)) return NULL;
    if ((index == 1 || index == 2) && model->dock_restriction_active)
        return ptc_ui_text(PTC_UI_T_DOCK_CONNECT);
    if ((index == 1 || index == 2) && model->school_status.current.active)
        return ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE);
    if (index == 1 && model->unrestricted_today == 1)
        return ptc_ui_text(PTC_UI_T_NO_TIME_LIMIT_TODAY_NO_GRANT_REQUIRED);
    if (index != 4) return NULL;
    bool clear;
    if (model->parent_page == PTC_UI_PARENT_TODAY && ptc_ui_today_school_action(model, &clear).active) return NULL;
    if (!model->bedtime_policy.enabled && !model->school_policy.enabled)
        return ptc_ui_text(PTC_UI_T_BLOCK_SCHEDULE_IS_TURNED_OFF_NO_SKIP);
    if (!model->bedtime_policy.enabled)
        return ptc_ui_text(PTC_UI_T_PLAY_BLOCK_NO_UPCOMING_WINDOW);
    if (model->bedtime_active) {
        if (model->bedtime_skipped) return ptc_ui_text(PTC_UI_T_THIS_BEDTIME_HAS_BEEN_SKIPPED);
        return model->bedtime_window_instance_id != 0 ? NULL :
            ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_SKIPPABLE_BEDTIME_PERIODS);
    }
    if (model->bedtime_next_available && model->bedtime_next_window_instance_id != 0) {
        if (model->bedtime_skipped_window_available &&
            model->bedtime_next_window_instance_id == model->bedtime_skipped_window_instance_id)
            return ptc_ui_text(PTC_UI_T_THIS_BEDTIME_HAS_BEEN_SKIPPED);
        return NULL;
    }
    if (ptc_ui_bedtime_skip_matches_policy(model, &model->bedtime_policy))
        return ptc_ui_text(PTC_UI_T_THIS_BEDTIME_HAS_BEEN_SKIPPED);
    return ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_SKIPPABLE_BEDTIME_PERIODS);
}

PtcScheduleWindow ptc_ui_today_school_action(const PtcUiModel *model, bool *clear)
{
    const PtcSchoolStatus *school = &model->school_status;
    *clear = false;
    if (school->current.active) return school->current;
    if (model->bedtime_active && !model->bedtime_skipped) return (PtcScheduleWindow){0};
    if (school->skipped.active && school->skipped.start_day_index == model->day_index &&
        (!school->next.active || school->skipped.start_day_index < school->next.start_day_index ||
         school->skipped.start_minute < school->next.start_minute)) {
        *clear = true;
        return school->skipped;
    }
    if (school->next.active && (!model->bedtime_next_available ||
        school->next.start_day_index < model->bedtime_next_start_day_index ||
        (school->next.start_day_index == model->bedtime_next_start_day_index &&
         school->next.start_minute < model->bedtime_next_start_minute))) return school->next;
    return (PtcScheduleWindow){0};
}

void ptc_ui_quota_recheck_snapshot(const PtcUiModel *model,
    PtcUiQuotaRecheckSnapshot *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!model) return;
    out->operation = model->operation;
    out->hold_required = model->confirm_hold_required;
    out->remaining_minutes = model->remaining_minutes;
    out->played_minutes = model->played_minutes;
    out->unrestricted_today = model->unrestricted_today;
    out->remaining_available = model->remaining_available;
    out->played_available = model->played_minutes_available;
    out->day_index = model->day_index;
    out->today_override_present = model->today_override_present;
    out->today_override_rule = model->today_override_rule;
    snprintf(out->rule_source, sizeof(out->rule_source), "%s", model->rule_source);
}

PtcUiQuotaRecheckDecision ptc_ui_quota_recheck_decide(
    const PtcUiQuotaRecheckSnapshot *before, const PtcUiModel *after,
    bool refresh_succeeded, bool manual, int64_t now, bool *hold_required)
{
    bool changed;
    bool hold;
    if (!before || !after || !refresh_succeeded ||
        !ptc_ui_status_is_fresh(after, now) ||
        after->operation != before->operation) return PTC_UI_QUOTA_RECHECK_BLOCK;
    changed = before->remaining_minutes != after->remaining_minutes ||
        before->played_minutes != after->played_minutes ||
        before->unrestricted_today != after->unrestricted_today ||
        before->remaining_available != after->remaining_available ||
        before->played_available != after->played_minutes_available ||
        before->day_index != after->day_index ||
        before->today_override_present != after->today_override_present ||
        before->today_override_rule.mode != after->today_override_rule.mode ||
        before->today_override_rule.minutes != after->today_override_rule.minutes ||
        strcmp(before->rule_source, after->rule_source) != 0;
    hold = after->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT
        ? ptc_ui_today_limit_requires_hold(after, after->draft_minutes) :
        (after->operation == PTC_UI_OPERATION_RESTORE_TODAY_POLICY &&
         ptc_ui_rule_after_today_restore(after).rule.mode == PTC_RULE_MODE_LIMIT &&
         (!after->played_minutes_available ||
          ptc_ui_rule_after_today_restore(after).rule.minutes <= after->played_minutes));
    if (hold_required) *hold_required = hold;
    return changed || hold != before->hold_required || manual
        ? PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN : PTC_UI_QUOTA_RECHECK_SUBMIT;
}

bool ptc_ui_parent_status_alert_visible(const PtcUiModel *model)
{
    if (!model) return false;
    return strcmp(model->setup_phase, "protection") == 0 ||
        strcmp(model->setup_phase, "failed") == 0 || model->recovery_active ||
        model->disable_flag_present ||
        (model->temporary_unlocked_available && model->temporary_unlocked);
}

bool ptc_ui_setup_message_visible(const PtcUiModel *model)
{
    if (!model || !model->message[0]) return false;
    return strcmp(model->message, ptc_ui_text(PTC_UI_T_TODAY_S_PLAY_STATUS_HAS_BEEN_REFRESHED)) != 0 &&
        strcmp(model->message, ptc_ui_text(PTC_UI_T_REFRESHING_TODAY_S_STATUS)) != 0 &&
        strcmp(model->message, ptc_ui_text(PTC_UI_T_READING_TODAY_S_GAME_STATUS)) != 0;
}

bool ptc_ui_operation_feedback_visible(const PtcUiModel *model)
{
    if (!model) return false;
    if (model->waiting || strcmp(model->result_status, "error") == 0 ||
        model->feedback_detail[0]) return true;
    return strcmp(model->result_status, "ok") == 0 && model->message[0] &&
        model->command_name[0] &&
        strcmp(model->command_name, ptc_ui_text(PTC_UI_T_REFRESH_STATUS)) != 0 &&
        strcmp(model->command_name, ptc_ui_text(PTC_UI_T_NOT_STARTED)) != 0;
}

const char *ptc_ui_runtime_notice_summary(const PtcUiModel *model)
{
    if (!model) return "";
    if (ptc_ui_runtime_fingerprint_reconfirmation_needed(model))
        return ptc_ui_text(PTC_UI_T_RECONFIRM_NOTICE_SUMMARY);
    if (ptc_ui_setup_activating_grace(model))
        return ptc_ui_text(PTC_UI_T_SETUP_GRACE_ACTIVATING_SUMMARY);
    if (model->disable_flag_present) return ptc_ui_text(PTC_UI_T_CONTROL_HAS_BEEN_DEACTIVATED_PLEASE_CONTACT_SUPPORT);
    if (model->recovery_active) return ptc_ui_text(PTC_UI_T_SETTINGS_ARE_BEING_RESTORED_PLEASE_WAIT_FOR);
    if (strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0)
        return ptc_ui_text(PTC_UI_T_NEEDS_PARENTAL_PROCESSING_PLEASE_ENTER_SUPPORT_AND);
    if (model->restriction_enabled_available && !model->restriction_enabled)
        return ptc_ui_text(PTC_UI_T_NINTENDO_PARENTAL_CONTROLS_ARE_NOT_ENABLED_PLEASE);
    if (model->temporary_unlocked_available && model->temporary_unlocked)
        return ptc_ui_text(PTC_UI_T_THERE_IS_NO_TIMER_DURING_THE_TEMPORARY);
    if (model->apply_pending_confirmation) return ptc_ui_text(PTC_UI_T_THE_SETTING_IS_WAITING_FOR_CONFIRMATION_TO);
    if (model->bedtime_active && !model->bedtime_skipped)
        return ptc_ui_text(PTC_UI_T_BEDTIME_RESTRICTIONS_ARE_IN_EFFECT);
    if (model->school_status.current.active) return ptc_ui_text(PTC_UI_T_SCHOOL_GRANTS_BLOCKED);
    if (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0)
        return ptc_ui_text(PTC_UI_T_EYE_CARE_RESTING);
    if (model->dock_restriction_active) return ptc_ui_text(PTC_UI_T_DOCK_BLOCKED);
    if (model->restricted_now == 1) return ptc_ui_text(PTC_UI_T_HAS_ENTERED_THE_TIME_LIMIT_YOU_CAN);
    if (model->remaining_available && model->remaining_minutes == 0 && model->unrestricted_today != 1)
        return ptc_ui_text(PTC_UI_T_THE_QUOTA_HAS_BEEN_USED_UP_RESTRICTIONS);
    return "";
}

void ptc_ui_project_notice(const PtcUiModel *model, PtcUiNoticeProjection *out)
{
    const char *runtime;
    bool error;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->level = PTC_UI_NOTICE_SUCCESS;
    if (!model || model->view != PTC_UI_PARENT) return;

    runtime = ptc_ui_runtime_notice_summary(model);
    error = strcmp(model->result_status, "error") == 0;
    out->visible = runtime[0] || ptc_ui_operation_feedback_visible(model) ||
        ptc_ui_home_notice_expanded(model);
    if (!out->visible) return;

    if (runtime[0]) snprintf(out->summary, sizeof(out->summary), "%s", runtime);
    else if (model->message[0]) snprintf(out->summary, sizeof(out->summary), "%s", model->message);
    else if (error) snprintf(out->summary, sizeof(out->summary), "%s", ptc_ui_text(PTC_UI_T_OPERATION_INCOMPLETE));
    else if (model->waiting) snprintf(out->summary, sizeof(out->summary), "%s", ptc_ui_text(PTC_UI_T_SYNCHRONIZING_PLEASE_WAIT));
    else snprintf(out->summary, sizeof(out->summary), "%s", ptc_ui_text(PTC_UI_T_STATUS_UPDATED));

    bool reconfirm = ptc_ui_runtime_fingerprint_reconfirmation_needed(model);
    if (error || (!reconfirm && (model->disable_flag_present ||
        strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0)) ||
        model->restricted_now == 1 ||
        (model->remaining_available && model->remaining_minutes == 0 && model->unrestricted_today != 1)) {
        out->level = PTC_UI_NOTICE_DANGER;
    } else if (model->waiting || runtime[0]) {
        out->level = PTC_UI_NOTICE_WARNING;
    }

    if (model->feedback_detail[0]) {
        snprintf(out->details, sizeof(out->details), "%s", model->feedback_detail);
    } else if (error) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_Y));
    } else if (reconfirm) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_RECONFIRM_NOTICE_DETAILS));
    } else if (ptc_ui_setup_activating_grace(model)) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_SETUP_GRACE_ACTIVATING_PROBLEM));
    } else if (model->disable_flag_present) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_STOPPED_UPDATING_THE_QUOTA_SETTING_PLEASE_GO));
    } else if (model->recovery_active) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_THE_BACKGROUND_IS_RESTORING_PREVIOUS_SETTINGS_PLEASE));
    } else if (strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_PLEASE_GO_TO_SUPPORT_AND_RECOVERY_TO));
    } else if (model->restriction_enabled_available && !model->restriction_enabled) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_PLEASE_CHECK_WHETHER_NINTENDO_SYSTEM_PARENTAL_CONTROLS));
    } else if (model->temporary_unlocked_available && model->temporary_unlocked) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_TODAY_S_TIME_WILL_NOT_BE_ACCUMULATED));
    } else if (model->apply_pending_confirmation) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_THE_BACKGROUND_IS_CONFIRMING_WHETHER_THE_SETTINGS));
    } else if (model->bedtime_active && !model->bedtime_skipped) {
        snprintf(out->details, sizeof(out->details), "%s",
                 ptc_ui_text(PTC_UI_T_BEDTIME_ACTIVE_PLAY_RESTRICTED_EVEN_IF_LIMIT));
    } else if (model->school_status.current.active) {
        snprintf(out->details, sizeof(out->details), "%s",
                 ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE_PLAY_RESTRICTED_EVEN_IF_LIMIT));
    } else if (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0) {
        snprintf(out->details, sizeof(out->details), "%s",
                 ptc_ui_text(PTC_UI_T_EYE_CARE_INDEPENDENT_RULE));
    } else if (model->dock_restriction_active) {
        snprintf(out->details, sizeof(out->details), "%s", ptc_ui_text(PTC_UI_T_DOCK_CONNECT));
    } else if (model->restricted_now == 1 ||
               (model->remaining_available && model->remaining_minutes == 0 && model->unrestricted_today != 1)) {
        snprintf(out->details, sizeof(out->details),
                 "%s", ptc_ui_text(PTC_UI_T_MESSAGE_7));
    }
    out->has_details = out->details[0] != '\0';
}

void ptc_ui_project_time_status(const PtcUiModel *model, int64_t now, PtcUiTimeProjection *out)
{
    time_t clock_value = (time_t)now;
    struct tm *local;
    int remaining;
    int total;
    int64_t age;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    snprintf(out->clock_text, sizeof(out->clock_text), "--:--");
    snprintf(out->date_text, sizeof(out->date_text), "%s", ptc_ui_text(PTC_UI_T_MESSAGE_6));
    snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM));
    snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_AWAITING_REFRESH));
    out->state = PTC_UI_TIME_UNKNOWN;
    local = localtime(&clock_value);
    if (local) {
        int wday = (local->tm_wday >= 0 && local->tm_wday < 7) ? local->tm_wday : 0;
        snprintf(out->clock_text, sizeof(out->clock_text), "%02d:%02d",
                 local->tm_hour, local->tm_min);
        PtcUiTextArg date_args[] = {
            PTC_UI_TEXT_NUMBER("month", local->tm_mon + 1),
            PTC_UI_TEXT_NUMBER("day", local->tm_mday),
            PTC_UI_TEXT_STRING("weekday", ptc_ui_weekday_label((unsigned)wday))
        };
        (void)ptc_ui_text_format(PTC_UI_T_STATUS_DATE_NAMED, out->date_text,
                                 sizeof(out->date_text), date_args, 3);
    } else if (model && model->status_loaded && model->day_index > 0) {
        uint16_t y = 0;
        uint8_t m = 0, d = 0;
        if (ptc_date_from_day_index(model->day_index, &y, &m, &d)) {
            uint8_t w = ptc_weekday_from_day_index(model->day_index);
            PtcUiTextArg date_args[] = {
                PTC_UI_TEXT_NUMBER("month", m), PTC_UI_TEXT_NUMBER("day", d),
                PTC_UI_TEXT_STRING("weekday", ptc_ui_weekday_label(w % 7))
            };
            (void)ptc_ui_text_format(PTC_UI_T_STATUS_DATE_NAMED, out->date_text,
                                     sizeof(out->date_text), date_args, 3);
        }
    }
    if (!model) return;

    age = ptc_ui_status_age_seconds(model, now);
    if (model->waiting) {
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_SYNCING));
        out->state = PTC_UI_TIME_WAITING;
    } else if (!model->status_loaded) {
        snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_NO_STATUS_YET_PRESS_Y_TO_REFRESH));
        snprintf(out->freshness_text, sizeof(out->freshness_text),
                 "%s", model->error_code || strcmp(model->result_status, "error") == 0
                     ? (ptc_ui_text(PTC_UI_T_UNAVAILABLE)) : (ptc_ui_text(PTC_UI_T_AWAITING_REFRESH)));
    } else if (!ptc_ui_status_is_fresh(model, now)) {
        snprintf(out->freshness_text, sizeof(out->freshness_text),
                 "%s", model->error_code || strcmp(model->result_status, "error") == 0
                     ? (ptc_ui_text(PTC_UI_T_REFRESH_FAILED)) : (ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM)));
        if (age >= 0 && !(model->error_code || strcmp(model->result_status, "error") == 0)) {
            if (age < 3600) snprintf(out->freshness_text, sizeof(out->freshness_text),
                                     ptc_ui_text(PTC_UI_T_CONFIRMED_LLDM_AGO), (long long)(age / 60));
            else snprintf(out->freshness_text, sizeof(out->freshness_text),
                          ptc_ui_text(PTC_UI_T_CONFIRMED_LLDH_AGO), (long long)(age / 3600));
        }
    } else if (age < 60) {
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_JUST_REFRESHED));
    } else {
        PtcUiTextArg args[] = {PTC_UI_TEXT_NUMBER("minutes", age / 60)};
        (void)ptc_ui_text_format(PTC_UI_T_STATUS_REFRESHED_MINUTES_AGO,
            out->freshness_text, sizeof(out->freshness_text), args, 1);
    }

    if (model->status_loaded && !ptc_ui_status_is_fresh(model, now)) {
        const char *last = (model->bedtime_active && !model->bedtime_skipped) ? (ptc_ui_text(PTC_UI_T_BEDTIME_2)) :
            (model->school_status.current.active ? (ptc_ui_text(PTC_UI_T_STATUS_SCHOOL_ACTIVE_LAST)) :
             (model->unrestricted_today == 1 ? (ptc_ui_text(PTC_UI_T_ADJUST_BADGE_UNLIMITED)) :
              (model->limited_today == 1 ? (ptc_ui_text(PTC_UI_T_LIMITED)) : (ptc_ui_text(PTC_UI_T_UNKNOWN_2)))));
        snprintf(out->remaining_text, sizeof(out->remaining_text),
                 ptc_ui_text(PTC_UI_T_LAST_CONFIRMED_S_PRESS_Y_TO_REFRESH), last);
    }
    if (ptc_ui_status_is_fresh(model, now)) {
        if (model->unrestricted_today == 1 || (model->eye_care_unlimited_capped || model->dock_unlimited_capped)) {
            if (model->dock_policy.undocked_limit_enabled && !model->dock_waived_today &&
                strcmp(model->operation_mode, "undocked") == 0 && model->undocked_usage_available) {
                snprintf(out->remaining_text, sizeof(out->remaining_text),
                         ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_UNLIMITED_WITH_UNDOCKED), model->undocked_remaining_minutes);
            } else {
                snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_UNLIMITED));
            }
            out->progress_available = true;
            out->progress_per_mille = 1000;
            out->state = PTC_UI_TIME_UNLIMITED;
        } else if (model->remaining_available && model->remaining_minutes >= 0 &&
                   model->forecast_available && model->forecast[0].day_index == model->day_index &&
                   model->forecast[0].mode == PTC_RULE_MODE_LIMIT) {
            remaining = model->remaining_minutes;
            total = model->forecast[0].minutes;
            if (total > 0) {
                if (model->dock_policy.undocked_limit_enabled && !model->dock_waived_today &&
                    strcmp(model->operation_mode, "undocked") == 0 && model->undocked_usage_available &&
                    model->undocked_remaining_minutes < remaining) {
                    snprintf(out->remaining_text, sizeof(out->remaining_text),
                             ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_WITH_UNDOCKED), remaining, model->undocked_remaining_minutes);
                } else {
                    snprintf(out->remaining_text, sizeof(out->remaining_text),
                             ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_D_MIN), remaining);
                }
                out->progress_available = true;
                if (remaining >= total) out->progress_per_mille = 1000;
                else out->progress_per_mille = (uint16_t)(remaining * 1000 / total);
                if (remaining == 0) out->state = PTC_UI_TIME_EXHAUSTED;
                else if (remaining < 10 || (model->dock_policy.undocked_limit_enabled && !model->dock_waived_today &&
                         strcmp(model->operation_mode, "undocked") == 0 && model->undocked_usage_available && model->undocked_remaining_minutes <= 5))
                    out->state = PTC_UI_TIME_DANGER;
                else if (remaining < 30 || (model->dock_policy.undocked_limit_enabled && !model->dock_waived_today &&
                         strcmp(model->operation_mode, "undocked") == 0 && model->undocked_usage_available && model->undocked_remaining_minutes <= 15))
                    out->state = PTC_UI_TIME_REMINDER;
                else out->state = PTC_UI_TIME_NORMAL;
            }
        } else {
            snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM));
        }
    }

    if (ptc_ui_status_is_fresh(model, now) && model->eye_care_policy.enabled &&
        strcmp(model->eye_care_phase, "resting") == 0) {
        snprintf(out->remaining_text, sizeof(out->remaining_text), "%s",
                 ptc_ui_text(PTC_UI_T_EYE_CARE_RESTING));
        out->progress_available = false;
        out->state = PTC_UI_TIME_DANGER;
    }
    if (ptc_ui_status_is_fresh(model, now) && model->dock_restriction_active &&
        !(model->bedtime_active && !model->bedtime_skipped) &&
        !(model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0)) {
        snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_DOCK_BLOCKED));
        out->progress_available = false;
        out->state = PTC_UI_TIME_DANGER;
    }
    if (ptc_ui_status_is_fresh(model, now) && model->school_status.current.active &&
        !(model->bedtime_active && !model->bedtime_skipped)) {
        snprintf(out->remaining_text, sizeof(out->remaining_text), "%s", ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE));
        out->progress_available = false;
        out->state = PTC_UI_TIME_DANGER;
    }

    /* Operational exceptions are badges over the last authoritative quota;
       they never manufacture a countdown or a zero value. */
    if (model->recovery_active) {
        out->state = PTC_UI_TIME_RECOVERY;
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_ADJUST_BADGE_RECOVERING));
    } else if (ptc_ui_runtime_fingerprint_reconfirmation_needed(model)) {
        out->state = PTC_UI_TIME_WAITING;
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_RECONFIRM_BADGE));
    } else if (strcmp(model->setup_phase, "protection") == 0 ||
               strcmp(model->setup_phase, "failed") == 0) {
        out->state = PTC_UI_TIME_PROTECTION;
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_PROTECTION));
    } else if (model->disable_flag_present) {
        out->state = PTC_UI_TIME_DISABLED;
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_DISABLED_3));
    } else if (model->temporary_unlocked_available && model->temporary_unlocked) {
        out->state = PTC_UI_TIME_TEMPORARY_UNLOCK;
        snprintf(out->freshness_text, sizeof(out->freshness_text), "%s", ptc_ui_text(PTC_UI_T_UNLOCKED));
    } else if (model->waiting) {
        out->state = PTC_UI_TIME_WAITING;
    }
}

void ptc_ui_format_status_age(const PtcUiModel *model, int64_t now, char *out, size_t out_size)
{
    int64_t age = ptc_ui_status_age_seconds(model, now);
    if (!out || !out_size) return;
    if (!model || !model->status_loaded) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_AWAITING_REFRESH));
    else if (model->waiting) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_REFRESHING_STATUS));
    else if (!ptc_ui_status_is_fresh(model, now)) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_PLEASE_REFRESH));
    else if (age == 0) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_JUST_REFRESHED));
    else if (age < 60) snprintf(out, out_size, ptc_ui_text(PTC_UI_T_LAST_REFRESHED_LLDS_AGO), (long long)age);
    else snprintf(out, out_size, ptc_ui_text(PTC_UI_T_LAST_REFRESHED_LLDM_AGO), (long long)(age / 60));
}


void ptc_ui_format_code(const char *code, char *out, size_t out_size)
{
    char grouped[10] = "____ ____";
    size_t length = code ? strlen(code) : 0;
    if (!out || !out_size) return;
    for (size_t i = 0; i < 8 && i < length; ++i) grouped[i + (i >= 4)] = code[i];
    snprintf(out, out_size, "%s", grouped);
}

const char *ptc_ui_code_failure_guidance(int error_code)
{
    switch (error_code) {
    case PTC_ERR_USED_TOKEN:
        return ptc_ui_text(PTC_UI_T_THIS_CODE_HAS_BEEN_USED_PLEASE_GENERATE);
    case PTC_ERR_PASSCODE_USED_TODAY:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_USED_TODAY);
    case PTC_ERR_PASSCODE_DISABLED:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_DISABLED);
    case PTC_ERR_PASSCODE_EXPIRED:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_EXPIRED);
    case PTC_ERR_PASSCODE_LIMIT_REACHED:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_LIMIT);
    case PTC_ERR_PASSCODE_DUPLICATE:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_DUPLICATE);
    case PTC_ERR_PASSCODE_NOT_FOUND:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_NOT_FOUND);
    case PTC_ERR_PASSCODE_CONFLICTS_PIN:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_PIN_CONFLICT);
    case PTC_ERR_PASSCODE_DAY_NOT_ALLOWED:
        return ptc_ui_text(PTC_UI_T_PASSCODE_ERR_DAY_NOT_ALLOWED);
    case PTC_ERR_DOCK_ACTIVE:
        return ptc_ui_text(PTC_UI_T_DOCK_CONNECT);
    case PTC_ERR_SCHOOL_ACTIVE:
        return ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE);
    case PTC_ERR_WRONG_DATE:
        return ptc_ui_text(PTC_UI_T_THE_CODE_DATE_IS_INCONSISTENT_WITH_THE);
    case PTC_ERR_BAD_CLOCK:
        return ptc_ui_text(PTC_UI_T_THE_HOST_DATE_CANNOT_BE_CONFIRMED_PARENTS);
    case PTC_ERR_BAD_CODE:
    case PTC_ERR_BAD_TOKEN_VERSION:
    case PTC_ERR_UNSUPPORTED_TOKEN_ACTION:
    case PTC_ERR_BAD_SIGNATURE:
        return ptc_ui_text(PTC_UI_T_THE_CODE_DOES_NOT_PASS_VERIFICATION_PLEASE);
    case PTC_ERR_MINUTES_EXCEED_LIMIT:
        return ptc_ui_text(PTC_UI_T_THE_CODE_DURATION_EXCEEDS_THE_ALLOWED_LIMIT);
    case PTC_ERR_CODE_COOLDOWN:
        return ptc_ui_text(PTC_UI_T_TOO_MANY_INPUT_ATTEMPTS_PLEASE_WAIT_AND);
    case PTC_ERR_STORAGE_READ_FAILED:
    case PTC_ERR_STORAGE_WRITE_FAILED:
        return ptc_ui_text(PTC_UI_T_READING_AND_WRITING_ARE_NOT_COMPLETED_PLEASE);
    default:
        return ptc_ui_text(PTC_UI_T_THE_EXCHANGE_IS_NOT_COMPLETED_PARENTS_PLEASE);
    }
}

void ptc_ui_format_today_mode(const PtcUiModel *model, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    if (!model || !model->status_loaded) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_AWAITING_REFRESH));
    } else if (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EYE_CARE_RESTING));
    } else if (model->blocked_today == 1) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PLAY_BLOCKED));
    } else if (model->unrestricted_today == 1 || (model->eye_care_unlimited_capped || model->dock_unlimited_capped)) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_ADJUST_BADGE_UNLIMITED));
    } else if (model->limited_today == 1) {
        snprintf(out, out_size,
                 "%s", model->remaining_available && model->remaining_minutes <= 0
                     ? (ptc_ui_text(PTC_UI_T_LIMITED_EXHAUSTED))
                     : (ptc_ui_text(PTC_UI_T_LIMITED)));
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_UNKNOWN));
    }
}

void ptc_ui_format_quota_remaining(const PtcUiModel *model, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    if (!model || !model->status_loaded) {
        snprintf(out, out_size, "--");
    } else if (model->unrestricted_today == 1 || (model->eye_care_unlimited_capped || model->dock_unlimited_capped)) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_ADJUST_BADGE_UNLIMITED));
    } else if (model->remaining_available && model->remaining_minutes >= 0) {
        snprintf(out, out_size, ptc_ui_text(PTC_UI_T_D_MIN), model->remaining_minutes);
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_UNAVAILABLE));
    }
}

void ptc_ui_format_timer_status(const PtcUiModel *model, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    if (!model || model->play_timer_enabled < 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_UNCONFIRMED));
    } else if (model->play_timer_enabled == 1) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_TIMING));
    } else if (model->unrestricted_today == 1) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_NO_TIMER));
    } else {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_NOT_TIMED));
    }
}

void ptc_ui_format_console_date(const PtcUiModel *model, char *out, size_t out_size)
{
    uint16_t year = 0;
    uint8_t month = 0;
    uint8_t day = 0;
    if (!out || out_size == 0) return;
    /* The offline code MAC binds the day index reported by status. Never fall back
       to the NRO local clock here: a guessed date would advertise a day the
       sysmodule does not accept. */
    if (!model || !model->status_loaded ||
        !ptc_date_from_day_index(model->day_index, &year, &month, &day)) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_CONSOLE_DATE_PENDING));
        return;
    }
    snprintf(out, out_size, ptc_ui_text(PTC_UI_T_CONSOLE_TODAY_04U_02U_02U),
             (unsigned int)year, (unsigned int)month, (unsigned int)day);
}

void ptc_ui_format_parent_status_summary(
    const PtcUiModel *model,
    int64_t now,
    char *out,
    size_t out_size)
{
    int64_t age;
    char remaining[64];
    char freshness[40];
    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if (!model) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_NO_RELIABLE_READING));
        return;
    }
    age = ptc_ui_status_age_seconds(model, now);
    if (strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PROTECTION_MODE_ACTION_REQUIRED));
        return;
    }
    if (model->recovery_active) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_RECOVERY_INCOMPLETE_VIEW_DETAILS));
        return;
    }
    if (model->disable_flag_present) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DISABLED_CONTROL_WRITING_STOPPED));
        return;
    }
    if (model->restriction_enabled_available && !model->restriction_enabled) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_NINTENDO_PARENTAL_CONTROLS_NOT_ENABLED));
        return;
    }
    if (model->temporary_unlocked_available && model->temporary_unlocked) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_SYSTEM_RESTRICTION_UNLOCKED_NO_TIMER_UNTIL_SLEEP));
        return;
    }
    if (model->apply_pending_confirmation) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_SETTINGS_AWAITING_CONFIRMATION));
        return;
    }
    if (model->waiting) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_CHECKING_CURRENT_STATUS));
        return;
    }
    if (!ptc_ui_status_is_fresh(model, now)) {
        if (age < 0) snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_NO_RELIABLE_READING));
        else if (age < 3600) snprintf(out, out_size, ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_LAST_SUCCESS_LLDM_AGO), (long long)(age / 60));
        else if (age < 86400) snprintf(out, out_size, ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_LAST_SUCCESS_LLDH_AGO), (long long)(age / 3600));
        else snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM_LAST_SUCCESS_OVER_1));
        return;
    }
    if (model->bedtime_active && !model->bedtime_skipped) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PARENT_SUMMARY_BEDTIME_RESTRICTED));
        return;
    }
    if (model->school_status.current.active) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_PARENT_SUMMARY_SCHOOL_RESTRICTED));
        return;
    }
    if (model->eye_care_policy.enabled && strcmp(model->eye_care_phase, "resting") == 0) {
        ptc_ui_format_eye_care_cycle(model, now, out, out_size);
        return;
    }
    if (model->dock_restriction_active) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_DOCK_CONNECT));
        return;
    }
    if (model->restricted_now == 1 || model->blocked_today == 1 ||
        (model->remaining_available && model->remaining_minutes <= 0)) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_LIMIT_REACHED_TODAY_QUOTA_EXHAUSTED_JUST_SYNCED));
        return;
    }
    if (model->unrestricted_today == 1) snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_UNLIMITED));
    else if (model->remaining_available) snprintf(remaining, sizeof(remaining), ptc_ui_text(PTC_UI_T_D_MIN_AVAILABLE_TODAY), model->remaining_minutes);
    else snprintf(remaining, sizeof(remaining), "%s", ptc_ui_text(PTC_UI_T_AVAILABLE_TODAY_UNAVAILABLE));
    if (age <= 30) snprintf(freshness, sizeof(freshness), "%s", ptc_ui_text(PTC_UI_T_JUST_SYNCED));
    else if (age < 60) snprintf(freshness, sizeof(freshness), ptc_ui_text(PTC_UI_T_LLDS_AGO), (long long)age);
    else snprintf(freshness, sizeof(freshness), ptc_ui_text(PTC_UI_T_LLDM_AGO), (long long)(age / 60));
    snprintf(out, out_size, ptc_ui_text(PTC_UI_T_CONTROL_NORMAL_S_S), remaining, freshness);
}

void ptc_ui_format_holiday_priority_summary(const PtcUiModel *model, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    PtcUiTextId text_id;
    if (!model) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_PENDING;
    } else if (model->today_override_present) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_TODAY;
    } else if (strcmp(model->rule_source, "scheduled_override") == 0) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_SCHEDULED;
    } else if (!model->holiday_enabled) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_DISABLED;
    } else if (!model->calendar_covered) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_UNCOVERED;
    } else if (strcmp(model->rule_source, "statutory_holiday") == 0) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_HOLIDAY;
    } else if (strcmp(model->rule_source, "makeup_workday") == 0) {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_MAKEUP;
    } else {
        text_id = PTC_UI_T_HOLIDAY_PRIORITY_WEEKLY;
    }
    snprintf(out, out_size, "%s", ptc_ui_text(text_id));
}

void ptc_ui_project_policy_status(const PtcUiModel *model, int64_t now,
    int local_day_index, int second_of_day, PtcPolicyStatus *out)
{
    PtcCompanionResultSummary summary = {0};
    if (model) {
        summary.valid = model->status_loaded;
        summary.day_index = model->day_index;
        summary.bedtime_available = model->bedtime_status_available;
        summary.bedtime_enabled = model->bedtime_status_enabled;
        summary.dock_policy_available = model->dock_status_available;
        summary.force_docked = model->dock_policy.force_docked;
        summary.undocked_limit_enabled = model->dock_policy.undocked_limit_enabled;
        summary.undocked_daily_minutes = model->dock_policy.undocked_daily_minutes;
        summary.bedtime_active = model->bedtime_active;
        summary.bedtime_skipped = model->bedtime_skipped;
        summary.bedtime_window_instance_id = model->bedtime_window_instance_id;
        summary.bedtime_start_day_index = model->bedtime_start_day_index;
        summary.bedtime_start_minute = model->bedtime_start_minute;
        summary.bedtime_end_minute = model->bedtime_end_minute;
        summary.bedtime_next_available = model->bedtime_next_available;
        summary.bedtime_next_start_day_index = model->bedtime_next_start_day_index;
        summary.bedtime_next_start_minute = model->bedtime_next_start_minute;
        summary.bedtime_next_end_minute = model->bedtime_next_end_minute;
        summary.bedtime_next_window_instance_id = model->bedtime_next_window_instance_id;
        summary.bedtime_skipped_window_available = model->bedtime_skipped_window_available;
        summary.bedtime_skipped_window_instance_id = model->bedtime_skipped_window_instance_id;
        summary.bedtime_skipped_start_day_index = model->bedtime_skipped_start_day_index;
        summary.bedtime_skipped_start_minute = model->bedtime_skipped_start_minute;
        summary.bedtime_skipped_end_minute = model->bedtime_skipped_end_minute;
        summary.dock_available = model->dock_available;
        summary.undocked_usage_available = model->undocked_usage_available;
        summary.undocked_used_minutes = model->undocked_used_minutes;
        summary.undocked_remaining_minutes = model->undocked_remaining_minutes;
        summary.dock_waived_today = model->dock_waived_today;
        summary.dock_restriction_active = model->dock_restriction_active;
        snprintf(summary.operation_mode, sizeof(summary.operation_mode), "%s", model->operation_mode);
    }
    ptc_policy_status_project(ptc_ui_status_age_seconds(model, now) >= 0 ? &summary : NULL,
        ptc_ui_status_is_fresh(model, now) && !model->waiting && !ptc_ui_status_refresh_failed(model),
        local_day_index, second_of_day, out);
}

bool ptc_ui_home_notice_expanded(const PtcUiModel *model)
{
    return model && (strcmp(model->result_status, "error") == 0 ||
        model->disable_flag_present || model->recovery_active ||
        model->apply_pending_confirmation || model->restricted_now == 1 ||
        (model->remaining_available && model->remaining_minutes == 0 && model->unrestricted_today != 1) ||
        (model->temporary_unlocked_available && model->temporary_unlocked) ||
        (model->restriction_enabled_available && !model->restriction_enabled) ||
        strcmp(model->setup_phase, "protection") == 0 || strcmp(model->setup_phase, "failed") == 0);
}

int ptc_ui_grant_estimate_remaining(const PtcUiModel *model, uint16_t grant_minutes, bool *capped)
{
    int maximum_remaining;
    int estimate;
    if (capped) *capped = false;
    if (!model || model->grant_status_refresh_failed || !model->played_minutes_available ||
        model->played_minutes < 0) {
        return -1;
    }
    if (model->unrestricted_today == 1) return (int)grant_minutes;
    if (!model->remaining_available || model->remaining_minutes < 0) return -1;
    maximum_remaining = 1440 - model->played_minutes;
    if (maximum_remaining < 0) maximum_remaining = 0;
    estimate = model->remaining_minutes + (int)grant_minutes;
    if (estimate > maximum_remaining) {
        estimate = maximum_remaining;
        if (capped) *capped = true;
    }
    return estimate;
}
