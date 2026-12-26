#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "../../companion/nro/ui_model.h"
#include "../../companion/nro/ui_state.h"
#include "../../companion/nro/ui_layout.h"
#include "../../companion/nro/ptc_audio.h"
#include "../../common/rules/holiday_calendar.h"
#include "../../common/time/ptc_time.h"
#include "../../common/protocol/error_code.h"
#include "../../common/protocol/result_builder.h"
#include "../../common/update/update.h"
#include "../../common/version.h"
#include "../../companion/result_summary.h"
#include "../../platform/config_backup.h"
#include "../../third_party/cjson/cJSON.h"

static int failures;

static void check_int(int actual, int expected, const char *label)
{
    if (actual != expected) {
        fprintf(stderr, "FAIL %s: expected %d, got %d\n", label, expected, actual);
        ++failures;
    }
}

static void check_true(bool value, const char *label)
{
    if (!value) {
        fprintf(stderr, "FAIL %s\n", label);
        ++failures;
    }
}

static void check_hit(PtcUiHit hit, PtcUiHitKind kind, int index, const char *label)
{
    if (hit.kind != kind || hit.index != index) {
        fprintf(stderr, "FAIL %s: expected (%d,%d), got (%d,%d)\n",
            label, (int)kind, index, (int)hit.kind, hit.index);
        ++failures;
    }
}

static PtcUiHit hit_center(const PtcUiModel *model, PtcUiRect rect)
{
    return ptc_ui_hit_test(model, rect.x + rect.w / 2, rect.y + rect.h / 2);
}

static bool rects_overlap(PtcUiRect left, PtcUiRect right)
{
    return left.x < right.x + right.w && left.x + left.w > right.x &&
           left.y < right.y + right.h && left.y + left.h > right.y;
}

static void test_parent_status_summary(void)
{
    PtcUiModel model;
    PtcUiNoticeProjection notice;
    char summary[160];
    char today[32];
    char remaining[32];
    char timer[32];
    memset(&model, 0, sizeof(model));

    ptc_ui_format_parent_status_summary(&model, 1000, summary, sizeof(summary));
    check_true(summary[0] != '\0' && strstr(summary, "尚无可靠读数") != NULL,
               "parent footer shows a placeholder before the first status result");

    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.remaining_available = true;
    model.remaining_minutes = 42;
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "控制正常") != NULL && strstr(summary, "42 分钟") != NULL,
               "parent footer shows the current remaining time");

    model.remaining_minutes = 0;
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "已到限制") != NULL,
               "parent footer shows the exhausted-time state");

    model.limited_today = 1;
    model.temporary_unlocked_available = true;
    model.temporary_unlocked = true;
    model.play_timer_enabled = 0;
    ptc_ui_format_today_mode(&model, today, sizeof(today));
    ptc_ui_format_quota_remaining(&model, remaining, sizeof(remaining));
    ptc_ui_format_timer_status(&model, timer, sizeof(timer));
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(today, "限时") != NULL && strstr(today, "额度用完") != NULL &&
               strcmp(remaining, "0 分钟") == 0,
               "temporary unlock preserves the configured limited policy and exhausted quota");
    check_true(strcmp(timer, "未计时") == 0 && strstr(summary, "临时解除") != NULL &&
               strstr(summary, "进入睡眠后恢复") != NULL && strstr(summary, "不计时") != NULL,
               "temporary unlock explains the confirmed timer state and relock behavior");

    model.temporary_unlocked = false;
    model.restriction_enabled_available = true;
    model.restriction_enabled = false;
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "家长控制未启用") != NULL,
               "disabled Nintendo parental controls are distinct from temporary unlock");

    snprintf(model.setup_phase, sizeof(model.setup_phase), "protection");
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "保护模式") != NULL,
               "parent footer prioritizes protection state guidance");

    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.school_status.current.active = true;
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "上课限制") != NULL && strstr(summary, "就寝") == NULL,
               "parent footer reports school restriction without mislabeling bedtime");
    check_true(strstr(ptc_ui_runtime_notice_summary(&model), "上课期间不能加时") != NULL,
               "runtime notice reports blocked grants during active school window");
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.visible && strstr(notice.summary, "上课期间不能加时") != NULL &&
               strstr(notice.details, "上课限制生效中") != NULL,
               "parent notice projection highlights active school block");
    model.bedtime_active = true;
    model.bedtime_skipped = false;
    ptc_ui_format_parent_status_summary(&model, 1010, summary, sizeof(summary));
    check_true(strstr(summary, "就寝限制") != NULL,
               "active bedtime retains priority over active school restriction");

    memset(&model, 0, sizeof(model));
    check_true(!ptc_ui_operation_feedback_visible(&model),
               "idle pages do not reserve an operation feedback strip");
    model.waiting = true;
    check_true(ptc_ui_operation_feedback_visible(&model),
               "pending operations show the compact feedback strip");
    model.waiting = false;
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    snprintf(model.message, sizeof(model.message), "已读取保存的计划");
    snprintf(model.command_name, sizeof(model.command_name), "刷新状态");
    check_true(!ptc_ui_operation_feedback_visible(&model),
               "routine refresh feedback stays in the page status card");
    snprintf(model.command_name, sizeof(model.command_name), "保存就寝时间");
    check_true(ptc_ui_operation_feedback_visible(&model),
               "successful writes briefly show the compact feedback strip");
    snprintf(model.result_status, sizeof(model.result_status), "error");
    check_true(ptc_ui_operation_feedback_visible(&model),
               "failed operations show the compact feedback strip");

    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_CHILD;
    model.waiting = true;
    ptc_ui_project_notice(&model, &notice);
    check_true(!notice.visible, "parent notice projection never creates a hidden child-page hit target");
    model.view = PTC_UI_PARENT;
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.visible && !notice.has_details && notice.level == PTC_UI_NOTICE_WARNING,
               "waiting parent operation uses a compact summary without a fake details action");
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "projecting a notice never opens its details dialog");
    check_hit(hit_center(&model, ptc_ui_notice_details_rect_for_model(&model)), PTC_UI_HIT_NONE, 0,
              "notice without details has no hidden touch action");

    model.waiting = false;
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    snprintf(model.command_name, sizeof(model.command_name), "保存每周计划");
    snprintf(model.message, sizeof(model.message), "周计划已保存");
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.visible && !notice.has_details && notice.level == PTC_UI_NOTICE_SUCCESS,
               "ordinary successful writes show only the compact summary");
    snprintf(model.feedback_detail, sizeof(model.feedback_detail), "今天继续由指定日期额度覆盖。");
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.has_details && strstr(notice.details, "指定日期额度") != NULL,
               "operation guidance enables the explicit details action");
    check_hit(hit_center(&model, ptc_ui_notice_details_rect_for_model(&model)), PTC_UI_HIT_NOTICE_DETAILS, 0,
              "visible details button owns its exact touch target");
    check_hit(ptc_ui_hit_test(&model, ptc_ui_notice_rect_for_model(&model).x + 20, ptc_ui_notice_rect_for_model(&model).y + 24),
              PTC_UI_HIT_NONE, 0, "notice text does not masquerade as the details button");
    snprintf(model.overlay_title, sizeof(model.overlay_title), "指定日期额度");
    snprintf(model.overlay_body, sizeof(model.overlay_body), "旧描述");
    check_true(ptc_ui_open_notice_details(&model), "details dialog opens only after an explicit action");
    check_int(model.overlay, PTC_UI_OVERLAY_NOTICE_DETAILS, "details action opens the notice dialog");
    check_true(model.overlay_title[0] == '\0' && model.overlay_body[0] == '\0',
               "details dialog clears any stale overlay title and body to prevent text overlap");

    model.overlay = PTC_UI_OVERLAY_NONE;
    model.feedback_detail[0] = '\0';
    snprintf(model.result_status, sizeof(model.result_status), "error");
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.has_details && notice.level == PTC_UI_NOTICE_DANGER,
               "errors provide fallback guidance and danger styling");
    model.result_status[0] = '\0';
    model.command_name[0] = '\0';
    model.message[0] = '\0';
    model.remaining_available = true;
    model.remaining_minutes = 0;
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.visible && notice.has_details && notice.level == PTC_UI_NOTICE_DANGER &&
               strstr(notice.summary, "额度已用完") != NULL,
               "runtime exhaustion uses the same actionable parent notice projection");

    memset(&model, 0, sizeof(model));
    model.today_override_present = true;
    ptc_ui_format_holiday_priority_summary(&model, summary, sizeof(summary));
    check_true(strstr(summary, "优先采用今日额度调整") != NULL,
               "holiday priority summary identifies the highest-priority override");
    model.today_override_present = false;
    model.holiday_enabled = false;
    ptc_ui_format_holiday_priority_summary(&model, summary, sizeof(summary));
    check_true(strstr(summary, "设置未开启") != NULL && strstr(summary, "改用周计划") != NULL,
               "holiday priority summary explains the disabled fallback");
    model.holiday_enabled = true;
    model.calendar_covered = false;
    ptc_ui_format_holiday_priority_summary(&model, summary, sizeof(summary));
    check_true(strstr(summary, "不在所选日历范围内") != NULL,
               "holiday priority summary explains uncovered years");
    model.calendar_covered = true;
    snprintf(model.rule_source, sizeof(model.rule_source), "statutory_holiday");
    ptc_ui_format_holiday_priority_summary(&model, summary, sizeof(summary));
    check_true(strstr(summary, "法定休假日") != NULL && strstr(summary, "采用节假日设置") != NULL,
               "holiday priority summary identifies an active statutory holiday");
    snprintf(model.rule_source, sizeof(model.rule_source), "week");
    ptc_ui_format_holiday_priority_summary(&model, summary, sizeof(summary));
    check_true(strstr(summary, "普通日期") != NULL,
               "holiday priority summary identifies ordinary-date fallback");
}

static void test_release_navigation(void)
{
    PtcUiModel model;
    char shortcut_hint[160];
    memset(&model, 0, sizeof(model));
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_TODAY), 8, "today exposes quota, bedtime, buffer, eye care and TV waiver cards");
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_PLAN), 7, "time plan root exposes seven direct cards");
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_GRANT), 5, "grant page exposes three main modes and two auxiliary cards");
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_SETTINGS), 6, "settings page exposes six action cards");
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_SUPPORT), 6, "support is a top-level six-action page");

    ptc_audio_set_enabled(true);
    check_true(ptc_audio_is_enabled(), "audio initially enabled");
    ptc_audio_stop();
    ptc_audio_set_enabled(false);
    check_true(!ptc_audio_is_enabled(), "audio toggles to disabled");
    ptc_audio_stop();
    ptc_audio_set_enabled(true);
    check_true(ptc_audio_is_enabled(), "audio restores to enabled");

    model.parent_page = PTC_UI_PARENT_SETTINGS;
    model.selected_index = 0;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 2, "settings selection moves right across Security group row");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 4, "settings selection moves right to third Security card");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 5, "settings selection moves down to Preferences row");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 3, "settings selection moves left across Preferences row");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 1, "settings selection moves left to first Preferences card");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 0, "settings selection moves back up to Security row");
    model.selected_index = 3;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "settings row 1 moves down to UI Language quick bar");
    check_true(!model.parent_footer_focused, "UI Language quick bar sits above footer");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 3, "up from UI Language quick bar restores previous settings card");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "down returns to UI Language quick bar");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused, "down from UI Language quick bar enters footer");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(!model.parent_footer_focused && model.selected_index == 6,
               "up from footer restores UI Language quick bar");
    model.parent_footer_focused = false;
    model.selected_index = 0;

    model.parent_page = PTC_UI_PARENT_TODAY;
    ptc_ui_change_parent_page(&model, -1);
    check_int(model.parent_page, PTC_UI_PARENT_SUPPORT, "page wraps to support");
    ptc_ui_change_parent_page(&model, 1);
    check_int(model.parent_page, PTC_UI_PARENT_TODAY, "page wraps to today");

    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    check_true(ptc_ui_settings_status_label(&model) == NULL &&
               ptc_ui_settings_support_state(&model) == PTC_UI_ACTION_AVAILABLE,
               "healthy settings do not show a persistent badge");
    model.disable_flag_present = true;
    check_true(strcmp(ptc_ui_settings_status_label(&model), "需处理") == 0 &&
               ptc_ui_settings_support_state(&model) == PTC_UI_ACTION_RECOMMENDED,
               "disabled control recommends support with attention badge");
    model.disable_flag_present = false;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
    check_true(strcmp(ptc_ui_settings_status_label(&model), "待完成") == 0,
               "unfinished takeover shows completion badge");

    model.parent_page = PTC_UI_PARENT_TODAY;
    model.selected_index = 0;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 2, "selection moves right along the quota lifecycle row");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 1, "up from the quota lifecycle row reaches full-width quick add");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(model.header_language_focused, "up from top today card focuses header language switcher");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(!model.header_language_focused && model.selected_index == 1,
               "down from header language switcher restores previous today card");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(model.header_language_focused, "re-entering header language switcher from top card");
    ptc_ui_change_parent_page(&model, 1);
    check_true(!model.header_language_focused, "switching parent page clears header language focus");

    /* Header language switcher visibility & D-pad/touch across all 6 top-level root pages */
    {
        PtcUiModel hdr = {0};
        hdr.view = PTC_UI_CHILD;
        hdr.overlay = PTC_UI_OVERLAY_NONE;
        check_true(ptc_ui_header_language_visible(&hdr), "child root shows header language switcher");
        hdr.view = PTC_UI_PARENT;
        for (int p = PTC_UI_PARENT_TODAY; p <= PTC_UI_PARENT_SUPPORT; ++p) {
            hdr.parent_page = p;
            hdr.plan_page = PTC_UI_PLAN_PAGE_ROOT;
            hdr.selected_index = 0;
            hdr.header_language_focused = false;
            check_true(ptc_ui_header_language_visible(&hdr), "parent root tab shows header language switcher");
            check_hit(hit_center(&hdr, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0,
                      "parent root tab header language switcher is touchable");
            if (p == PTC_UI_PARENT_TODAY) hdr.selected_index = 1;
            if (p == PTC_UI_PARENT_GRANT) hdr.selected_index = 23;
            ptc_ui_move_parent_selection(&hdr, 0, -1);
            check_true(hdr.header_language_focused, "up from top row of parent root tab focuses header language");
            ptc_ui_move_parent_selection(&hdr, 0, 1);
            check_true(!hdr.header_language_focused, "down from header language returns to parent root content");
        }
        hdr.parent_page = PTC_UI_PARENT_PLAN;
        for (int sub = PTC_UI_PLAN_PAGE_WEEKLY; sub <= PTC_UI_PLAN_PAGE_DOCK; ++sub) {
            hdr.plan_page = sub;
            check_true(!ptc_ui_header_language_visible(&hdr), "plan subpages hide header language switcher");
            check_true(hit_center(&hdr, ptc_ui_header_language_rect()).kind != PTC_UI_HIT_LANGUAGE_SWITCH,
                       "plan subpages do not hit hidden header language switcher");
        }
        hdr.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        hdr.overlay = PTC_UI_OVERLAY_LANGUAGE;
        check_true(!ptc_ui_header_language_visible(&hdr), "overlays hide header language switcher");
    }

    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
    model.selected_index = 0;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "holiday master switch moves down to calendar manager");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 0, "holiday calendar manager moves up to master switch");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 1, "holiday master switch moves right to statutory rule");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 2, "holiday statutory rule moves down to makeup rule");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 5, "holiday makeup rule moves down to save");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 4, "holiday save moves left to discard");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 6, "holiday discard reaches calendar manager to the left");

    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.recent_event_count = 3;
    model.selected_index = 4;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "support actions move down to newest recent event");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 7, "support recent events move vertically without overlap");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 6, "support recent event navigation returns upward");

    model.selected_index = 8;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 9, "last event reaches troubleshooting guide");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 8, "guide returns to last event");
    model.recent_event_count = 0;
    model.selected_index = 4;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "guide reachable without events");
    model.disable_flag_present = true;
    model.view = PTC_UI_PARENT;
    check_true(ptc_ui_parent_read_only_action(&model, 6), "guide remains available during active request");
    ptc_ui_open_support_guide(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_SUPPORT_GUIDE, "guide accessible while disabled");
    check_int(model.support_guide_page, 0, "guide starts at prerequisite checks");
    ptc_ui_support_guide_change_page(&model, -1);
    check_int(model.support_guide_page, 3, "guide previous wraps");
    ptc_ui_support_guide_change_page(&model, 1);
    check_int(model.support_guide_page, 0, "guide next wraps");
    check_hit(hit_center(&model, ptc_ui_support_guide_nav_rect(0)), PTC_UI_HIT_HISTORY_PREV, 0,
              "guide previous touch");
    check_hit(hit_center(&model, ptc_ui_support_guide_nav_rect(1)), PTC_UI_HIT_HISTORY_NEXT, 0,
              "guide next touch");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "guide close touch");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(4)), PTC_UI_HIT_NONE, 0,
              "guide prevents touching diagnostics underneath");
    check_true(!rects_overlap(ptc_ui_support_guide_nav_rect(1), ptc_ui_cancel_rect(model.overlay)),
               "guide navigation does not overlap close");
    ptc_ui_cancel_overlay(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "guide closes without a write operation");
    check_int(model.selected_index, 6, "guide close preserves support focus");
    ptc_ui_support_guide_change_page(&model, 1);
    check_int(model.support_guide_page, 0, "hidden guide ignores navigation");
    check_hit(hit_center(&model, ptc_ui_support_guide_rect()), PTC_UI_HIT_SUPPORT_GUIDE, 0,
              "disabled support still exposes guide");
    model.disable_flag_present = false;

    check_int(ptc_ui_next_rule_mode(PTC_RULE_MODE_LIMIT), PTC_RULE_MODE_UNLIMITED, "limit toggles to unlimited");
    check_int(ptc_ui_next_rule_mode(PTC_RULE_MODE_UNLIMITED), PTC_RULE_MODE_LIMIT, "unlimited toggles to limit");
    check_int(ptc_ui_weekday_for_display_slot(0), 1, "weekly display starts on Monday");
    check_int(ptc_ui_weekday_for_display_slot(5), 6, "Saturday is the first weekend slot");
    check_int(ptc_ui_weekday_for_display_slot(6), 0, "weekly display ends on Sunday");
    check_int(PTC_UI_SHORTCUT_PRESET_COUNT, 14, "all common shortcut combinations are listed");
    check_true(strcmp(ptc_ui_shortcut_common_label(5), "L + R + Plus(+)") == 0,
               "plus shortcut preset does not end in an ambiguous separator");
    check_true(strcmp(ptc_ui_shortcut_common_label(13), "ZL + ZR + Minus(-)") == 0,
               "minus shortcut preset uses an unambiguous button name");
    ptc_ui_format_custom_shortcut_hint(ptc_ui_shortcut_common_label(5), shortcut_hint, sizeof(shortcut_hint));
    check_true(strstr(shortcut_hint, "长按约 400ms") != NULL &&
               strstr(shortcut_hint, "L + R + Plus(+)") != NULL &&
               strstr(shortcut_hint, "进入家长区") != NULL,
               "custom shortcut hint explains the hold duration without changing the label");
    ptc_ui_format_custom_shortcut_hint(ptc_ui_shortcut_common_label(13), shortcut_hint, sizeof(shortcut_hint));
    check_true(strstr(shortcut_hint, "ZL + ZR + Minus(-)") != NULL,
               "minus shortcut hint remains unambiguous");
}

static void test_setup_advisory_state(void)
{
    PtcUiModel model;
    char text[2048];
    memset(&model, 0, sizeof(model));
    model.setup_completion_known = true;
    model.setup_wizard_completed = true;
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "protection");
    ptc_ui_setup_sync(&model);
    check_int(model.view, PTC_UI_PARENT, "completed guide stays in support during protection");
    ptc_ui_return_from_parent(&model);
    check_int(model.view, PTC_UI_CHILD, "completed guide does not reopen after leaving support");
    check_int(model.setup_step, 0, "completed guide preserves its completed progress");
    model.view = PTC_UI_PARENT;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
    ptc_ui_return_from_parent(&model);
    check_int(model.view, PTC_UI_CHILD, "failed activation does not reopen a completed guide at step zero");
    model.setup_wizard_completed = false;
    model.view = PTC_UI_PARENT;
    ptc_ui_return_from_parent(&model);
    check_int(model.view, PTC_UI_SETUP, "unfinished guide opens despite failed backend");
    check_int(model.setup_step, PTC_UI_SETUP_PREPARE, "unfinished guide starts at preparation");
    ptc_ui_setup_record_issue(&model, PTC_UI_SETUP_ISSUE_LANGUAGE, PTC_ERR_STORAGE_WRITE_FAILED);
    model.setup_step = PTC_UI_SETUP_PARENT;
    ptc_ui_setup_record_issue(&model, PTC_UI_SETUP_ISSUE_PIN, PTC_ERR_BAD_REQUEST);
    model.setup_step = PTC_UI_SETUP_CONFIRM;
    ptc_ui_setup_record_issue(&model, PTC_UI_SETUP_ISSUE_ACTIVATION, PTC_ERR_PCTL_READ_FAILED);
    ptc_ui_setup_sync(&model);
    check_int(model.setup_step, PTC_UI_SETUP_CONFIRM, "errors do not force guide back to preparation");
    check_true(ptc_ui_setup_has_issues(&model), "unknown checks and save errors require diagnostic guidance");
    check_true(ptc_ui_setup_diagnostic_json(&model, text, sizeof(text)), "diagnostic summary generated without backend");
    cJSON *root = cJSON_Parse(text);
    cJSON *issues = cJSON_GetObjectItemCaseSensitive(root, "issues");
    check_int(cJSON_GetArraySize(issues), 3, "diagnostics retain each issue category");
    check_int(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(issues, 1), "step")->valueint,
              PTC_UI_SETUP_PARENT, "diagnostics preserve the failing step");
    check_int(cJSON_GetObjectItemCaseSensitive(root, "parental_control_enabled")->valueint, -1,
              "unknown parental controls are not reported disabled");
    check_true(!cJSON_GetObjectItemCaseSensitive(root, "official_pause_setting"),
               "setup diagnostics do not require a separate suspension setting");
    check_true(strstr(text, "language_save") && strstr(text, "501") && !strstr(text, "pin_hash") &&
               !strstr(text, "grant_secret") && !strstr(text, "message"), "summary uses safe categories and stable codes only");
    cJSON_Delete(root);
    check_true(!ptc_ui_setup_diagnostic_json(&model, text, 8), "small diagnostic buffer rejected");
    check_true(ptc_ui_parent_read_only_action(&model, 4), "diagnostic export is a read-only action");
    check_true(!ptc_ui_parent_read_only_action(&model, 0), "activation is never read-only");
    model.status_loaded = model.setup_pin_ready = model.environment_available = model.environment_atmosphere = true;
    model.restriction_enabled_available = model.restriction_enabled = true;
    model.setup_issue_mask = 0;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
    snprintf(model.environment_hos, sizeof(model.environment_hos), "22.5.0");
    snprintf(model.environment_model, sizeof(model.environment_model), "mariko-oled");
    snprintf(model.environment_atmosphere_version, sizeof(model.environment_atmosphere_version), "1.11.2");
    check_true(ptc_ui_setup_reference_matches(&model) && !ptc_ui_setup_has_issues(&model), "reference environment check uses all fields");
    check_true(ptc_ui_setup_diagnostic_json(&model, text, sizeof(text)), "enabled controls diagnostic generated");
    root = cJSON_Parse(text);
    check_int(cJSON_GetObjectItemCaseSensitive(root, "parental_control_enabled")->valueint, 1,
              "enabled parental controls suffice for the control status check");
    cJSON_Delete(root);
    model.restriction_enabled = false;
    check_true(ptc_ui_setup_has_issues(&model), "disabled controls are advisory issues");
    check_true(ptc_ui_setup_diagnostic_json(&model, text, sizeof(text)), "disabled controls diagnostic generated");
    root = cJSON_Parse(text);
    check_int(cJSON_GetObjectItemCaseSensitive(root, "parental_control_enabled")->valueint, 0,
              "disabled controls remain distinct from unknown controls");
    cJSON_Delete(root);
    model.restriction_enabled_available = false;
    check_true(ptc_ui_setup_has_issues(&model), "unreadable controls remain advisory issues");
    model.environment_atmosphere_version[0] = '\0';
    check_true(!ptc_ui_setup_reference_matches(&model), "missing Atmosphere version is unconfirmed");
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_SETUP;
    model.setup_step = PTC_UI_SETUP_PREPARE;
    model.setup_legacy_completed_candidate = true;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    ptc_ui_setup_sync(&model);
    check_true(model.setup_wizard_completed && model.setup_step == 0 && model.view == PTC_UI_CHILD,
               "legacy completed install migrates without onboarding");
    check_int(ptc_ui_migrate_setup_step(2, 5), PTC_UI_SETUP_PARENT, "v5 progress resumes settings");
    check_int(ptc_ui_migrate_setup_step(5, 5), PTC_UI_SETUP_PREPARE, "invalid v5 progress resets safely");
}

static void test_standalone_parent_release(void)
{
    const uint64_t minus = UINT64_C(1) << 11;
    const uint64_t zr = UINT64_C(1) << 9;
    bool pending = false;
    check_true(!ptc_ui_single_button_release_update(&pending, minus, minus, minus, true),
               "standalone Minus waits for release");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, minus, true),
               "held standalone Minus does not enter PIN");
    check_true(ptc_ui_single_button_release_update(&pending, minus, 0, 0, true) && !pending,
               "standalone Minus release enters PIN once");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
               "released Minus cannot retrigger PIN");
    for (int order = 0; order < 2; ++order) {
        check_true(!ptc_ui_single_button_release_update(&pending, minus, minus | zr, minus | zr, true),
                   "overlay chord does not arm standalone parent entry");
        check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, order ? minus : zr, true),
                   "either first chord release stays outside PIN");
        check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
                   "final overlay chord release stays outside PIN");
    }
    check_true(!ptc_ui_single_button_release_update(&pending, minus, minus, minus, true) && pending,
               "Minus can arrive before the overlay modifier");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, zr, minus | zr, true) && !pending,
               "joining modifier cancels the earlier standalone press");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, minus, true) &&
               !ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
               "modifier-first release cannot revive a cancelled Minus press");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, zr, zr, true) &&
               !ptc_ui_single_button_release_update(&pending, minus, minus, minus | zr, true) &&
               !ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
               "modifier-first press cannot fall back to standalone entry");
    ptc_ui_single_button_release_update(&pending, minus, minus, minus, true);
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, minus, false) && !pending,
               "leaving the child page or opening a modal cancels a pending press");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
               "returning to the child page does not replay an old release");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, minus, true) && !pending,
               "a held button seen without its press cannot arm parent entry");
    check_true(!ptc_ui_single_button_release_update(&pending, minus, minus, minus, true) &&
               ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
               "a new independent Minus press still works after a cancelled chord");
    {
        PtcUiShortcutHoldState custom = {0};
        for (int sample = 0; sample < 4; ++sample) {
            check_true(!ptc_ui_single_button_release_update(
                &pending, minus, sample == 0 ? minus | zr : 0, minus | zr, true),
                "configured Minus chord never triggers the standalone entrance");
            check_true(ptc_ui_shortcut_hold_update(&custom, true, 4) == (sample == 3),
                       "custom chord keeps its independent hold threshold");
        }
        check_true(!ptc_ui_single_button_release_update(&pending, minus, 0, 0, true),
                   "completed custom chord does not trigger another PIN on release");
    }
}

static void test_shortcut_hold_and_setup_migration(void)
{
    PtcUiShortcutHoldState hold = {0};
    PtcUiConfirmHoldState confirm_hold = {0};
    uint64_t lr_right = UINT64_C(0x10) | UINT64_C(0x40) | UINT64_C(0x4000);
    uint64_t shoulders = UINT64_C(0x40) | UINT64_C(0x80) | UINT64_C(0x100) | UINT64_C(0x200);
    uint64_t btn_l = UINT64_C(0x40), btn_r = UINT64_C(0x80);
    uint64_t btn_zl = UINT64_C(0x100), btn_zr = UINT64_C(0x200);
    uint64_t btn_plus = UINT64_C(0x400);
    uint64_t btn_left = UINT64_C(0x1000), btn_up = UINT64_C(0x2000);
    uint64_t btn_right = UINT64_C(0x4000), btn_down = UINT64_C(0x8000);
    uint64_t lr_down = btn_l | btn_r | btn_down;
    uint64_t zlzr_down = btn_zl | btn_zr | btn_down;
    uint64_t lr_plus = btn_l | btn_r | btn_plus;
    uint64_t legacy_xy = UINT64_C(0x4) | UINT64_C(0x8);
    check_true(ptc_ui_shortcut_mask_held(lr_right, lr_right), "L+R+right chord matches all configured buttons");
    check_true(!ptc_ui_shortcut_mask_held(lr_right, lr_right & ~UINT64_C(0x4000)),
               "incomplete L+R+right chord does not match");
    check_true(!ptc_ui_shortcut_chord_blocking(0, shoulders, btn_down),
               "empty custom shortcut never blocks child input");
    check_true(!ptc_ui_shortcut_chord_blocking(lr_down, shoulders, btn_down),
               "standalone Down is not blocked by L+R+Down parent shortcut");
    check_true(!ptc_ui_shortcut_chord_blocking(zlzr_down, shoulders, btn_down),
               "standalone Down is not blocked by ZL+ZR+Down parent shortcut");
    check_true(!ptc_ui_shortcut_chord_blocking(lr_plus, shoulders, btn_plus),
               "standalone Plus is not blocked by L+R+Plus parent shortcut");
    check_true(ptc_ui_shortcut_chord_blocking(lr_down, shoulders, btn_l),
               "holding L starts suppressing child actions for L+R+Down chord");
    check_true(ptc_ui_shortcut_chord_blocking(lr_down, shoulders, btn_r | btn_down),
               "holding R+Down suppresses child actions for L+R+Down chord");
    check_true(ptc_ui_shortcut_chord_blocking(lr_down, shoulders, lr_down),
               "holding full L+R+Down chord suppresses child actions");
    check_true(ptc_ui_shortcut_chord_blocking(zlzr_down, shoulders, btn_zl),
               "holding ZL suppresses child language shortcut while forming ZL+ZR+Down chord");
    check_true(!ptc_ui_shortcut_chord_blocking(legacy_xy, shoulders, UINT64_C(0x4)),
               "legacy non-shoulder chord keeps standalone single button working");
    check_true(ptc_ui_shortcut_chord_blocking(legacy_xy, shoulders, legacy_xy),
               "legacy non-shoulder chord suppresses child actions once both buttons are held");
    check_true(ptc_ui_stick_direction_mask(0, 0, 16000, btn_left, btn_right, btn_up, btn_down) == 0,
               "centered stick produces no direction");
    check_true(ptc_ui_stick_direction_mask(16000, -16000, 16000, btn_left, btn_right, btn_up, btn_down) == 0,
               "stick on deadzone edge produces no direction");
    check_true(ptc_ui_stick_direction_mask(-17000, -28000, 16000, btn_left, btn_right, btn_up, btn_down) == btn_down,
               "diagonal down-left stick with stronger vertical axis emits only Down");
    check_true(ptc_ui_stick_direction_mask(-28000, -17000, 16000, btn_left, btn_right, btn_up, btn_down) == btn_left,
               "diagonal down-left stick with stronger horizontal axis emits only Left");
    check_true(ptc_ui_stick_direction_mask(20000, 20000, 16000, btn_left, btn_right, btn_up, btn_down) == btn_up,
               "diagonal stick emits a single cardinal direction on exact tie");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4), "first shortcut sample waits");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4), "second shortcut sample waits");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4), "third shortcut sample waits");
    check_true(ptc_ui_shortcut_hold_update(&hold, true, 4), "fourth configured sample triggers shortcut");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4), "held shortcut triggers only once");
    check_true(!ptc_ui_shortcut_hold_update(&hold, false, 4), "release resets shortcut latch");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4) &&
               !ptc_ui_shortcut_hold_update(&hold, true, 4) &&
               !ptc_ui_shortcut_hold_update(&hold, false, 4),
               "early release never triggers shortcut");
    check_true(!ptc_ui_shortcut_hold_update(&hold, true, 4) &&
               !ptc_ui_shortcut_hold_update(&hold, true, 4) &&
               !ptc_ui_shortcut_hold_update(&hold, true, 4) &&
               ptc_ui_shortcut_hold_update(&hold, true, 4),
               "shortcut can trigger again after complete release");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, true, 1000, 1000),
               "confirm hold starts without completing");
    check_int(ptc_ui_confirm_hold_progress(&confirm_hold, 1500, 1000), 500,
              "confirm hold exposes elapsed-time progress");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, true, 1999, 1000),
               "confirm hold waits through 999ms");
    check_true(ptc_ui_confirm_hold_update(&confirm_hold, true, 2000, 1000),
               "confirm hold completes at exactly one second");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, true, 2200, 1000),
               "completed hold submits only once");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, false, 2201, 1000),
               "release resets confirm hold");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, true, 5000, 1000) &&
               !ptc_ui_confirm_hold_update(&confirm_hold, true, 4999, 1000) &&
               !ptc_ui_confirm_hold_update(&confirm_hold, true, 5998, 1000) &&
               ptc_ui_confirm_hold_update(&confirm_hold, true, 5999, 1000),
               "clock rollback restarts the one-second hold safely");
    check_true(!ptc_ui_confirm_hold_update(&confirm_hold, false, 6000, 1000),
               "release resets confirm hold after clock rollback");
    {
        bool ignore_touch_until_release = true;
        check_true(!ptc_ui_touch_after_entry_allowed(&ignore_touch_until_release, true),
                   "touch held while opening PIN is ignored");
        check_true(!ptc_ui_touch_after_entry_allowed(&ignore_touch_until_release, false) &&
                   !ignore_touch_until_release,
                   "opening touch must be fully released before PIN accepts touch");
        check_true(ptc_ui_touch_after_entry_allowed(&ignore_touch_until_release, true),
                   "a new touch after release is accepted by PIN");
    }
    check_int(ptc_ui_confirm_hold_progress(&confirm_hold, 6000, 1000), 0,
              "released confirm hold clears progress");
    check_true(ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_MINUTES) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_NUMPAD) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_MINUTE_EDITOR) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_CREDENTIAL) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_SHORTCUT_MANAGER) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_SCHEDULED) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_AUTONOMY) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_BEDTIME) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_BEDTIME_WINDOW) &&
               ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_BEDTIME_SPECIAL),
               "touch primary actions share the visible Plus save shortcut");
    check_true(!ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_CONFIRM) &&
               !ptc_ui_overlay_primary_uses_plus(PTC_UI_OVERLAY_BEDTIME_BULK),
               "A-labelled primary actions keep their matching touch dispatch");

    check_int(ptc_ui_migrate_setup_step(0, 3), 0, "completed older wizard remains complete");
    check_int(ptc_ui_migrate_setup_step(3, 3), PTC_UI_SETUP_PREPARE, "unfinished older wizard restarts safely");
    check_int(ptc_ui_migrate_setup_step(3, 4), PTC_UI_SETUP_PREPARE, "unfinished v4 theme migrates to preparation");
    check_int(ptc_ui_migrate_setup_step(5, 4), PTC_UI_SETUP_PREPARE, "unfinished v4 zone migrates to preparation");
}

static void test_bedtime_save_restriction_projection(void)
{
    PtcUiModel model = {0};
    PtcRules rules;
    uint16_t holiday_day = 0;
    int weekday;
    char text[128];

    ptc_rules_default(&rules);
    model.day_index = 2380;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.bedtime_policy = rules.bedtime;
    model.draft_bedtime_policy = rules.bedtime;
    model.draft_bedtime_policy.enabled = true;
    model.draft_bedtime_policy.calendar_enabled = false;
    model.draft_bedtime_policy.scheduled_override.present = false;
    for (int day = 0; day < 7; ++day) model.draft_bedtime_policy.week[day].enabled = false;
    weekday = ptc_weekday_from_day_index(model.day_index);
    model.draft_bedtime_policy.week[weekday] = (PtcBedtimeWindow){true, 1260, 420};

    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_RESTRICT,
               "bedtime save detects an active weekly window");
    check_int(ptc_ui_bedtime_save_impact(&model, 1200, 1000), PTC_UI_BEDTIME_IMPACT_NONE,
               "bedtime save stays ordinary outside the window");
    model.draft_bedtime_policy.enabled = false;
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_NONE,
               "disabled bedtime master switch cannot immediately restrict");
    model.draft_bedtime_policy.enabled = true;
    model.bedtime_active = true;
    model.bedtime_skipped = false;
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_NONE,
               "already enforced bedtime is not advertised as a new immediate restriction");
    model.bedtime_skipped = true;
    model.bedtime_skipped_window_available = true;
    model.bedtime_skipped_window_instance_id = ptc_bedtime_window_instance_id(model.day_index, 1260);
    model.bedtime_skipped_start_day_index = model.day_index;
    model.bedtime_skipped_start_minute = 1260;
    check_true(ptc_ui_bedtime_skip_matches_policy(&model, &model.draft_bedtime_policy),
               "saved skip matches the same policy window");
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_SKIPPED,
               "same skipped window stays skipped after save");
    model.bedtime_skipped_window_available = false;
    model.bedtime_window_instance_id = ptc_bedtime_window_instance_id(model.day_index, 1260);
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_SKIPPED,
               "current skipped instance also prevents a false restriction warning");
    model.bedtime_skipped_window_available = true;
    model.draft_bedtime_policy.week[weekday].start_minute = 1290;
    check_true(!ptc_ui_bedtime_skip_matches_policy(&model, &model.draft_bedtime_policy),
               "a changed window no longer shows an old skip badge");
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 1000), PTC_UI_BEDTIME_IMPACT_RESTRICT,
               "changing the skipped window instance can immediately restrict");
    model.draft_bedtime_policy.week[weekday].start_minute = 1260;
    check_int(ptc_ui_bedtime_save_impact(&model, 1320, 100000), PTC_UI_BEDTIME_IMPACT_UNKNOWN,
               "stale skip status gives an uncertain warning");
    model.bedtime_active = false;
    model.bedtime_skipped = false;
    model.bedtime_skipped_window_available = false;
    model.bedtime_next_available = true;
    model.bedtime_next_start_day_index = model.day_index;
    model.bedtime_next_start_minute = 21 * 60;
    ptc_ui_format_bedtime_quota_notice(&model, 1000, text, sizeof(text));
    check_true(strstr(text, "今晚 21:00 起受就寝限制") != NULL,
        "quota estimate names tonight's independent bedtime restriction");
    model.bedtime_active = true;
    ptc_ui_format_bedtime_quota_notice(&model, 1000, text, sizeof(text));
    check_true(strstr(text, "调整额度不会立即解除限制") != NULL,
        "active bedtime warning overrides the daily quota estimate");
    model.bedtime_active = false;
    model.school_status.current.active = true;
    ptc_ui_format_bedtime_quota_notice(&model, 1000, text, sizeof(text));
    check_true(strstr(text, "上课时段") != NULL && strstr(text, "就寝") == NULL,
        "active school warning reports school hours rather than bedtime");
    model.school_status.current.active = false;
    model.school_status.skipped.active = true;
    ptc_ui_format_bedtime_quota_notice(&model, 1000, text, sizeof(text));
    check_true(strstr(text, "本段上课限制已跳过") != NULL,
        "skipped school notice explains remaining limits");
    model.school_status.skipped.active = false;
    model.bedtime_next_available = false;

    model.bedtime_section = PTC_UI_BEDTIME_SCHEDULED;
    model.draft_bedtime_policy.scheduled_override.present = true;
    model.draft_bedtime_policy.scheduled_override.start_day_index = model.day_index;
    model.draft_bedtime_policy.scheduled_override.end_day_index = model.day_index;
    model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    model.draft_bedtime_policy.scheduled_override.rule.window = (PtcBedtimeWindow){true, 1380, 360};
    check_int(ptc_ui_bedtime_save_impact(&model, 1390, 1000), PTC_UI_BEDTIME_IMPACT_RESTRICT,
               "bedtime save resolves an active specified-date window");

    check_true(ptc_day_index_from_date(2026, 10, 1, &holiday_day),
               "bedtime holiday projection date converts");
    model.day_index = holiday_day;
    model.bedtime_section = PTC_UI_BEDTIME_CALENDAR;
    model.draft_bedtime_policy.scheduled_override.present = false;
    model.draft_bedtime_policy.calendar_enabled = true;
    model.draft_bedtime_policy.holiday_rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    model.draft_bedtime_policy.holiday_rule.window = (PtcBedtimeWindow){true, 1320, 420};
    check_int(ptc_ui_bedtime_save_impact(&model, 1330, 1000), PTC_UI_BEDTIME_IMPACT_RESTRICT,
               "bedtime save resolves an active statutory-holiday window");
    check_int(ptc_ui_bedtime_save_impact(&model, 1440, 1000), PTC_UI_BEDTIME_IMPACT_NONE,
               "bedtime save rejects an invalid minute of day");

    model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
    model.bedtime_policy.calendar_enabled = false;
    model.bedtime_policy.scheduled_override.present = false;
    model.draft_bedtime_policy.scheduled_override.present = true;
    check_true(ptc_ui_bedtime_section_dirty(&model, PTC_UI_BEDTIME_WEEKLY),
        "weekly section includes the shared master switch");
    check_true(ptc_ui_bedtime_section_dirty(&model, PTC_UI_BEDTIME_CALENDAR),
        "calendar section detects its own edits");
    {
        PtcBedtimePolicy merged = ptc_ui_bedtime_section_policy(&model, PTC_UI_BEDTIME_WEEKLY);
        check_true(!merged.calendar_enabled && !merged.scheduled_override.present,
            "saving weekly bedtime does not include other section drafts");
        merged = ptc_ui_bedtime_section_policy(&model, PTC_UI_BEDTIME_CALENDAR);
        check_true(merged.calendar_enabled && !merged.scheduled_override.present,
            "saving holiday bedtime includes only holiday section draft");
        merged = ptc_ui_bedtime_section_policy(&model, PTC_UI_BEDTIME_SCHEDULED);
        check_true(!merged.calendar_enabled && merged.scheduled_override.present,
            "saving specified-date bedtime preserves the saved holiday section");
    }
    {
        PtcUiModel scoped = {0};
        scoped.bedtime_policy = rules.bedtime;
        scoped.draft_bedtime_policy = rules.bedtime;
        if (offsetof(PtcBedtimeWindow, start_minute) > sizeof(bool)) {
            ((unsigned char *)&scoped.draft_bedtime_policy.week[0])[sizeof(bool)] ^= 0x5a;
            ((unsigned char *)&scoped.draft_bedtime_policy.holiday_rule.window)[sizeof(bool)] ^= 0xa5;
            ((unsigned char *)&scoped.draft_bedtime_policy.scheduled_override.rule.window)[sizeof(bool)] ^= 0x3c;
        }
        check_true(!ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_WEEKLY) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_CALENDAR) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_SCHEDULED),
                   "padding-only differences never create bedtime drafts");
        scoped.draft_bedtime_policy.week[0].start_minute += 15;
        check_true(ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_WEEKLY) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_CALENDAR) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_SCHEDULED),
                   "editing weekly bedtime dirties only the weekly page");
        scoped.draft_bedtime_policy = scoped.bedtime_policy;
        scoped.draft_bedtime_policy.calendar_enabled = !scoped.bedtime_policy.calendar_enabled;
        check_true(!ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_WEEKLY) &&
                   ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_CALENDAR) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_SCHEDULED),
                   "editing holiday bedtime dirties only the holiday page");
        scoped.draft_bedtime_policy = scoped.bedtime_policy;
        scoped.draft_bedtime_policy.scheduled_override.present =
            !scoped.bedtime_policy.scheduled_override.present;
        check_true(!ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_WEEKLY) &&
                   !ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_CALENDAR) &&
                   ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_SCHEDULED),
                   "editing specified-date bedtime dirties only that page");
        scoped.draft_bedtime_policy.week[0].start_minute += 15;
        ptc_ui_bedtime_discard_section(&scoped, PTC_UI_BEDTIME_SCHEDULED);
        check_true(!ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_SCHEDULED) &&
                   ptc_ui_bedtime_section_dirty(&scoped, PTC_UI_BEDTIME_WEEKLY),
                   "discarding one bedtime page preserves another page's draft");
    }
}

static void test_plan_blocking_save_gates(void)
{
    PtcUiModel model = {0};
    PtcRules defaults;
    uint16_t holiday_day = 0;
    ptc_rules_default(&defaults);
    check_true(ptc_day_index_from_date(2026, 10, 1, &holiday_day),
        "blocking gate holiday date converts");
    model.day_index = holiday_day;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.played_minutes_available = true;
    model.played_minutes = 20;
    memcpy(model.current_week, defaults.week, sizeof(model.current_week));
    memcpy(model.draft_week, defaults.week, sizeof(model.draft_week));
    model.draft_holiday_enabled = true;
    model.draft_holiday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 10};
    check_true(ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_HOLIDAY, 1000),
        "holiday save requires confirmation when its quota is exhausted");
    model.draft_scheduled_override = (PtcScheduledOverride){true, holiday_day,
        holiday_day, {PTC_RULE_MODE_LIMIT, 10}};
    check_true(ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_SCHEDULED, 1000),
        "temporary plan requires confirmation when its quota is exhausted");
    model.today_override_present = true;
    model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 90};
    check_true(!ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_HOLIDAY, 1000) &&
               !ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_SCHEDULED, 1000),
        "today override prevents false immediate-block warnings");
    model.today_override_present = false;
    model.status_updated_at = 0;
    model.draft_scheduled_override.rule.minutes = 45;
    check_true(ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_SCHEDULED, 1000),
        "unknown usage state requires confirmation when today's quota changes");
}

static void test_rule_result_guidance(void)
{
    PtcUiModel model;
    char message[192];
    char detail[192];
    PtcEffectiveRule restored;
    memset(&model, 0, sizeof(model));
    model.day_index = 1;
    model.played_minutes_available = true;
    model.played_minutes = 20;
    for (int day = 0; day < 7; ++day) {
        model.current_week[day].mode = PTC_RULE_MODE_LIMIT;
        model.current_week[day].minutes = 60;
        model.draft_week[day] = model.current_week[day];
    }
    model.draft_week[ptc_weekday_from_day_index(model.day_index)].minutes = 90;
    snprintf(model.rule_source, sizeof(model.rule_source), "today_override");
    ptc_ui_format_weekly_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "当前不变") != NULL && strstr(detail, "清除今日额度调整后") != NULL &&
               strstr(detail, "90") != NULL && strstr(detail, "20") != NULL && strstr(detail, "70") != NULL,
               "weekly override result states conclusion and calculation basis");
    snprintf(model.rule_source, sizeof(model.rule_source), "weekly");
    ptc_ui_format_weekly_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "影响今天") != NULL && strstr(detail, "额度 90") != NULL,
               "weekly result states immediate effect without an override");
    model.draft_week[ptc_weekday_from_day_index(model.day_index)] =
        model.current_week[ptc_weekday_from_day_index(model.day_index)];
    model.draft_week[3].minutes = 120;
    ptc_ui_format_weekly_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "其他日期") != NULL && strstr(message, "今天不受影响") != NULL,
               "weekly result identifies edits to other dates");

    model.today_override_present = true;
    model.today_override_rule.mode = PTC_RULE_MODE_LIMIT;
    model.today_override_rule.minutes = 45;
    model.holiday_enabled = true;
    model.holiday_rule.mode = PTC_RULE_MODE_LIMIT;
    model.holiday_rule.minutes = 120;
    model.calendar_covered = true;
    restored = ptc_ui_rule_after_today_restore(&model);
    check_int(restored.source, PTC_RULE_SOURCE_WEEKLY, "ordinary restore falls back to weekly plan");
    ptc_ui_format_restore_today_basis(&model, detail, sizeof(detail));
    check_true(strstr(detail, "今日额度调整当前值") != NULL && strstr(detail, "额度 45") != NULL &&
               strstr(detail, "周计划") != NULL && strstr(detail, "额度 60") != NULL,
               "restore confirmation exposes current and restored calculation basis");

    model.draft_holiday_enabled = false;
    model.today_override_present = false;
    snprintf(model.rule_source, sizeof(model.rule_source), "weekly");
    ptc_ui_format_holiday_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "未启用") != NULL && strstr(message, "不受影响") != NULL &&
               strstr(detail, "总开关") != NULL && strstr(detail, "额度") == NULL && strstr(detail, "分钟") == NULL,
               "disabled holiday save gives a direct conclusion without calculation detail");
    model.draft_holiday_enabled = true;
    model.calendar_covered = true;
    model.draft_holiday_rule = model.holiday_rule;
    snprintf(model.rule_source, sizeof(model.rule_source), "statutory_holiday");
    ptc_ui_format_holiday_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "影响今天") != NULL && strstr(detail, "国家法定休假日") != NULL &&
               strstr(detail, "额度 120") != NULL,
               "active holiday save gives source and calculation basis");

    model.today_override_present = true;
    model.today_override_rule.mode = PTC_RULE_MODE_LIMIT;
    model.today_override_rule.minutes = 45;
    snprintf(model.rule_source, sizeof(model.rule_source), "today_override");
    ptc_ui_format_holiday_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "当前不变") != NULL && strstr(detail, "今日额度调整优先") != NULL &&
                strstr(detail, "120") == NULL && strstr(detail, "分钟") == NULL,
                "holiday override result omits unchanged calculation detail");
}

static void test_numeric_input(void)
{
    PtcUiModel model;
    PtcUiValueRepeatState repeat = {0};
    uint16_t value = 0;
    char console_date[64];
    memset(&model, 0, sizeof(model));
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 1000), 1,
              "value repeat changes immediately on first push");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 1299), 0,
              "value repeat waits 300ms before repeating");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 1300), 1,
              "value repeat starts at 300ms");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 1700), 5,
              "value repeat uses five-minute steps at 700ms");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 2400), 15,
              "value repeat uses fifteen-minute steps at 1400ms");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 2432), 0,
              "fast repeat waits its 33ms interval");
    check_int(ptc_ui_value_repeat_update(&repeat, 1, false, 2433), 15,
              "fast repeat fires after 33ms");
    check_int(ptc_ui_value_repeat_update(&repeat, 0, false, 2500), 0,
              "releasing resets value repeat");
    check_int(ptc_ui_value_repeat_update(&repeat, -1, true, 3000), -1,
              "hour repeat changes immediately");
    check_int(ptc_ui_value_repeat_update(&repeat, -1, true, 4400), -1,
              "hour repeat accelerates frequency without changing magnitude");
    model.confirm_hold_required = true;
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_MINUTES,
        "输入额度", "1 到 1440 分钟", 4, 1, 1440, 60);
    check_true(!model.confirm_hold_required, "numpad open resets confirm_hold_required");
    check_int(model.overlay, PTC_UI_OVERLAY_MINUTE_EDITOR, "quota opens the shared duration editor");
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.confirm_hold_required = true;
    ptc_ui_cancel_overlay(&model);
    check_true(!model.confirm_hold_required, "cancel overlay resets confirm_hold_required");
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_MINUTES,
        "输入额度", "1 到 1440 分钟", 4, 1, 1440, 60);
    check_true(strcmp(model.duration_hours_text, "1") == 0 &&
               strcmp(model.duration_minutes_text, "0") == 0 &&
               model.duration_field == PTC_UI_DURATION_MINUTES,
               "duration editor splits the initial total and focuses minutes");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "24");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 1440, "24 hours is the daily maximum");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "1");
    check_true(!ptc_ui_numpad_validate(&model, &value), "24 hours and one minute exceeds the daily maximum");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "0");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "60");
    check_true(!ptc_ui_numpad_validate(&model, &value), "minute component rejects 60");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    check_true(!ptc_ui_numpad_validate(&model, &value), "zero duration is rejected");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "1");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 1, "one minute is accepted");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "59");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 59, "zero hours and 59 minutes is accepted");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "1");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 60, "one hour converts to 60 minutes");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "59");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 119, "one hour 59 converts to 119 minutes");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "2");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "1");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 121, "ordinary quota accepts 121 minutes");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "23");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "59");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 1439, "23 hours 59 converts to 1439 minutes");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
        "临时加时", "1 到 120 分钟", 3, 1, 120, 15);
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "2");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 120, "two hours is the add-time maximum");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "1");
    check_true(!ptc_ui_numpad_validate(&model, &value), "two hours and one minute exceeds add-time maximum");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
        "输入额度", "1 到 1440 分钟", 4, 1, 1440, 60);
    model.numpad_cursor = 4;
    ptc_ui_numpad_activate(&model);
    check_true(strcmp(model.duration_minutes_text, "5") == 0,
               "first digit replaces the focused minute component");
    ptc_ui_duration_toggle_field(&model);
    model.numpad_cursor = 1;
    ptc_ui_numpad_activate(&model);
    check_true(strcmp(model.duration_hours_text, "2") == 0 &&
               ptc_ui_duration_value(&model, &value) && value == 125,
               "field toggle lets the keypad replace hours independently");
    ptc_ui_numpad_backspace(&model);
    check_true(model.duration_hours_text[0] == '\0' && !ptc_ui_duration_value(&model, &value),
               "backspace clears the preselected active component");
    ptc_ui_duration_select_field(&model, PTC_UI_DURATION_MINUTES);
    ptc_ui_numpad_clear(&model);
    check_true(model.duration_minutes_text[0] == '\0', "clear only clears the active component");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_WEEKLY_MINUTES, PTC_UI_OVERLAY_NONE,
        "设置周一的周计划额度", "输入 1 到 1440 分钟", 4, 1, 1440, 60);
    ptc_ui_numpad_adjust(&model, 15);
    check_true(strcmp(model.duration_hours_text, "1") == 0 &&
               strcmp(model.duration_minutes_text, "15") == 0,
               "weekly quick increase updates both duration components");
    ptc_ui_numpad_adjust(&model, -100);
    check_true(strcmp(model.duration_hours_text, "0") == 0 &&
               strcmp(model.duration_minutes_text, "1") == 0,
               "weekly quick adjustment clamps to minimum");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
        "输入额度", "1 到 1440 分钟", 4, 1, 1440, 60);
    check_true(model.duration_field == PTC_UI_DURATION_MINUTES, "default focus is minutes");
    ptc_ui_duration_step_field(&model, 1);
    check_true(strcmp(model.duration_hours_text, "1") == 0 &&
               strcmp(model.duration_minutes_text, "1") == 0 && model.numpad_current == 61,
               "step minute +1 updates minutes to 1 and total to 61");
    ptc_ui_duration_step_field(&model, 58);
    check_true(strcmp(model.duration_minutes_text, "59") == 0, "step minute to 59");
    ptc_ui_duration_step_field(&model, 1);
    check_true(strcmp(model.duration_hours_text, "2") == 0 &&
               strcmp(model.duration_minutes_text, "0") == 0,
               "minute step carries into the next hour");
    ptc_ui_duration_select_field(&model, PTC_UI_DURATION_HOURS);
    ptc_ui_duration_step_field(&model, 1);
    check_true(strcmp(model.duration_hours_text, "3") == 0 && model.numpad_current == 180,
               "step hour +1 updates total by one hour");
    ptc_ui_duration_step_field(&model, -3);
    check_true(strcmp(model.duration_hours_text, "2") == 0 &&
               strcmp(model.duration_minutes_text, "0") == 0,
               "hour field never magnifies a repeated step into multiple hours");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_HOLIDAY_MINUTES, PTC_UI_OVERLAY_NONE,
        "设置法定休假日额度", "输入 1 到 1440 分钟", 4, 1, 1440, 120);
    check_int(model.overlay, PTC_UI_OVERLAY_MINUTE_EDITOR,
              "statutory holiday quota uses the compact minute editor");
    check_true(model.duration_hours_replace_on_input && model.duration_minutes_replace_on_input &&
               strcmp(model.duration_hours_text, "2") == 0 && strcmp(model.duration_minutes_text, "0") == 0,
               "holiday editor preselects both current duration components");
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MAKEUP_MINUTES, PTC_UI_OVERLAY_NONE,
        "设置调休工作日额度", "输入 1 到 1440 分钟", 4, 1, 1440, 60);
    check_int(model.overlay, PTC_UI_OVERLAY_MINUTE_EDITOR,
              "makeup workday quota uses the compact minute editor");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_SCHEDULED_MINUTES, PTC_UI_OVERLAY_SCHEDULED,
        "设置指定日期额度", "输入 1 到 1440 分钟", 4, 1, 1440, 90);
    check_int(model.overlay, PTC_UI_OVERLAY_MINUTE_EDITOR,
              "scheduled quota uses the compact minute editor");
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_GRANT_MINUTES, PTC_UI_OVERLAY_NONE,
        "设置代码时长", "合法面额", 4, 1, 240, 120);
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "2");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "1");
    check_true(!ptc_ui_numpad_validate(&model, &value), "grant editor rejects an illegal direct denomination");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "2");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "30");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 150,
               "grant editor accepts a protocol denomination");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "2");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    model.numpad_current = 120;
    ptc_ui_duration_select_field(&model, PTC_UI_DURATION_MINUTES);
    ptc_ui_duration_step_field(&model, 1);
    check_int(model.numpad_current, 150, "grant step advances to the next legal denomination");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_OFFLINE_CODE, PTC_UI_OVERLAY_NONE,
        "输入加时码", "8 位数字", 8, 0, 0, 0);
    for (int slot = 0; slot < 8; ++slot) {
        PtcUiRect rect = ptc_ui_code_slot_rect(slot);
        check_true(rect.w > 0 && rect.h > 0, "every offline code digit has a visible slot");
        if (slot > 0) {
            PtcUiRect previous = ptc_ui_code_slot_rect(slot - 1);
            check_true(previous.x + previous.w < rect.x, "offline code slots do not overlap");
        }
    }
    check_true(ptc_ui_code_slot_rect(4).x -
               (ptc_ui_code_slot_rect(3).x + ptc_ui_code_slot_rect(3).w) > 6,
               "offline code slots show a larger four-digit group gap");
    snprintf(model.numpad_text, sizeof(model.numpad_text), "1051468");
    check_true(!ptc_ui_numpad_validate(&model, NULL), "short code rejected");
    snprintf(model.numpad_text, sizeof(model.numpad_text), "10514680");
    check_true(ptc_ui_numpad_validate(&model, NULL), "eight-digit code accepted");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_BEDTIME_TIME, PTC_UI_OVERLAY_BEDTIME_WINDOW,
        "设置开始时间", "选择小时或分钟", 4, 0, 1439, 0);
    check_int(model.overlay, PTC_UI_OVERLAY_MINUTE_EDITOR, "bedtime uses the shared value editor");
    ptc_ui_duration_step_field(&model, -1);
    check_int(model.numpad_current, 1439, "bedtime minute step wraps before midnight");
    ptc_ui_numpad_adjust(&model, 15);
    check_int(model.numpad_current, 14, "bedtime shoulder adjustment wraps after midnight");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "24");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "0");
    check_true(!ptc_ui_numpad_validate(&model, &value), "bedtime rejects hour 24");
    snprintf(model.duration_hours_text, sizeof(model.duration_hours_text), "23");
    snprintf(model.duration_minutes_text, sizeof(model.duration_minutes_text), "59");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 1439,
               "bedtime accepts 23:59");

    memset(console_date, 0, sizeof(console_date));
    model.status_loaded = false;
    model.day_index = 2380;
    ptc_ui_format_console_date(&model, console_date, sizeof(console_date));
    check_true(strcmp(console_date, "主机日期待刷新") == 0,
               "console date stays unknown until status is loaded");
    model.status_loaded = true;
    ptc_ui_format_console_date(&model, console_date, sizeof(console_date));
    check_true(strcmp(console_date, "主机今天 2026-07-08") == 0,
               "console date renders the status day index for code generation");

    /* Date numpad: grant local date & date range start */
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_GRANT_DATE, PTC_UI_OVERLAY_NONE,
        "生效日期", "仅限今天或未来日期（8 位）", 8, 2380, UINT16_MAX, 2380);
    ptc_ui_numpad_set_initial_text(&model, "20260708", true);
    check_int(model.overlay, PTC_UI_OVERLAY_NUMPAD, "grant date uses inline numpad overlay");
    check_true(strcmp(model.numpad_text, "20260708") == 0, "grant date pre-fills initial text");
    check_true(model.numpad_replace_on_input, "grant date sets replace-on-input for initial text");
    ptc_ui_numpad_step_value(&model, -7);
    check_int(model.numpad_current, 2380, "date step clamps at minimum today");
    check_true(strcmp(model.numpad_text, "20260708") == 0, "clamped date text stays today");
    ptc_ui_numpad_step_value(&model, 1);
    check_int(model.numpad_current, 2381, "date step advances by +1 day");
    check_true(strcmp(model.numpad_text, "20260709") == 0, "date text updates after +1 day");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 2381,
               "future date validates cleanly");
    ptc_ui_numpad_set_initial_text(&model, "20260707", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "past date is rejected by grant date numpad");
    ptc_ui_numpad_set_initial_text(&model, "20260230", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "impossible calendar date is rejected");
    for (int qi = 0; qi < 4; ++qi) {
        check_hit(hit_center(&model, ptc_ui_numpad_quick_rect(qi)), PTC_UI_HIT_NUMPAD_QUICK, qi,
                  "date numpad quick buttons are touch-hittable");
    }

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_DATE_START, PTC_UI_OVERLAY_SCHEDULED,
        "格式 YYYYMMDD", "仅限今天或未来日期（8 位）", 8, 2380, 2385, 2380);
    ptc_ui_numpad_set_initial_text(&model, "20260715", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "date start beyond max_start is rejected");
    ptc_ui_numpad_set_initial_text(&model, "20260710", false);
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 2382,
               "date start within bounds is accepted");

    /* Date span & passcode numeric numpads */
    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_DATE_SPAN, PTC_UI_OVERLAY_SCHEDULED,
        "输入持续天数", "范围 1 到 366 天", 3, 1, 366, 7);
    ptc_ui_numpad_set_initial_text(&model, "7", true);
    ptc_ui_numpad_step_value(&model, 7);
    check_int(model.numpad_current, 14, "date span steps +7 days");
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 14, "valid date span accepted");
    ptc_ui_numpad_set_initial_text(&model, "0", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "zero date span rejected");
    ptc_ui_numpad_set_initial_text(&model, "367", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "date span over 366 rejected");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_PASSCODE_CODE, PTC_UI_OVERLAY_PASSCODE_EDITOR,
        "8 位数字加时码", "请输入 8 位纯数字", 8, 0, 0, 0);
    ptc_ui_numpad_set_initial_text(&model, "1234567", false);
    check_true(!ptc_ui_numpad_validate(&model, NULL), "7-digit passcode rejected");
    ptc_ui_numpad_set_initial_text(&model, "12345678", false);
    check_true(ptc_ui_numpad_validate(&model, NULL), "8-digit passcode accepted");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_PASSCODE_MINUTES, PTC_UI_OVERLAY_PASSCODE_EDITOR,
        "每次加时时长", "1-240", 3, 1, 240, 30);
    ptc_ui_numpad_set_initial_text(&model, "30", true);
    ptc_ui_numpad_step_value(&model, -15);
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 15, "passcode minutes step and validate");
    ptc_ui_numpad_set_initial_text(&model, "241", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "passcode minutes above max rejected");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_PASSCODE_MAX_USES, PTC_UI_OVERLAY_PASSCODE_EDITOR,
        "可用次数", "1-10", 2, 1, 10, 1);
    ptc_ui_numpad_set_initial_text(&model, "1", true);
    ptc_ui_numpad_step_value(&model, 5);
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 6, "passcode max uses step and validate");
    ptc_ui_numpad_set_initial_text(&model, "11", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "passcode max uses above max rejected");

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_PASSCODE_INTERVAL, PTC_UI_OVERLAY_PASSCODE_EDITOR,
        "间隔天数", "2-365", 3, 2, 365, 3);
    ptc_ui_numpad_set_initial_text(&model, "3", true);
    ptc_ui_numpad_step_value(&model, -7);
    check_true(ptc_ui_numpad_validate(&model, &value) && value == 2, "passcode interval clamps to min 2");
    ptc_ui_numpad_set_initial_text(&model, "1", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "passcode interval below 2 rejected");
    ptc_ui_numpad_set_initial_text(&model, "366", false);
    check_true(!ptc_ui_numpad_validate(&model, &value), "passcode interval above 365 rejected");
    ptc_ui_numpad_finish(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_PASSCODE_EDITOR, "numpad finish returns to passcode editor");
}

static void test_pin_input(void)
{
    PtcUiModel model;
    char mask[PTC_UI_PIN_MAX_DIGITS + 1];
    memset(&model, 0, sizeof(model));
    check_int(ptc_ui_pin_digit_from_vector(0, 20000, 16000), 1, "stick up maps to one");
    check_int(ptc_ui_pin_digit_from_vector(20000, 20000, 16000), 2, "stick upper-right maps to two");
    check_int(ptc_ui_pin_digit_from_vector(20000, 0, 16000), 3, "stick right maps to three");
    check_int(ptc_ui_pin_digit_from_vector(22000, 8000, 16000), 2, "stick 20-degree upper-right maps to two");
    check_int(ptc_ui_pin_digit_from_vector(22000, 6000, 16000), 3, "stick 15-degree right maps to three");
    check_int(ptc_ui_pin_digit_from_vector(8000, -22000, 16000), 4, "stick widened lower-right maps to four");
    check_int(ptc_ui_pin_digit_from_vector(-22000, -8000, 16000), 6, "stick widened lower-left maps to six");
    check_int(ptc_ui_pin_digit_from_vector(-8000, 22000, 16000), 8, "stick widened upper-left maps to eight");
    check_int(ptc_ui_pin_digit_from_vector(0, 0, 16000), -1, "stick deadzone produces no digit");
    check_int(ptc_ui_pin_digit_from_button(0), 1, "dpad up maps to one");
    check_int(ptc_ui_pin_digit_from_button(1), 3, "dpad right maps to three");
    check_int(ptc_ui_pin_digit_from_button(2), 5, "dpad down maps to five");
    check_int(ptc_ui_pin_digit_from_button(3), 7, "dpad left maps to seven");

    ptc_ui_pin_open(&model, "PIN", "guide");
    check_true(ptc_ui_pin_append(&model, 8) && ptc_ui_pin_append(&model, 0) &&
               ptc_ui_pin_append(&model, 9), "pin accepts joystick and button digits");
    ptc_ui_pin_format_mask(&model, mask, sizeof(mask));
    check_true(strcmp(mask, "***") == 0 && strcmp(model.pin_text, "809") == 0,
               "pin display masks entered digits");
    check_true(ptc_ui_pin_backspace(&model) && strcmp(model.pin_text, "80") == 0,
               "pin backspace removes one digit");
    check_true(ptc_ui_pin_validate(&model), "non-empty pin validates");
    model.pin_text[0] = '\0';
    check_true(!ptc_ui_pin_validate(&model) && model.pin_error[0] != '\0',
               "empty pin is rejected with an error");
    memset(model.pin_text, '1', PTC_UI_PIN_MAX_DIGITS);
    model.pin_text[PTC_UI_PIN_MAX_DIGITS] = '\0';
    check_true(ptc_ui_pin_append(&model, 1) == false, "pin rejects input past 64 digits");
    check_true(ptc_ui_hit_test(&model, 0, 0).kind == PTC_UI_HIT_NONE,
               "finished pin model does not expose stale touch hit");
    ptc_ui_pin_open(&model, "PIN", "guide");
    check_true(ptc_ui_hit_test(&model,
                               ptc_ui_pin_key_rect(4).x + 4,
                               ptc_ui_pin_key_rect(4).y + 4).kind == PTC_UI_HIT_PIN_KEY,
               "pin keypad hit test reaches digit four");
    check_true(ptc_ui_hit_test(&model,
                               ptc_ui_pin_backspace_rect().x + 4,
                               ptc_ui_pin_backspace_rect().y + 4).kind == PTC_UI_HIT_PIN_BACKSPACE,
               "pin backspace hit test reaches visible control");
    ptc_ui_pin_finish(&model);
}

static void test_time_previews(void)
{
    PtcUiModel model;
    PtcDayRule before;
    PtcDayRule after;
    char risk[160];
    char recovery[128];
    uint8_t weekday;
    bool capped = false;
    memset(&model, 0, sizeof(model));
    model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
    model.draft_minutes = 60;
    model.played_minutes_available = true;
    model.remaining_available = true;
    model.played_minutes = 20;
    model.remaining_minutes = 40;
    check_int(ptc_ui_today_limit_start_value(&model, 180), 180,
              "today-limit editor keeps a larger reliable current quota");
    model.played_minutes = 0;
    check_int(ptc_ui_today_limit_start_value(&model, 180), 180,
              "zero played time does not reduce a reliable current quota");
    model.played_minutes = 200;
    check_int(ptc_ui_today_limit_start_value(&model, 180), 200,
              "played time wins when it exceeds the current quota");
    model.played_minutes = 10;
    model.remaining_minutes = 0;
    check_int(ptc_ui_today_limit_start_value(&model, 0), 10,
              "played time remains the default after the current quota is exhausted");
    model.played_minutes = 1500;
    check_int(ptc_ui_today_limit_start_value(&model, 0), 1440,
              "played-time default is clamped to the daily maximum");
    model.played_minutes_available = false;
    check_int(ptc_ui_today_limit_start_value(&model, 180), 180,
              "unavailable played time falls back to the effective quota");
    check_int(ptc_ui_today_limit_start_value(&model, 0), 60,
              "invalid unavailable-state fallback uses the documented default");
    model.unrestricted_today = 1;
    check_true(ptc_ui_today_limit_requires_hold(&model, 60),
               "unknown played time requires hold confirmation");
    ptc_ui_format_today_limit_confirmation(&model, risk, sizeof(risk), recovery, sizeof(recovery));
    check_true(strstr(risk, "无法取得额度消耗估算") != NULL &&
               strstr(risk, "可能立即进入时间限制") != NULL &&
               strstr(recovery, "今日不限时") != NULL && strstr(recovery, "临时加时") != NULL &&
               strstr(recovery, "加时码") != NULL,
               "unknown played time explains the risk and all supported release paths");
    model.played_minutes_available = true;
    model.unrestricted_today = 0;
    model.played_minutes = 20;
    check_int(ptc_ui_preview_remaining_minutes(&model), 40, "set-limit preview subtracts played time");
    model.played_minutes_available = false;
    check_int(ptc_ui_preview_remaining_minutes(&model), -1, "unavailable played time is not guessed");
    model.played_minutes_available = true;
    model.played_minutes = 60;
    check_true(ptc_ui_limit_minutes_would_restrict(&model, 60), "equal played and limit requires immediate restriction warning");
    check_true(ptc_ui_today_limit_requires_hold(&model, 60),
               "quota exhaustion requires hold confirmation");
    ptc_ui_format_today_limit_confirmation(&model, risk, sizeof(risk), recovery, sizeof(recovery));
    check_true(strstr(risk, "新额度不高于额度消耗估算") != NULL &&
               strstr(risk, "会立即进入时间限制") != NULL,
               "known exhausted quota explains the immediate restriction risk");
    check_true(ptc_ui_limit_minutes_would_restrict(&model, 30),
               "a quota below played time remains selectable and requires the restriction warning");
    model.played_minutes = 20;
    model.unrestricted_today = 1;
    model.draft_minutes = 60;
    check_true(!ptc_ui_today_limit_requires_hold(&model, 60),
               "safe unlimited-to-limited change does not require hold");
    ptc_ui_format_today_limit_confirmation(&model, risk, sizeof(risk), recovery, sizeof(recovery));
    check_true(strstr(risk, "从不限时改为限时") != NULL &&
               strstr(risk, "立即进入时间限制") == NULL,
               "positive unlimited-to-limited estimate uses the non-exhausted warning");
    model.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
    model.remaining_available = true;
    model.remaining_minutes = 25;
    model.draft_minutes = 15;
    check_int(ptc_ui_preview_remaining_minutes(&model), 40, "add preview stacks on remaining time");
    model.remaining_available = false;
    check_int(ptc_ui_preview_remaining_minutes(&model), -1, "unlimited add preview is unavailable");

    memset(&model, 0, sizeof(model));
    model.status_loaded = true;
    model.played_minutes_available = true;
    model.played_minutes = 20;
    model.remaining_available = true;
    model.remaining_minutes = 40;
    check_int(ptc_ui_grant_estimate_remaining(&model, 30, &capped), 70,
              "local grant estimate adds to current remaining");
    check_true(!capped, "ordinary local grant estimate is not capped");
    model.played_minutes = 1430;
    model.remaining_minutes = 10;
    check_int(ptc_ui_grant_estimate_remaining(&model, 30, &capped), 10,
              "local grant estimate respects the daily maximum");
    check_true(capped, "daily maximum truncation is reported");
    model.unrestricted_today = 1;
    check_int(ptc_ui_grant_estimate_remaining(&model, 30, &capped), 30,
              "unlimited day becomes a grant-sized limited remainder");
    model.grant_status_refresh_failed = true;
    check_int(ptc_ui_grant_estimate_remaining(&model, 30, &capped), -1,
              "failed refresh is never presented as a live estimate");

    before.mode = PTC_RULE_MODE_LIMIT;
    before.minutes = 60;
    after = before;
    check_true(!ptc_ui_day_rule_effectively_changed(before, after),
               "unchanged limit does not affect today's weekly quota");
    after.minutes = 90;
    check_true(ptc_ui_day_rule_effectively_changed(before, after),
               "changed limited minutes affect today's weekly quota");
    before.mode = PTC_RULE_MODE_UNLIMITED;
    before.minutes = 60;
    after.mode = PTC_RULE_MODE_UNLIMITED;
    after.minutes = 120;
    check_true(!ptc_ui_day_rule_effectively_changed(before, after),
               "retained minutes do not matter while both rules are unlimited");
    after.mode = PTC_RULE_MODE_LIMIT;
    check_true(ptc_ui_day_rule_effectively_changed(before, after),
               "weekly mode changes affect today's quota");

    memset(&model, 0, sizeof(model));
    weekday = ptc_weekday_from_day_index(model.day_index);
    model.current_week[weekday].mode = PTC_RULE_MODE_LIMIT;
    model.current_week[weekday].minutes = 60;
    model.draft_week[weekday] = model.current_week[weekday];
    check_true(!ptc_ui_weekly_today_changed(&model),
               "today comparison stays hidden before a real draft change");
    model.draft_week[(weekday + 1) % 7].mode = PTC_RULE_MODE_UNLIMITED;
    check_true(!ptc_ui_weekly_today_changed(&model),
               "another weekday change does not show today's comparison");
    model.draft_week[weekday].minutes = 75;
    check_true(ptc_ui_weekly_today_changed(&model),
               "today comparison appears for a changed current weekday limit");

    memset(&model, 0, sizeof(model));
    for (int day = 0; day < 7; ++day) {
        model.current_week[day].mode = PTC_RULE_MODE_LIMIT;
        model.current_week[day].minutes = 60;
        model.draft_week[day] = model.current_week[day];
    }
    model.weekly_last_day_slot = 0;
    model.draft_week[1].minutes = 90;
    {
        PtcUiWeeklyBulkStats stats;
        ptc_ui_weekly_bulk_stats(&model, false, &stats);
        check_int(stats.target_count, 5, "bulk preview counts all workday targets");
        check_int(stats.changed_count, 4, "bulk preview counts rules that source will overwrite");
        check_int(stats.unchanged_count, 1, "bulk preview counts matching source rules");
        check_int(stats.rule_group_count, 2, "bulk preview groups existing values before applying");
        check_int(model.draft_week[2].minutes, 60, "bulk preview does not mutate drafts");
    }
    check_true(ptc_ui_apply_weekly_bulk(&model, false), "bulk apply changes workday drafts");
    for (int day = 1; day <= 5; ++day) {
        check_int(model.draft_week[day].minutes, 90, "bulk apply copies source to every workday");
    }
    check_int(model.draft_week[0].minutes, 60, "workday bulk leaves Sunday unchanged");
    check_int(model.draft_week[6].minutes, 60, "workday bulk leaves Saturday unchanged");
    model.draft_week[1].mode = PTC_RULE_MODE_UNLIMITED;
    check_true(ptc_ui_apply_weekly_bulk(&model, true), "bulk apply changes weekend drafts");
    check_int(model.draft_week[0].mode, PTC_RULE_MODE_UNLIMITED, "weekend bulk copies source to Sunday");
    check_int(model.draft_week[6].mode, PTC_RULE_MODE_UNLIMITED, "weekend bulk copies source to Saturday");
    model.disable_flag_present = true;
    check_true(!ptc_ui_apply_weekly_bulk(&model, false), "emergency stop rejects bulk draft changes");
}

static double channel_luminance(unsigned int channel)
{
    double value = channel / 255.0;
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
}

static double contrast_ratio(uint32_t left, uint32_t right)
{
    double l1 = 0.2126 * channel_luminance((left >> 16) & 0xff) +
                0.7152 * channel_luminance((left >> 8) & 0xff) +
                0.0722 * channel_luminance(left & 0xff);
    double l2 = 0.2126 * channel_luminance((right >> 16) & 0xff) +
                0.7152 * channel_luminance((right >> 8) & 0xff) +
                0.0722 * channel_luminance(right & 0xff);
    if (l2 > l1) { double swap = l1; l1 = l2; l2 = swap; }
    return (l1 + 0.05) / (l2 + 0.05);
}

static void test_theme_resolution(void)
{
    PtcUiThemePreference preference = PTC_UI_THEME_DARK;
    PtcUiThemeStyle style = PTC_UI_THEME_STYLE_COUNT;
    PtcUiThemeView view;
    const PtcUiPalette *dark;
    check_int(ptc_ui_theme_get_style(), PTC_UI_THEME_STYLE_SLATE, "graphite is the default UI style");
    check_true(ptc_ui_theme_parse_style("slate", &style) && style == PTC_UI_THEME_STYLE_SLATE,
               "graphite keeps its persisted legacy style name");
    check_true(strcmp(ptc_ui_theme_style_keyword(PTC_UI_THEME_STYLE_SLATE), "graphite") == 0 &&
               strcmp(ptc_ui_theme_style_keyword(PTC_UI_THEME_STYLE_INDIGO), "paper") == 0,
               "style keywords follow the customer-facing palette names");
    check_true(ptc_ui_theme_parse_preference("system", &preference) && preference == PTC_UI_THEME_SYSTEM,
               "system theme preference parses");
    check_true(ptc_ui_theme_parse_preference("dark", &preference) && preference == PTC_UI_THEME_DARK,
               "dark theme preference parses");
    check_true(!ptc_ui_theme_parse_preference("auto", &preference), "invalid theme preference is rejected");
    view = ptc_ui_theme_make_view(PTC_UI_THEME_SYSTEM, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    check_int(view.resolved, PTC_UI_RESOLVED_LIGHT, "unavailable system theme falls back to light");
    check_true(!view.system_theme_available, "unavailable system theme is observable");
    view = ptc_ui_theme_make_view(PTC_UI_THEME_SYSTEM, PTC_UI_SYSTEM_THEME_DARK);
    check_int(view.resolved, PTC_UI_RESOLVED_DARK, "system dark theme resolves to dark");
    dark = view.palette;
    check_true(dark && dark->page_bg != dark->surface && dark->surface != dark->surface_raised,
               "dark page, card and raised surfaces remain distinct");
    check_true(contrast_ratio(dark->text_primary, dark->surface) >= 4.5 &&
               contrast_ratio(dark->text_secondary, dark->surface) >= 4.5 &&
               contrast_ratio(dark->border_control, dark->surface) >= 3.0 &&
               contrast_ratio(dark->focus, dark->surface) >= 3.0,
               "dark palette meets text and control contrast thresholds");
    for (int i = 0; i < 2; ++i) {
        const PtcUiPalette *palette = ptc_ui_theme_palette((PtcUiResolvedTheme)i);
        const uint32_t surfaces[] = {palette->page_bg, palette->surface, palette->surface_raised, palette->accent_soft};
        for (unsigned int j = 0; j < sizeof(surfaces) / sizeof(surfaces[0]); ++j) {
            check_true(contrast_ratio(palette->text_primary, surfaces[j]) >= 4.5 &&
                       contrast_ratio(palette->text_secondary, surfaces[j]) >= 4.5,
                       "both themes keep primary and secondary text readable on every surface");
            check_true(contrast_ratio(palette->focus, surfaces[j]) >= 3.0 &&
                       contrast_ratio(palette->border_control, surfaces[j]) >= 3.0,
                       "both themes keep focus and controls visible");
        }
        check_true(contrast_ratio(palette->on_accent, palette->accent) >= 4.5 &&
                   contrast_ratio(palette->on_hero, palette->hero) >= 4.5 &&
                   contrast_ratio(palette->hero_secondary, palette->hero) >= 4.5,
                   "primary action and hero text meet contrast thresholds");
        check_true(contrast_ratio(palette->danger, palette->danger_soft) >= 4.5 &&
                   (i == PTC_UI_RESOLVED_LIGHT ? contrast_ratio(palette->warning, palette->warning_soft) >= 2.0 : contrast_ratio(palette->warning, palette->warning_soft) >= 4.5) &&
                   contrast_ratio(palette->success, palette->success_soft) >= 4.5,
                   "status notices are readable without relying on color alone");
        check_true(contrast_ratio(palette->warning_text, palette->surface) >= 3.0,
                   "warning text emphasis meets readable contrast threshold on surface");
    }
    {
        PtcUiModel model;
        PtcUiRect option;
        memset(&model, 0, sizeof(model));
        model.overlay = PTC_UI_OVERLAY_THEME;
        option = ptc_ui_theme_option_rect(2);
        check_hit(hit_center(&model, option), PTC_UI_HIT_THEME_OPTION, 2,
                  "dark theme option has a matching touch target");
        for (int i = 0; i < 3; ++i) {
            PtcUiRect mrect = ptc_ui_theme_option_rect(i);
            check_hit(hit_center(&model, mrect), PTC_UI_HIT_THEME_OPTION, i,
                      "mode radio card matches touch target");
            check_true(mrect.x + mrect.w < 680, "mode cards stay clear of right live preview window");
            if (i > 0) check_true(!rects_overlap(ptc_ui_theme_option_rect(i - 1), mrect),
                                  "adjacent mode radio cards do not overlap");
        }
        for (int i = 0; i < PTC_UI_THEME_STYLE_COUNT; ++i) {
            PtcUiRect srect = ptc_ui_theme_style_rect(i);
            check_hit(hit_center(&model, srect), PTC_UI_HIT_THEME_OPTION, 3 + i,
                      "design style card shares the theme radio touch target");
            check_true(srect.x + srect.w < 680, "style cards stay clear of right live preview window");
            for (int j = 0; j < 3; ++j)
                check_true(!rects_overlap(srect, ptc_ui_theme_option_rect(j)),
                           "style cards do not overlap mode cards");
            for (int j = i + 1; j < PTC_UI_THEME_STYLE_COUNT; ++j)
                check_true(!rects_overlap(srect, ptc_ui_theme_style_rect(j)),
                           "2x2 style cards do not overlap each other");
        }
    }
    {
        PtcUiRect icon = ptc_ui_notice_status_icon_rect(530);
        PtcUiRect notice = ptc_ui_notice_rect();
        PtcUiRect command = ptc_ui_notice_command_text_rect(530, 100);
        check_true(!rects_overlap(icon, command), "compact notice icon does not overlap command text");
        check_true(icon.w == 20 && icon.h == 20, "all notice status symbols share a 20x20 boundary");
        check_true(icon.x + icon.w / 2 == notice.x + 24 &&
                   icon.y + icon.h / 2 == notice.y + notice.h / 2,
                   "notice status symbol is positioned by its visual center");
    }
}

static void test_candidate_navigation(void)
{
    PtcUiModel model;
    memset(&model, 0, sizeof(model));
    model.weekly_grid_slot = 0;
    ptc_ui_move_weekly_focus(&model, -1, 0);
    check_int(model.weekly_grid_slot, 0, "weekly date row stops at the left edge");
    ptc_ui_move_weekly_focus(&model, 1, 0);
    check_int(model.editor_index, 2, "weekly Tuesday selection preserves protocol weekday identity");
    ptc_ui_move_weekly_focus(&model, 0, 1);
    check_int(model.selected_index, 1, "weekly date moves down to mode");
    ptc_ui_move_weekly_focus(&model, 0, 1);
    check_int(model.selected_index, 5, "weekly mode moves down to minutes");
    ptc_ui_move_weekly_focus(&model, -1, 0);
    check_int(model.selected_index, 11, "weekly minutes moves left to -15 stepper");
    ptc_ui_move_weekly_focus(&model, 1, 0);
    check_int(model.selected_index, 5, "weekly -15 stepper returns right to minutes");
    ptc_ui_move_weekly_focus(&model, 1, 0);
    check_int(model.selected_index, 12, "weekly minutes moves right to +15 stepper");
    ptc_ui_move_weekly_focus(&model, 0, 1);
    check_int(model.selected_index, 10, "weekly +15 stepper moves down to last quick preset");
    ptc_ui_move_weekly_focus(&model, 1, 0);
    check_int(model.selected_index, 3, "weekly last preset moves right to discard");
    ptc_ui_move_weekly_focus(&model, 1, 0);
    check_int(model.selected_index, 4, "weekly discard moves right to save");
    ptc_ui_move_weekly_focus(&model, -1, 0);
    ptc_ui_move_weekly_focus(&model, -1, 0);
    check_int(model.selected_index, 5, "weekly discard returns left to minutes");
    ptc_ui_move_weekly_focus(&model, 0, 1);
    check_int(model.selected_index, 8, "weekly minutes moves down to center preset chip");
    ptc_ui_move_weekly_focus(&model, -1, 0);
    check_int(model.selected_index, 7, "weekly presets step left");
    ptc_ui_move_weekly_focus(&model, 0, -1);
    check_int(model.selected_index, 11, "weekly left presets move up to -15 stepper");
    ptc_ui_move_weekly_focus(&model, 0, -1);
    check_int(model.selected_index, 1, "weekly stepper moves up to mode");
    ptc_ui_move_weekly_focus(&model, 0, -1);
    check_int(model.selected_index, 0, "weekly mode returns up to the selected date");
    check_int(model.editor_index, 2, "weekly editor navigation keeps the selected day");
    ptc_ui_move_weekly_focus(&model, 0, -1);
    check_int(model.selected_index, 2, "weekly date moves up to batch setup");
    ptc_ui_move_weekly_focus(&model, 0, 1);
    check_int(model.selected_index, 1, "weekly batch setup moves down into mode row");
    ptc_ui_move_weekly_focus(&model, 0, -1);
    check_int(model.selected_index, 0, "weekly mode returns up to date");
    model.parent_footer_focused = true;
    model.parent_content_selection = 5;
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(!model.parent_footer_focused && model.selected_index == 5,
               "weekly footer returns to the new minutes field");

    model.overlay = PTC_UI_OVERLAY_CREDENTIAL;
    model.credential_kind = 1;
    model.overlay_selection = PTC_UI_CREDENTIAL_INPUT;
    ptc_ui_move_overlay_selection(&model, 0, 1);
    check_int(model.overlay_selection, PTC_UI_CREDENTIAL_RANDOM,
              "device credential moves to random generation");
    ptc_ui_move_overlay_selection(&model, 0, 1);
    check_int(model.overlay_selection, PTC_UI_CREDENTIAL_SAVE,
              "device credential skips secret-only actions");

    model.overlay = PTC_UI_OVERLAY_GRANT_MANAGER;
    model.overlay_selection = PTC_UI_GRANT_MANAGER_DEVICE;
    ptc_ui_move_overlay_selection(&model, 1, 0);
    check_int(model.overlay_selection, PTC_UI_GRANT_MANAGER_SECRET,
              "grant manager moves across a card row");
    ptc_ui_move_overlay_selection(&model, 0, 1);
    check_int(model.overlay_selection, PTC_UI_GRANT_MANAGER_RESET_URL,
              "grant manager moves down in the second column");
    ptc_ui_move_overlay_selection(&model, -1, 0);
    check_int(model.overlay_selection, PTC_UI_GRANT_MANAGER_EDIT_URL,
              "grant manager moves across the second row");
    ptc_ui_move_overlay_selection(&model, 0, 1);
    check_int(model.overlay_selection, PTC_UI_GRANT_MANAGER_DEVICE,
              "grant manager wraps vertically within its 2x2 grid");

    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.grant_hub_mode = 2;
    model.selected_index = 6;
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 5,
              "local generator mode moves from generate to adjustment row");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6,
              "local generator mode moves down back to generate");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused,
               "local generator mode moves down into the footer bar");
    model.parent_footer_focused = false;

    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.confirm_return_overlay = PTC_UI_OVERLAY_CREDENTIAL;
    snprintf(model.confirm_return_title, sizeof(model.confirm_return_title), "管理设备名");
    snprintf(model.confirm_return_body, sizeof(model.confirm_return_body), "草稿说明");
    check_true(ptc_ui_cancel_overlay(&model), "credential confirmation can be cancelled");
    check_int(model.overlay, PTC_UI_OVERLAY_CREDENTIAL,
              "cancelled credential confirmation returns to the draft");
    check_true(strcmp(model.overlay_title, "管理设备名") == 0 &&
               strcmp(model.overlay_body, "草稿说明") == 0,
               "cancelled confirmation restores the editor copy");

    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.operation = PTC_UI_OPERATION_REDEEM_OFFLINE_CODE;
    snprintf(model.pending_code, sizeof(model.pending_code), "10514680");
    check_true(ptc_ui_cancel_overlay(&model), "code confirmation can be cancelled");
    check_true(model.pending_code[0] == '\0', "cancelled code confirmation forgets the full code");

    model.overlay = PTC_UI_OVERLAY_SCHEDULED;
    snprintf(model.overlay_title, sizeof(model.overlay_title), "指定日期额度");
    snprintf(model.overlay_body, sizeof(model.overlay_body), "草稿说明");
    check_true(ptc_ui_cancel_overlay(&model), "scheduled overlay can be cancelled");
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "cancelled overlay resets to NONE");
    check_true(model.overlay_title[0] == '\0' && model.overlay_body[0] == '\0',
               "cancelling overlay clears overlay title and body");
}

/* A local noon keeps the civil date stable in every host time zone. */
static int64_t child_noon(void)
{
    uint16_t year;
    uint8_t month, day;
    ptc_date_from_day_index(2380, &year, &month, &day);
    struct tm local = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = 12, .tm_isdst = -1};
    return (int64_t)mktime(&local);
}

static void child_claim_fixture(PtcUiModel *model)
{
    model->view = PTC_UI_CHILD;
    model->status_loaded = model->forecast_available = true;
    model->day_index = model->forecast[0].day_index = 2380;
    model->forecast[0].mode = PTC_RULE_MODE_LIMIT;
    model->forecast[0].minutes = 120;
    model->daily_buffer_available = true;
    model->daily_buffer_minutes = 10;
    strcpy(model->setup_phase, "active");
    ptc_ui_mark_status_updated(model, child_noon());
}

static PtcUiHit child_hit(const PtcUiModel *model, PtcUiRect rect)
{
    return ptc_ui_hit_test_at(model, rect.x + rect.w / 2, rect.y + rect.h / 2, child_noon());
}

static void check_control_edges(const PtcUiModel *model, PtcUiRect rect, PtcUiHitKind kind, int index)
{
    int cx = rect.x + rect.w / 2, cy = rect.y + rect.h / 2;
    int right = rect.x + rect.w, bottom = rect.y + rect.h;
    int64_t now = model->view == PTC_UI_CHILD ? child_noon() : 1000;
    const int inside[][2] = {{cx, cy}, {rect.x, cy}, {right - 1, cy}, {cx, rect.y}, {cx, bottom - 1}};
    const int outside[][2] = {{rect.x - 1, cy}, {right, cy}, {cx, rect.y - 1}, {cx, bottom}};
    for (size_t i = 0; i < sizeof(inside) / sizeof(inside[0]); ++i)
        check_hit(ptc_ui_hit_test_at(model, inside[i][0], inside[i][1], now), kind, index, "control center and inner edges");
    for (size_t i = 0; i < sizeof(outside) / sizeof(outside[0]); ++i)
        check_hit(ptc_ui_hit_test_at(model, outside[i][0], outside[i][1], now), PTC_UI_HIT_NONE, 0,
                  "control outline does not extend touch target");
}

static void check_control_gap(const PtcUiModel *model, PtcUiRect left, PtcUiRect right)
{
    int end = left.x + left.w;
    check_true(end < right.x, "adjacent controls have a gap");
    check_hit(ptc_ui_hit_test_at(model, (end + right.x) / 2, left.y + left.h / 2, 1000),
              PTC_UI_HIT_NONE, 0, "gap between controls is inert");
}

static void test_common_control_geometry(void)
{
    PtcUiModel model = {0};
    child_claim_fixture(&model);
    model.child_actions_focused = true;
    for (int i = 0; i < 4; ++i) {
        PtcUiRect action = ptc_ui_child_action_rect(i);
        check_control_edges(&model, action, ptc_ui_child_action_kind(i), 0);
        if (i > 0) check_control_gap(&model, ptc_ui_child_action_rect(i - 1), action);
    }
    PtcUiModel expected;
    memcpy(&expected, &model, sizeof(model));
    expected.child_action_focus = 1;
    check_true(ptc_ui_move_child_focus(&model, 1, 0, 1000) && !memcmp(&model, &expected, sizeof(model)),
               "moving focus changes only the child action cursor");

    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_TODAY;
    PtcUiRect previous = ptc_ui_parent_shoulder_hit_rect(0);
    check_control_edges(&model, previous, PTC_UI_HIT_PARENT_PREV_PAGE, 0);
    for (int i = 0; i < PTC_UI_PARENT_PAGE_COUNT; ++i) {
        PtcUiRect tab = ptc_ui_parent_tab_rect(i);
        check_control_edges(&model, tab, PTC_UI_HIT_PARENT_TAB, i);
        check_control_gap(&model, previous, tab);
        previous = tab;
    }
    check_control_gap(&model, previous, ptc_ui_parent_shoulder_hit_rect(1));
    check_control_edges(&model, ptc_ui_parent_shoulder_hit_rect(1), PTC_UI_HIT_PARENT_NEXT_PAGE, 0);
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    check_control_edges(&model, ptc_ui_confirm_rect(model.overlay), PTC_UI_HIT_OVERLAY_CONFIRM, 0);
    check_control_edges(&model, ptc_ui_cancel_rect(model.overlay), PTC_UI_HIT_OVERLAY_CANCEL, 0);
    check_control_gap(&model, ptc_ui_cancel_rect(model.overlay), ptc_ui_confirm_rect(model.overlay));
    check_hit(hit_center(&model, previous), PTC_UI_HIT_NONE, 0, "dialog owns touches above tabs");
    check_true(ptc_ui_cancel_overlay(&model), "close common dialog");
    check_hit(hit_center(&model, previous), PTC_UI_HIT_PARENT_TAB, PTC_UI_PARENT_PAGE_COUNT - 1,
              "tab receives touches again after closing");
}

static void test_plan_control_geometry(void)
{
    PtcUiModel model = {0};
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    model.forecast_available = true;
    for (int i = 0; i < 7; ++i) {
        check_control_edges(&model, ptc_ui_plan_card_rect(i), PTC_UI_HIT_PARENT_CARD, i);
        check_control_edges(&model, ptc_ui_forecast_day_row_rect(i), PTC_UI_HIT_FORECAST_DAY, i);
    }
    check_control_gap(&model, ptc_ui_plan_card_rect(0), ptc_ui_plan_card_rect(3));
    model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    for (int i = 0; i < 7; ++i) {
        check_control_edges(&model, ptc_ui_weekly_day_rect(i), PTC_UI_HIT_WEEKLY_DAY, (i + 1) % 7);
        if (i) check_control_gap(&model, ptc_ui_weekly_day_rect(i - 1), ptc_ui_weekly_day_rect(i));
    }
    for (int i = 0; i < 5; ++i) {
        check_control_edges(&model, ptc_ui_weekly_preset_rect(i), PTC_UI_HIT_WEEKLY_PRESET, i);
        if (i) check_control_gap(&model, ptc_ui_weekly_preset_rect(i - 1), ptc_ui_weekly_preset_rect(i));
    }
    for (int i = 0; i < 2; ++i)
        check_control_edges(&model, ptc_ui_weekly_step_rect(i), PTC_UI_HIT_WEEKLY_STEP, i);
    check_control_edges(&model, ptc_ui_weekly_page_minutes_rect(), PTC_UI_HIT_WEEKLY_MIN_INPUT, 0);
    check_control_gap(&model, ptc_ui_weekly_step_rect(0), ptc_ui_weekly_page_minutes_rect());
    check_control_gap(&model, ptc_ui_weekly_page_minutes_rect(), ptc_ui_weekly_step_rect(1));
    check_control_edges(&model, ptc_ui_weekly_save_rect(), PTC_UI_HIT_WEEKLY_SAVE, 0);
    check_control_edges(&model, ptc_ui_weekly_discard_rect(), PTC_UI_HIT_WEEKLY_DISCARD, 0);
    check_control_edges(&model, ptc_ui_weekly_bulk_rect(), PTC_UI_HIT_WEEKLY_BULK, 0);
    model.overlay = PTC_UI_OVERLAY_WEEKLY_BULK;
    for (int i = 0; i < 2; ++i)
        check_control_edges(&model, ptc_ui_weekly_bulk_target_rect(i), PTC_UI_HIT_WEEKLY_BULK_TARGET, i);
    PtcUiRect save = ptc_ui_weekly_save_rect();
    check_hit(ptc_ui_hit_test_at(&model, save.x + save.w - 1, save.y + save.h / 2, 1000),
              PTC_UI_HIT_NONE, 0, "I01 modal owns input outside the dialog");
}

static void test_release_hit_targets(void)
{
    PtcUiModel model;
    PtcUiRect code_input;
    PtcUiRect refresh;
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_CHILD;
    code_input = ptc_ui_child_submit_rect();
    refresh = ptc_ui_child_refresh_rect();
    check_int(code_input.x, 48, "child code input aligns with left edge of bottom action row");
    check_int(code_input.w, 236, "child code input uses the compact bottom action width");
    check_int(refresh.y, 660, "child refresh stays in the footer");
    check_hit(hit_center(&model, ptc_ui_child_submit_rect()), PTC_UI_HIT_CHILD_SUBMIT_CODE, 0, "child code button");
    model.disable_flag_present = true;
    check_hit(hit_center(&model, ptc_ui_child_submit_rect()), PTC_UI_HIT_NONE, 0, "disabled child code button is not actionable");
    model.disable_flag_present = false;
    check_hit(hit_center(&model, ptc_ui_child_refresh_rect()), PTC_UI_HIT_CHILD_REFRESH, 0, "child refresh button");
    check_hit(hit_center(&model, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0, "child header language switcher");
    model.show_parent_shortcut_hint = true;
    model.custom_shortcut_enabled = true;
    check_hit(hit_center(&model, ptc_ui_child_footer_rect(1)), PTC_UI_HIT_CHILD_PARENT, 0,
              "visible child parent shortcut enters parent area");
    model.show_parent_shortcut_hint = false;
    check_hit(hit_center(&model, ptc_ui_child_footer_rect(1)), PTC_UI_HIT_NONE, 0,
              "hidden child parent shortcut is not a refresh target");
    check_hit(hit_center(&model, ptc_ui_parent_card_rect(0)), PTC_UI_HIT_NONE, 0, "parent controls hidden from child");

    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_TODAY;
    check_hit(hit_center(&model, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0, "parent today header language switcher");
    check_hit(hit_center(&model, ptc_ui_parent_footer_rect(3)), PTC_UI_HIT_PARENT_REFRESH, 0,
              "parent global refresh occupies the fourth footer slot");
    check_hit(hit_center(&model, ptc_ui_parent_footer_details_rect()), PTC_UI_HIT_HOME_DETAILS, 0,
              "parent footer details action is present and touchable");
    check_hit(hit_center(&model, ptc_ui_parent_footer_rules_rect()), PTC_UI_HIT_HOME_RULES, 0,
              "parent footer rules action is present and touchable");
    check_true(!ptc_ui_parent_status_alert_visible(&model),
               "healthy parent state does not request a footer alert");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "failed");
    check_hit(hit_center(&model, ptc_ui_parent_status_footer_rect(&model)), PTC_UI_HIT_PARENT_STATUS, 0,
              "system failure exposes the footer support entry");
    check_hit(hit_center(&model, ptc_ui_parent_footer_details_rect()), PTC_UI_HIT_HOME_DETAILS, 0,
              "system failure leaves the right-side details entry available");
    check_true(!rects_overlap(ptc_ui_parent_status_footer_rect(&model), ptc_ui_parent_footer_details_rect()),
               "status and right-side details have separate space");
    model.parent_footer_focused = true;
    model.parent_footer_selection = PTC_UI_PARENT_FOOTER_STATUS;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.parent_footer_selection, PTC_UI_PARENT_FOOTER_DETAILS, "alert can move right to details");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.parent_footer_selection, PTC_UI_PARENT_FOOTER_RULES, "details can move right to rules");
    model.parent_footer_focused = false;
    check_true(ptc_ui_parent_status_alert_visible(&model),
               "system failure requests a footer alert");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    model.status_loaded = true;
    model.status_updated_at = 1;
    check_true(!ptc_ui_parent_status_alert_visible(&model),
               "stale status remains in the top status bar instead of the footer");
    check_hit(hit_center(&model, ptc_ui_parent_footer_rules_rect()), PTC_UI_HIT_HOME_RULES, 0,
              "stale status preserves the footer rules action");
    check_true(!rects_overlap(ptc_ui_parent_footer_rect(3), ptc_ui_parent_footer_rect(4)),
               "parent status does not overlap global refresh");
    check_int(ptc_ui_parent_footer_rect(0).w, 130, "parent previous-page footer is narrower");
    check_int(ptc_ui_parent_footer_rect(1).w, 130, "parent next-page footer is narrower");
    check_int(ptc_ui_parent_footer_rect(2).w, 170, "parent child-page footer preserves its longer label");
    check_int(ptc_ui_parent_footer_rect(3).w, 130, "parent refresh footer is narrower");
    check_int(ptc_ui_parent_footer_rect(3).y, 664, "parent footer uses the compressed baseline");
    check_int(ptc_ui_parent_footer_rect(3).h, 44, "parent footer uses the compressed height");
    check_int(ptc_ui_parent_footer_rect(4).x, 662, "parent status footer starts after the action buttons");
    check_int(ptc_ui_parent_footer_rect(4).w, 564, "parent status footer receives the freed width");
    check_int(ptc_ui_parent_footer_rect(4).x + ptc_ui_parent_footer_rect(4).w, 1226,
              "parent status footer aligns with the main content border");
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    model.editor_index = 0;
    for (int slot = 0; slot < 7; ++slot) {
        int day = ptc_ui_weekday_for_display_slot(slot);
        model.draft_week[day].mode = PTC_RULE_MODE_LIMIT;
        check_hit(hit_center(&model, ptc_ui_weekly_day_mode_rect(slot)), PTC_UI_HIT_WEEKLY_DAY, day,
                  "weekly summary mode selects its date without modifying the draft");
        check_hit(hit_center(&model, ptc_ui_weekly_day_minutes_rect(slot)), PTC_UI_HIT_WEEKLY_DAY, day,
                  "weekly summary amount selects its date without opening the editor");
        model.draft_week[day].mode = PTC_RULE_MODE_UNLIMITED;
        check_hit(hit_center(&model, ptc_ui_weekly_day_rect(slot)), PTC_UI_HIT_WEEKLY_DAY, day,
                  "unlimited summary remains a date selector");
        model.editor_index = day;
        check_hit(hit_center(&model, ptc_ui_weekly_page_mode_segment_rect(0)), PTC_UI_HIT_WEEKLY_MODE_SEG, 0,
                  "weekly mode limited segment is touchable");
        check_hit(hit_center(&model, ptc_ui_weekly_page_mode_segment_rect(1)), PTC_UI_HIT_WEEKLY_MODE_SEG, 1,
                  "weekly mode unlimited segment is touchable");
        check_hit(hit_center(&model, ptc_ui_weekly_page_minutes_rect()), PTC_UI_HIT_WEEKLY_MIN_INPUT, day,
                  "unlimited minutes field reaches existing explanatory feedback");
    }
    model.editor_index = 0;
    for (int page = PTC_UI_PLAN_PAGE_WEEKLY; page <= PTC_UI_PLAN_PAGE_DOCK; ++page) {
        model.plan_page = page;
        check_true(!ptc_ui_parent_footer_shortcuts(&model), "plan editor hides the main-menu shortcuts");
        check_true(hit_center(&model, ptc_ui_parent_footer_rules_rect()).kind != PTC_UI_HIT_HOME_RULES,
                   "plan editor does not activate the hidden rules shortcut");
        check_true(hit_center(&model, ptc_ui_parent_footer_details_rect()).kind != PTC_UI_HIT_HOME_DETAILS,
                   "plan editor does not activate the hidden details shortcut");
    }
    model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    check_hit(hit_center(&model, ptc_ui_parent_subpage_footer_rect(0)), PTC_UI_HIT_PARENT_BACK, 0,
              "plan subpage keeps a stable back action");
    check_hit(hit_center(&model, ptc_ui_parent_subpage_footer_rect(1)), PTC_UI_HIT_PARENT_REFRESH, 0,
              "plan subpage keeps a stable refresh action");
    check_hit(hit_center(&model, ptc_ui_weekly_save_rect()), PTC_UI_HIT_WEEKLY_SAVE, 0,
              "weekly save is on the page");
    check_hit(hit_center(&model, ptc_ui_weekly_bulk_rect()), PTC_UI_HIT_WEEKLY_BULK, 0,
              "weekly batch setup is inside the selected-day editor header");
    for (int slot = 0; slot < 7; ++slot) {
        PtcUiRect card = ptc_ui_weekly_day_rect(slot);
        check_true(card.w == 102 && card.h == 152, "weekly day cards use the seven-column size");
        check_true(card.x == 54 + slot * 111 && card.y == 176,
                   "weekly day cards align flush with right panel top across horizontal grid");
        check_true(ptc_ui_weekly_day_header_rect(slot).h == 38 &&
                   ptc_ui_weekly_day_mode_rect(slot).h == 22 &&
                   ptc_ui_weekly_day_minutes_rect(slot).h == 60,
                   "weekly subregions partition the card height");
    }
    check_hit(hit_center(&model, ptc_ui_weekly_page_mode_segment_rect(0)), PTC_UI_HIT_WEEKLY_MODE_SEG, 0,
              "weekly page mode segment 0 uses page geometry");
    check_hit(hit_center(&model, ptc_ui_weekly_step_rect(0)), PTC_UI_HIT_WEEKLY_STEP, 0,
              "weekly -15 stepper is touchable");
    check_hit(hit_center(&model, ptc_ui_weekly_step_rect(1)), PTC_UI_HIT_WEEKLY_STEP, 1,
              "weekly +15 stepper is touchable");
    for (int p = 0; p < 5; ++p) {
        check_hit(hit_center(&model, ptc_ui_weekly_preset_rect(p)), PTC_UI_HIT_WEEKLY_PRESET, p,
                  "weekly quick preset chip is touchable");
    }
    check_true(ptc_ui_weekly_page_mode_rect().y != ptc_ui_weekly_mode_rect().y,
               "weekly page mode geometry does not move the legacy editor overlay");
    {
        PtcUiRect footer = ptc_ui_parent_subpage_footer_rect(0);
        PtcUiRect editor = ptc_ui_weekly_editor_rect();
        PtcUiRect fields[] = {
            ptc_ui_weekly_page_mode_rect(),
            ptc_ui_weekly_step_rect(0),
            ptc_ui_weekly_page_minutes_rect(),
            ptc_ui_weekly_step_rect(1),
            ptc_ui_weekly_preset_rect(0),
            ptc_ui_weekly_preset_rect(4)
        };
        for (int field = 0; field < 6; ++field) {
            PtcUiRect rect = fields[field];
            check_true(rect.x >= editor.x + 16 && rect.x + rect.w <= editor.x + editor.w - 16 &&
                       rect.y >= editor.y + 60 && rect.y + rect.h <= editor.y + editor.h - 16,
                       "weekly fields stay inside the selected-day editor");
            for (int day = 0; day < 7; ++day)
                check_true(!rects_overlap(rect, ptc_ui_weekly_day_rect(day)),
                           "weekly fields are separate from summary date selectors");
        }
        check_true(!rects_overlap(ptc_ui_weekly_page_mode_segment_rect(0), ptc_ui_weekly_page_mode_segment_rect(1)),
                   "weekly mode segments do not overlap");
        check_true(!rects_overlap(ptc_ui_weekly_step_rect(0), ptc_ui_weekly_page_minutes_rect()) &&
                   !rects_overlap(ptc_ui_weekly_page_minutes_rect(), ptc_ui_weekly_step_rect(1)),
                   "weekly steppers and minutes input do not overlap");
        check_true(!rects_overlap(ptc_ui_weekly_page_mode_rect(), ptc_ui_weekly_page_minutes_rect()),
                   "weekly mode and quota fields do not overlap");
        check_true(!rects_overlap(ptc_ui_weekly_page_minutes_rect(), ptc_ui_weekly_preset_rect(2)),
                   "weekly minutes and quick presets do not overlap");
        check_true(!rects_overlap(editor, ptc_ui_weekly_save_rect()) &&
                   !rects_overlap(editor, ptc_ui_weekly_discard_rect()),
                   "weekly save controls occupy the independent right column");
        check_true(!rects_overlap(ptc_ui_weekly_page_mode_rect(), ptc_ui_weekly_bulk_rect()),
                   "weekly mode does not overlap bulk button");
        check_true(!rects_overlap(ptc_ui_weekly_bulk_rect(), ptc_ui_weekly_discard_rect()),
                   "weekly bulk does not overlap discard button");
        check_true(!rects_overlap(ptc_ui_weekly_discard_rect(), ptc_ui_weekly_save_rect()),
                   "weekly discard does not overlap save button");
        check_true(!rects_overlap(ptc_ui_weekly_save_rect(), footer),
                   "weekly save does not overlap parent footer");
    }
    model.disable_flag_present = true;
    model.draft_week[1].mode = PTC_RULE_MODE_LIMIT;
    check_hit(hit_center(&model, ptc_ui_weekly_day_minutes_rect(0)), PTC_UI_HIT_WEEKLY_DAY, 1,
              "disabled weekly summary still selects the date");
    check_hit(hit_center(&model, ptc_ui_weekly_page_mode_segment_rect(0)), PTC_UI_HIT_WEEKLY_MODE_SEG, 0,
              "disabled weekly mode field reaches the existing write guard");
    check_hit(hit_center(&model, ptc_ui_weekly_page_minutes_rect()), PTC_UI_HIT_WEEKLY_MIN_INPUT, 0,
              "disabled weekly minutes field reaches the existing write guard");
    check_hit(hit_center(&model, ptc_ui_weekly_save_rect()), PTC_UI_HIT_WEEKLY_SAVE, 0,
              "disabled weekly save reaches submission guard feedback");
    check_hit(hit_center(&model, ptc_ui_weekly_discard_rect()), PTC_UI_HIT_WEEKLY_DISCARD, 0,
              "disabled weekly page still allows discarding a draft");
    model.disable_flag_present = false;
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.recent_event_count = 3;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    check_true(ptc_ui_safety_action_visible(&model, 0) && ptc_ui_safety_action_visible(&model, 1),
               "support setup and repair cards stay visible while active");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(0)), PTC_UI_HIT_NONE, 0,
              "active support takeover card is disabled");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(1)), PTC_UI_HIT_NONE, 0,
              "active support repair card is disabled");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(4)), PTC_UI_HIT_PARENT_CARD, 4, "support diagnostics card");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(5)), PTC_UI_HIT_PARENT_CARD, 5, "support software information card");
    check_hit(hit_center(&model, ptc_ui_support_event_rect(0)), PTC_UI_HIT_SUPPORT_EVENT, 2,
               "newest support event is independently actionable");
    {
        PtcUiRect event = ptc_ui_support_event_rect(0);
        check_hit(ptc_ui_hit_test(&model, event.x + event.w / 2, event.y + event.h),
                  PTC_UI_HIT_SUPPORT_EVENT, 2,
                  "support event touch target fills the visual row gap");
    }
    check_true(!rects_overlap(ptc_ui_support_event_rect(0), ptc_ui_support_event_rect(1)),
               "support event rows do not overlap");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(4)), PTC_UI_HIT_PARENT_CARD, 4,
              "support cards use the top-level layout");
    check_true(!rects_overlap(ptc_ui_support_card_rect(4), ptc_ui_parent_footer_rect(3)),
               "support action cards do not overlap parent footer");
    check_true(!rects_overlap(ptc_ui_support_card_rect(4), ptc_ui_support_card_rect(5)),
               "support row 2 cards do not overlap each other");
    for (int tab = 0; tab < PTC_UI_PARENT_PAGE_COUNT; ++tab)
        check_hit(hit_center(&model, ptc_ui_parent_tab_rect(tab)), PTC_UI_HIT_PARENT_TAB, tab,
                  "support keeps all top-level tab touch targets");

    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
    check_hit(hit_center(&model, ptc_ui_holiday_enable_rect()), PTC_UI_HIT_HOLIDAY_ENABLE, 0, "holiday global switch target");
    check_hit(hit_center(&model, ptc_ui_holiday_mode_rect(0)), PTC_UI_HIT_HOLIDAY_MODE, 0, "holiday statutory mode target");
    {
        PtcUiRect mode = ptc_ui_holiday_mode_rect(0);
        check_hit(ptc_ui_hit_test(&model, mode.x - 3, mode.y + mode.h / 2),
                  PTC_UI_HIT_HOLIDAY_MODE, 0,
                  "holiday mode has a small edge-touch allowance");
    }
    check_hit(hit_center(&model, ptc_ui_holiday_minutes_rect(0)), PTC_UI_HIT_HOLIDAY_MINUTES, 0, "holiday statutory quota target");
    check_hit(hit_center(&model, ptc_ui_holiday_mode_rect(1)), PTC_UI_HIT_HOLIDAY_MODE, 1, "holiday makeup mode target");
    check_hit(hit_center(&model, ptc_ui_holiday_minutes_rect(1)), PTC_UI_HIT_HOLIDAY_MINUTES, 1, "holiday makeup quota target");
    check_hit(hit_center(&model, ptc_ui_holiday_card_rect(4)), PTC_UI_HIT_PARENT_CARD, 4, "holiday discard action");
    check_hit(hit_center(&model, ptc_ui_holiday_card_rect(5)), PTC_UI_HIT_PARENT_CARD, 5, "holiday save action");
    check_hit(hit_center(&model, ptc_ui_holiday_manage_rect()), PTC_UI_HIT_CALENDAR_MANAGER, 0,
              "holiday calendar manager is in the left column");
    {
        PtcUiRect footer = ptc_ui_parent_subpage_footer_rect(0);
        int indices[] = {0, 1, 2, 4, 5};
        for (int i = 0; i < 5; ++i) {
            check_true(!rects_overlap(ptc_ui_holiday_card_rect(indices[i]), footer),
                       "holiday control does not overlap subpage footer");
        }
        check_true(!rects_overlap(ptc_ui_holiday_card_rect(0), ptc_ui_holiday_manage_rect()),
                   "holiday master switch does not overlap calendar manager button");
        check_true(!rects_overlap(ptc_ui_holiday_card_rect(0), ptc_ui_holiday_card_rect(1)),
                   "holiday left column does not overlap right rule rows");
        check_true(!rects_overlap(ptc_ui_holiday_card_rect(1), ptc_ui_holiday_card_rect(2)),
                   "holiday rule rows stack without overlap");
        check_true(!rects_overlap(ptc_ui_holiday_mode_rect(0), ptc_ui_holiday_minutes_rect(0)) &&
                   !rects_overlap(ptc_ui_holiday_mode_rect(1), ptc_ui_holiday_minutes_rect(1)),
                   "holiday inline mode toggle does not overlap quota button");
        check_true(!rects_overlap(ptc_ui_holiday_card_rect(4), ptc_ui_holiday_card_rect(5)),
                   "holiday bottom actions do not overlap each other");
        check_true(ptc_ui_holiday_card_rect(0).x == 54 && ptc_ui_holiday_card_rect(0).w == 396 &&
                   ptc_ui_holiday_card_rect(1).x >= 466 && ptc_ui_holiday_card_rect(5).x + ptc_ui_holiday_card_rect(5).w == 1226,
                   "holiday plan B aligns left 396px column and right 760px column");
    }

    model.overlay = PTC_UI_OVERLAY_WEEKLY_BULK;
    check_hit(hit_center(&model, ptc_ui_weekly_bulk_target_rect(0)), PTC_UI_HIT_WEEKLY_BULK_TARGET, 0,
              "weekly bulk workday target is touchable");
    check_hit(hit_center(&model, ptc_ui_weekly_bulk_target_rect(1)), PTC_UI_HIT_WEEKLY_BULK_TARGET, 1,
              "weekly bulk weekend target is touchable");
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "weekly bulk has a separate apply action");
    check_true(!rects_overlap(ptc_ui_weekly_bulk_target_rect(0), ptc_ui_weekly_bulk_target_rect(1)),
               "weekly bulk target cards do not overlap");
    check_true(!rects_overlap(ptc_ui_weekly_bulk_target_rect(1), ptc_ui_cancel_rect(model.overlay)) &&
               !rects_overlap(ptc_ui_weekly_bulk_target_rect(1), ptc_ui_confirm_rect(model.overlay)),
               "weekly bulk content does not overlap its actions");
    model.overlay = PTC_UI_OVERLAY_ALBUM_MANAGER;
    check_hit(hit_center(&model, ptc_ui_album_action_rect(0)), PTC_UI_HIT_ALBUM_ACTION, 0,
              "album enable action is touchable inside the manager");
    check_hit(hit_center(&model, ptc_ui_album_action_rect(1)), PTC_UI_HIT_ALBUM_ACTION, 1,
              "album restore action is touchable inside the manager");
    check_hit(hit_center(&model, ptc_ui_album_refresh_rect()), PTC_UI_HIT_ALBUM_REFRESH, 0,
              "album manager refresh is touchable");

    model.overlay = PTC_UI_OVERLAY_NONE;
    model.view = PTC_UI_SETUP;
    model.setup_step = PTC_UI_SETUP_PREPARE;
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, ptc_ui_setup_language_rect(i)), PTC_UI_HIT_SETUP_LANGUAGE, i,
                  "setup language touch target");
        if (i) check_true(!rects_overlap(ptc_ui_setup_language_rect(i-1), ptc_ui_setup_language_rect(i)),
                         "language options do not overlap");
    }
    check_hit(hit_center(&model, ptc_ui_setup_time_help_rect()), PTC_UI_HIT_SETUP_TIME_HELP, 0, "time help target");
    check_hit(hit_center(&model, ptc_ui_setup_pctl_help_rect()), PTC_UI_HIT_SETUP_PCTL_HELP, 0,
              "parental control help touch target");
    check_true(!rects_overlap(ptc_ui_setup_pctl_help_rect(), ptc_ui_setup_time_help_rect()),
               "parental control and clock help targets do not overlap");
    /* The step-1 cards and the footer must keep their measured bands: the help
       button stays inside the parental-control card (384..492), the clock help
       stays inside the console-time card (508..612), and neither touches the
       fixed footer at Y=664. */
    check_true(ptc_ui_setup_pctl_help_rect().y >= 384 && ptc_ui_setup_pctl_help_rect().y + ptc_ui_setup_pctl_help_rect().h <= 492,
               "parental control help stays inside its step-1 row");
    check_true(ptc_ui_setup_time_help_rect().y >= 508 && ptc_ui_setup_time_help_rect().y + ptc_ui_setup_time_help_rect().h <= 618,
               "clock help stays inside the console-time band");
    check_true(ptc_ui_setup_time_help_rect().y + ptc_ui_setup_time_help_rect().h < ptc_ui_setup_primary_rect().y,
               "clock help never reaches the fixed footer");
    model.restriction_enabled_available = false;
    model.setup_focus = 2;
    ptc_ui_open_setup_pctl_help(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_SETUP_PCTL_HELP, "unknown controls can open setup instructions");
    check_int(model.overlay_selection, 0, "setup instructions start on step 1");
    check_true(!model.restriction_enabled_available, "viewing instructions does not fabricate enabled controls");
    for (int i = 0; i < 6; ++i) {
        check_hit(hit_center(&model, ptc_ui_setup_pctl_step_rect(i)), PTC_UI_HIT_SETUP_PCTL_STEP, i,
                  "setup instructions step cards share touch geometry");
        check_true(!rects_overlap(ptc_ui_setup_pctl_step_rect(i), ptc_ui_cancel_rect(model.overlay)),
                   "setup instructions step cards do not overlap return button");
        if (i > 0) {
            check_true(!rects_overlap(ptc_ui_setup_pctl_step_rect(i - 1), ptc_ui_setup_pctl_step_rect(i)),
                       "adjacent setup instructions step cards do not overlap");
        }
    }
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "setup instructions have a touchable return action");
    check_hit(hit_center(&model, ptc_ui_setup_primary_rect()), PTC_UI_HIT_NONE, 0,
              "setup instructions block the underlying continue button");
    check_true(ptc_ui_confirm_rect(model.overlay).w == 0, "instructions cannot submit a confirmation");
    check_true(ptc_ui_cancel_overlay(&model) && model.overlay == PTC_UI_OVERLAY_NONE &&
               model.setup_step == PTC_UI_SETUP_PREPARE && model.setup_focus == 2,
               "closing instructions preserves wizard step and focus");
    model.setup_step = PTC_UI_SETUP_PARENT;
    ptc_ui_open_setup_pctl_help(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "other wizard steps cannot open preparation help");
    check_hit(hit_center(&model, ptc_ui_setup_pin_rect()), PTC_UI_HIT_SETUP_PIN, 0, "setup PIN guide");
    check_hit(hit_center(&model, ptc_ui_setup_theme_rect(2)), PTC_UI_HIT_SETUP_THEME_OPTION, 2,
              "theme option matches touch target");
    check_hit(hit_center(&model, ptc_ui_setup_shortcut_rect()), PTC_UI_HIT_SETUP_SHORTCUT, 0, "setup shortcut target");
    check_hit(hit_center(&model, ptc_ui_setup_eye_care_rect()), PTC_UI_HIT_SETUP_EYE_CARE, 0, "eye care toggle target");
    check_hit(hit_center(&model, ptc_ui_setup_bedtime_rect()), PTC_UI_HIT_SETUP_BEDTIME, 0, "bedtime toggle target");
    check_hit(hit_center(&model, ptc_ui_setup_notifications_rect()), PTC_UI_HIT_SETUP_NOTIFICATIONS, 0, "notifications card target");
    check_hit(hit_center(&model, ptc_ui_setup_lan_remote_rect()), PTC_UI_HIT_SETUP_LAN_REMOTE, 0, "LAN remote card target");
    check_true(!rects_overlap(ptc_ui_setup_pin_rect(), ptc_ui_setup_shortcut_rect()), "left column controls do not overlap");
    check_true(!rects_overlap(ptc_ui_setup_pin_rect(), ptc_ui_setup_eye_care_rect()), "columns do not overlap");
    check_true(!rects_overlap(ptc_ui_setup_eye_care_rect(), ptc_ui_setup_bedtime_rect()), "switches do not overlap");
    check_true(!rects_overlap(ptc_ui_setup_bedtime_rect(), ptc_ui_setup_notifications_rect()), "bedtime and notifications do not overlap");
    check_true(!rects_overlap(ptc_ui_setup_notifications_rect(), ptc_ui_setup_lan_remote_rect()), "notifications and LAN remote do not overlap");
    check_true(ptc_ui_setup_lan_remote_rect().y + ptc_ui_setup_lan_remote_rect().h <= 632 &&
               ptc_ui_setup_lan_remote_rect().y + ptc_ui_setup_lan_remote_rect().h < ptc_ui_setup_primary_rect().y,
               "LAN remote card stays inside Step 2 right card above footer");
    model.setup_review_active = true;
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, ptc_ui_setup_review_rect(i)), PTC_UI_HIT_SETUP_PRIMARY, i,
                  "setup review button touch target");
        for (int j = i + 1; j < 4; ++j)
            check_true(!rects_overlap(ptc_ui_setup_review_rect(i), ptc_ui_setup_review_rect(j)),
                       "setup review buttons do not overlap");
    }
    {
        PtcUiModel msg_model = {0};
        const char *status_ok =
            "{\"version\":1,\"request_id\":\"s1\",\"type\":\"status\",\"status\":\"ok\","
            "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
            "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
            "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},"
            "\"setup\":{\"phase\":\"pending\",\"restriction_cleared\":false,\"snapshot_available\":false,"
            "\"activate_after\":0,\"compatibility_status\":\"verified\",\"apply_status\":\"idle\","
            "\"apply_pending_confirmation\":false,\"recovery_active\":false,\"disable_reason\":\"\"},"
            "\"completed_at\":115}";
        const char *status_err =
            "{\"version\":1,\"request_id\":\"s2\",\"type\":\"status\",\"status\":\"error\","
            "\"error\":{\"code\":310,\"reason\":\"pctl_read_failed\",\"message\":\"read failed\"},"
            "\"state\":{\"day_index\":1,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
            "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":false,"
            "\"played_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},\"completed_at\":116}";
        msg_model.view = PTC_UI_SETUP;
        check_true(!ptc_ui_setup_message_visible(&msg_model), "empty setup message is hidden");
        snprintf(msg_model.message, sizeof(msg_model.message), "%s", ptc_ui_text(PTC_UI_T_READING_TODAY_S_GAME_STATUS));
        check_true(!ptc_ui_setup_message_visible(&msg_model), "initial status reading message is hidden in setup");
        snprintf(msg_model.message, sizeof(msg_model.message), "%s", ptc_ui_text(PTC_UI_T_REFRESHING_TODAY_S_STATUS));
        check_true(!ptc_ui_setup_message_visible(&msg_model), "status refreshing message is hidden in setup");
        snprintf(msg_model.message, sizeof(msg_model.message), "%s", ptc_ui_text(PTC_UI_T_TODAY_S_PLAY_STATUS_HAS_BEEN_REFRESHED));
        check_true(!ptc_ui_setup_message_visible(&msg_model), "status refreshed message is hidden in setup");
        check_true(ptc_ui_apply_result_json(&msg_model, status_ok), "setup status ok parses");
        check_true(msg_model.message[0] == '\0', "status ok in setup does not populate warning banner text");
        snprintf(msg_model.message, sizeof(msg_model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_REVIEW_UNSAVED));
        check_true(ptc_ui_setup_message_visible(&msg_model), "setup save failure message remains visible");
        check_true(ptc_ui_apply_result_json(&msg_model, status_ok), "status ok preserves real setup warning");
        check_true(strcmp(msg_model.message, ptc_ui_text(PTC_UI_T_SETUP_REVIEW_UNSAVED)) == 0,
                   "status ok in setup keeps existing setup warning");
        check_true(ptc_ui_apply_result_json(&msg_model, status_err), "setup status error parses");
        check_true(ptc_ui_setup_message_visible(&msg_model), "status error remains visible in setup");
        msg_model.setup_wizard_completed = msg_model.setup_completion_known = true;
        msg_model.setup_options_loaded = msg_model.setup_review_active = true;
        msg_model.view = PTC_UI_PARENT;
        snprintf(msg_model.message, sizeof(msg_model.message), "stale parent message");
        ptc_ui_return_from_parent(&msg_model);
        check_true(msg_model.view == PTC_UI_SETUP && msg_model.setup_review_active && msg_model.message[0] == '\0',
                   "returning from parent to setup review clears stale message");
    }
    model.setup_review_active = false;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
    check_true(!ptc_ui_setup_takeover_complete(&model), "pending takeover still requires confirmation");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "restored");
    check_true(!ptc_ui_setup_takeover_complete(&model), "restored takeover still requires safe preflight");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "released");
    check_true(ptc_ui_setup_takeover_complete(&model), "released takeover advances without resubmitting");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    check_true(ptc_ui_setup_takeover_complete(&model), "active takeover advances without error 308");
    model.disable_flag_present = true;
    check_true(!ptc_ui_setup_takeover_complete(&model), "disabled active takeover requires safe preflight");
    check_int(ptc_ui_safety_action_available(&model, 0), PTC_UI_ACTION_RECOMMENDED,
              "disabled active takeover action is recommended");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "protection");
    snprintf(model.disable_reason, sizeof(model.disable_reason), "runtime_fingerprint_changed");
    check_true(ptc_ui_runtime_fingerprint_reconfirmation_needed(&model),
               "runtime fingerprint protection offers parent reconfirmation");
    {
        PtcUiNoticeProjection reconfirm_notice;
        PtcUiTimeProjection reconfirm_time;
        PtcUiOverview reconfirm_overview;
        PtcUiModel reconfirm_model = {0};
        reconfirm_model.view = PTC_UI_PARENT;
        reconfirm_model.status_loaded = true;
        reconfirm_model.status_updated_at = 1000;
        reconfirm_model.day_index = 2500;
        reconfirm_model.disable_flag_present = true;
        snprintf(reconfirm_model.setup_phase, sizeof(reconfirm_model.setup_phase), "protection");
        snprintf(reconfirm_model.disable_reason, sizeof(reconfirm_model.disable_reason), "runtime_fingerprint_changed");
        check_true(strcmp(ptc_ui_settings_status_label(&reconfirm_model), ptc_ui_text(PTC_UI_T_TO_BE_COMPLETED)) == 0,
                   "normal post-upgrade reconfirmation shows pending completion badge instead of fault");
        ptc_ui_project_notice(&reconfirm_model, &reconfirm_notice);
        check_true(reconfirm_notice.visible && reconfirm_notice.level == PTC_UI_NOTICE_WARNING &&
                   strcmp(reconfirm_notice.summary, ptc_ui_text(PTC_UI_T_RECONFIRM_NOTICE_SUMMARY)) == 0,
                   "post-upgrade reconfirmation uses warning notice with actionable recheck guidance");
        ptc_ui_project_time_status(&reconfirm_model, 1000, &reconfirm_time);
        check_true(reconfirm_time.state == PTC_UI_TIME_WAITING &&
                   strcmp(reconfirm_time.freshness_text, ptc_ui_text(PTC_UI_T_RECONFIRM_BADGE)) == 0,
                   "post-upgrade reconfirmation status pill shows pending confirmation instead of disabled fault");
        ptc_ui_project_overview(&reconfirm_model, 1000, reconfirm_model.day_index, 16 * 3600, &reconfirm_overview);
        check_true(strcmp(reconfirm_overview.title, ptc_ui_text(PTC_UI_T_RECONFIRM_BADGE)) == 0,
                   "post-upgrade reconfirmation overview avoids alarming control-disabled title");
        snprintf(reconfirm_model.result_type, sizeof(reconfirm_model.result_type), "offline_code");
        check_true(ptc_ui_error_is_grant_code(&reconfirm_model),
                   "offline_code error is classified as grant code failure");
        snprintf(reconfirm_model.result_type, sizeof(reconfirm_model.result_type), "complete_setup");
        snprintf(reconfirm_model.command_name, sizeof(reconfirm_model.command_name), "%s", ptc_ui_text(PTC_UI_T_ENABLE_AUTOMATIC_CONTROL));
        check_true(!ptc_ui_error_is_grant_code(&reconfirm_model),
                   "complete_setup error is not mislabeled as grant code failure");
    }
    snprintf(model.disable_reason, sizeof(model.disable_reason), "transaction_restore_failed");
    check_true(!ptc_ui_runtime_fingerprint_reconfirmation_needed(&model),
               "unrelated protection reason does not use runtime reconfirmation copy");
    model.disable_flag_present = false;
    model.setup_step = PTC_UI_SETUP_CONFIRM;
    check_hit(hit_center(&model, ptc_ui_setup_skip_rect()), PTC_UI_HIT_SETUP_SKIP, 0, "skip activation target");
    model.waiting = true;
    check_hit(hit_center(&model, ptc_ui_setup_skip_rect()), PTC_UI_HIT_SETUP_SKIP, 0, "support remains reachable while waiting");
    check_hit(hit_center(&model, ptc_ui_setup_primary_rect()), PTC_UI_HIT_SETUP_PRIMARY, 0, "activation target");
    model.waiting = false;

    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.operation = PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT;
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0, "recovery confirmation");
    check_int(ptc_ui_take_confirmed_operation(&model), PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT,
        "recovery action confirmed once");
    check_int(ptc_ui_take_confirmed_operation(&model), PTC_UI_OPERATION_NONE, "confirmation cannot be reused");

    model.overlay = PTC_UI_OVERLAY_SOFTWARE_INFO;
    model.hot_reload_status = PTC_UI_HOT_RELOAD_CURRENT;
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_UPDATE_ACTION, 12,
              "unified version & update uses top back button to close");
    check_hit(hit_center(&model, ptc_ui_settings_page_back_rect()), PTC_UI_HIT_UPDATE_ACTION, 12,
              "unified version & update uses footer back button to close");
    check_hit(hit_center(&model, ptc_ui_update_repo_qr_button_rect()), PTC_UI_HIT_UPDATE_REPO_QR_OPEN, 0,
              "unified version & update exposes top-right project repo QR button");
    check_true(ptc_ui_cancel_overlay(&model), "version & update closes with the shared modal path");
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "version & update close returns to settings");

    model.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
    model.hot_reload_status = PTC_UI_HOT_RELOAD_PENDING;
    model.parent_support_only = false;
    check_hit(hit_center(&model, ptc_ui_update_repo_qr_button_rect()), PTC_UI_HIT_UPDATE_REPO_QR_OPEN, 0,
              "online update exposes repo QR trigger when not busy");
    model.update_repo_qr_open = true;
    check_hit(hit_center(&model, ptc_ui_update_primary_rect()), PTC_UI_HIT_NONE, 0,
              "tapping inside repo QR modal does not fall through to underlying primary CTA");
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_UPDATE_REPO_QR_CLOSE, 0,
              "clicking outside repo QR modal closes it without hitting underlying controls");
    check_hit(hit_center(&model, ptc_ui_update_repo_qr_source_rect(0)), PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE, 0,
              "repo QR modal GitHub source segment is touchable");
    check_hit(hit_center(&model, ptc_ui_update_repo_qr_source_rect(1)), PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE, 1,
              "repo QR modal Gitee source segment is touchable");
    check_hit(hit_center(&model, ptc_ui_update_repo_qr_close_rect()), PTC_UI_HIT_UPDATE_REPO_QR_CLOSE, 0,
              "repo QR modal close button is touchable");
    check_true(ptc_ui_cancel_overlay(&model) && !model.update_repo_qr_open &&
               model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE,
               "canceling while repo QR modal is open closes modal first");
    check_true(ptc_ui_cancel_overlay(&model) && model.overlay == PTC_UI_OVERLAY_NONE,
               "second cancel closes version & update overlay");
    model.hot_reload_status = PTC_UI_HOT_RELOAD_UNKNOWN;
    model.operation = PTC_UI_OPERATION_HOT_RELOAD;
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    check_int(ptc_ui_take_confirmed_operation(&model), PTC_UI_OPERATION_HOT_RELOAD,
              "hot reload confirmation is consumed once");
    check_int(ptc_ui_take_confirmed_operation(&model), PTC_UI_OPERATION_NONE,
              "hot reload confirmation cannot be replayed");
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.operation = PTC_UI_OPERATION_HOT_RELOAD;
    model.confirm_return_overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
    check_true(ptc_ui_cancel_overlay(&model), "parent may defer hot reload confirmation");
    check_int(model.overlay, PTC_UI_OVERLAY_ONLINE_UPDATE,
              "deferred hot reload returns to unified version & update");
    check_int(model.operation, PTC_UI_OPERATION_NONE,
              "deferred hot reload clears the pending confirmation operation");

    model.overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    model.numpad_purpose = PTC_UI_NUMPAD_WEEKLY_MINUTES;
    check_hit(hit_center(&model, ptc_ui_minute_editor_field_rect(PTC_UI_DURATION_HOURS)),
              PTC_UI_HIT_DURATION_FIELD, PTC_UI_DURATION_HOURS,
              "duration hour field is touchable");
    check_hit(hit_center(&model, ptc_ui_minute_editor_field_rect(PTC_UI_DURATION_MINUTES)),
              PTC_UI_HIT_DURATION_FIELD, PTC_UI_DURATION_MINUTES,
              "duration minute field is touchable");
    check_hit(hit_center(&model, ptc_ui_minute_editor_key_rect(10)), PTC_UI_HIT_NUMPAD_KEY, 10,
              "compact minute editor zero key is touchable");
    check_true(ptc_ui_minute_editor_quick_rect(0).w == 0 &&
               ptc_ui_minute_editor_quick_rect(1).w == 0,
               "compact minute editor no longer renders quick adjust buttons");
    check_true(ptc_ui_minute_editor_key_rect(2).x + ptc_ui_minute_editor_key_rect(2).w < 716,
               "compact minute editor keypad stays left of the right-side information panel");
    {
        PtcUiRect summary_rect = ptc_ui_minute_editor_summary_rect();
        PtcUiRect hours_rect = ptc_ui_minute_editor_field_rect(PTC_UI_DURATION_HOURS);
        PtcUiRect notice_rect = ptc_ui_notice_rect();
        PtcUiRect details_rect = ptc_ui_notice_details_rect();
        PtcUiRect footer_rect = ptc_ui_parent_footer_rect(4);
        check_true(summary_rect.x > hours_rect.x + hours_rect.w &&
                   summary_rect.w == 470 && summary_rect.h == 376,
                   "compact plan summary uses the reserved right-side editor panel");
        check_true(!rects_overlap(summary_rect, ptc_ui_cancel_rect(PTC_UI_OVERLAY_MINUTE_EDITOR)) &&
                   !rects_overlap(summary_rect, ptc_ui_confirm_rect(PTC_UI_OVERLAY_MINUTE_EDITOR)),
                   "compact plan summary stays clear of editor actions");
        check_true(notice_rect.y == footer_rect.y && notice_rect.h == footer_rect.h,
                   "parent notice capsule aligns with the footer");
        check_true(details_rect.x >= notice_rect.x && details_rect.y >= notice_rect.y &&
                   details_rect.x + details_rect.w <= notice_rect.x + notice_rect.w &&
                   details_rect.y + details_rect.h <= notice_rect.y + notice_rect.h,
                   "notice details button stays inside the visible capsule");
    }
    model.numpad_return_overlay = PTC_UI_OVERLAY_NONE;
    ptc_ui_numpad_finish(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "numpad finish sets return overlay");
    check_int(model.numpad_purpose, PTC_UI_NUMPAD_WEEKLY_MINUTES,
              "numpad finish retains purpose for closing animation");
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_TODAY;
    check_hit(hit_center(&model, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0, "parent today header language switcher");
    ptc_ui_open_home_details(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_HOME_DETAILS, "open home details sets overlay");
    check_int(model.home_details_page, 0, "open home details resets page to 0");
    check_hit(hit_center(&model, ptc_ui_home_details_action_rect(&model, 0)), PTC_UI_HIT_HOME_DETAILS_ACTION, 0, "details decision entry");
    check_hit(hit_center(&model, ptc_ui_home_details_action_rect(&model, 1)), PTC_UI_HIT_HOME_DETAILS_ACTION, 1, "details refresh entry");
    check_hit(hit_center(&model, ptc_ui_home_details_action_rect(&model, 2)), PTC_UI_HIT_HOME_DETAILS_ACTION, 2, "details back entry");
    ptc_ui_cancel_overlay(&model);
    ptc_ui_open_home_details_page(&model, 1);
    check_int(model.overlay, PTC_UI_OVERLAY_HOME_DETAILS, "open home details page 1 sets overlay");
    check_int(model.home_details_page, 1, "open home details page 1 sets page to 1");
    ptc_ui_cancel_overlay(&model);

    model.overlay = PTC_UI_OVERLAY_CREDENTIAL;
    model.credential_kind = 1;
    check_hit(hit_center(&model, ptc_ui_credential_random_rect()), PTC_UI_HIT_CREDENTIAL_RANDOM, 0,
              "credential random button");
    check_hit(hit_center(&model, ptc_ui_credential_reveal_rect()), PTC_UI_HIT_NONE, 0,
              "device-name editor has no invisible secret reveal target");
    model.overlay = PTC_UI_OVERLAY_GRANT_MANAGER;
    check_hit(hit_center(&model, ptc_ui_grant_manager_card_rect(PTC_UI_GRANT_MANAGER_DEVICE)),
              PTC_UI_HIT_GRANT_MANAGER_CARD, PTC_UI_GRANT_MANAGER_DEVICE,
              "grant manager exposes device-name management");
    check_hit(hit_center(&model, ptc_ui_grant_manager_card_rect(PTC_UI_GRANT_MANAGER_SECRET)),
              PTC_UI_HIT_GRANT_MANAGER_CARD, PTC_UI_GRANT_MANAGER_SECRET,
              "grant manager exposes secret management");
    check_hit(hit_center(&model, ptc_ui_grant_manager_card_rect(PTC_UI_GRANT_MANAGER_RESET_URL)),
              PTC_UI_HIT_GRANT_MANAGER_CARD, PTC_UI_GRANT_MANAGER_RESET_URL,
              "grant manager exposes default URL restore");
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.grant_hub_mode = 2;
    check_hit(hit_center(&model, ptc_ui_grant_adjust_rect(0)), PTC_UI_HIT_GRANT_ADJUST, 0,
              "local generator exposes the shared duration field");
    check_int(ptc_ui_grant_adjust_rect(1).w, 0, "local generator removes legacy adjustment shortcuts");
    check_hit(hit_center(&model, ptc_ui_grant_generate_rect()), PTC_UI_HIT_GRANT_GENERATE, 0,
              "local generator has a dedicated generate action");
    model.overlay = PTC_UI_OVERLAY_SHORTCUT_MANAGER;
    check_hit(hit_center(&model, ptc_ui_shortcut_option_rect(13)), PTC_UI_HIT_SHORTCUT_OPTION, 13,
              "shortcut manager exposes all common combinations");
    check_hit(hit_center(&model, ptc_ui_shortcut_hint_rect()), PTC_UI_HIT_SHORTCUT_HINT, 0,
              "shortcut manager exposes the child hint switch");
    model.overlay = PTC_UI_OVERLAY_WEEKLY_LEAVE;
    model.weekly_leave_selection = 1;
    ptc_ui_weekly_leave_move(&model, 1);
    check_int(model.weekly_leave_selection, 2, "weekly leave selection moves right to save");
    ptc_ui_weekly_leave_move(&model, 1);
    check_int(model.weekly_leave_selection, 0, "weekly leave selection wraps to discard");
    ptc_ui_weekly_leave_move(&model, -1);
    check_int(model.weekly_leave_selection, 2, "weekly leave selection moves left with wrapping");
    check_hit(hit_center(&model, ptc_ui_discard_rect(model.overlay)), PTC_UI_HIT_OVERLAY_DISCARD, 0,
              "weekly leave discard button");
    model.overlay = PTC_UI_OVERLAY_CREDENTIAL_LEAVE;
    check_hit(hit_center(&model, ptc_ui_discard_rect(model.overlay)), PTC_UI_HIT_OVERLAY_DISCARD, 0,
              "credential leave has a separate discard button");
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "credential leave has a continue-editing button");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_NONE, 0,
              "credential leave has no invisible cancel target");
    model.overlay = PTC_UI_OVERLAY_CODE_RESULT;
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "code result has a completion target");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "code result can return to the child area");
    model.overlay = PTC_UI_OVERLAY_AUTH_ERROR;
    check_true(!rects_overlap(ptc_ui_confirm_rect(model.overlay), ptc_ui_cancel_rect(model.overlay)),
               "PIN error retry and cancel targets do not overlap");
    check_true(!rects_overlap(ptc_ui_auth_error_guide_rect(), ptc_ui_confirm_rect(model.overlay)) &&
               !rects_overlap(ptc_ui_auth_error_guide_rect(), ptc_ui_cancel_rect(model.overlay)),
               "PIN error support target does not overlap retry or return");
    model.auth_error_parent_entry = true;
    model.view = PTC_UI_CHILD;
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "entry PIN error has a retry touch target above the child page");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "entry PIN error has a return touch target");
    check_hit(hit_center(&model, ptc_ui_auth_error_guide_rect()), PTC_UI_HIT_SUPPORT_GUIDE, 0,
              "entry PIN error has a support touch target");
}

static void test_user_state_mapping(void)
{
    PtcUiModel model;
    const char *pending =
        "{\"version\":1,\"request_id\":\"setup\",\"type\":\"complete_setup\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":0,\"blocked_today\":0,\"unrestricted_today\":1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0,"
        "\"rule_source\":\"statutory_holiday\",\"calendar_covered\":true,\"calendar_update_warning\":false},"
        "\"setup\":{\"phase\":\"released\",\"restriction_cleared\":true,\"snapshot_available\":true,"
        "\"activate_after\":105,\"compatibility_status\":\"verified\"},\"completed_at\":100}";
    const char *active =
        "{\"version\":1,\"request_id\":\"status\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0,"
        "\"rule_source\":\"statutory_holiday\",\"calendar_covered\":true,\"calendar_update_warning\":false},"
        "\"setup\":{\"phase\":\"active\",\"restriction_cleared\":true,\"snapshot_available\":true,"
        "\"activate_after\":0,\"compatibility_status\":\"verified\",\"last_error\":\"pctl_read_failed\"},"
        "\"environment\":{\"available\":true,\"hos\":\"22.5.0\",\"model\":\"mariko-oled\",\"atmosphere\":true},"
        "\"recent_events\":[{\"ts\":4294967296,\"request_id\":\"weekly-1\",\"type\":\"set_weekly_template\","
        "\"event\":\"result_ok\",\"error\":\"ok\",\"detail\":\"rules\"},"
        "{\"event\":\"result_ok\",\"error\":\"\"},"
        "{\"event\":\"result_error\",\"error\":\"pctl_read_failed\"}],\"completed_at\":106}";
    const char *protection =
        "{\"version\":1,\"request_id\":\"status-error\",\"type\":\"status\",\"status\":\"error\","
        "\"error\":{\"code\":312,\"reason\":\"protection_mode\",\"message\":\"已进入保护模式\"},"
        "\"state\":{\"day_index\":1,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":false,"
        "\"played_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},\"completed_at\":107}";
    const char *effect_not_observed =
        "{\"version\":1,\"request_id\":\"grant-error\",\"type\":\"offline_code\",\"status\":\"error\","
        "\"error\":{\"code\":306,\"reason\":\"pctl_effect_not_observed\","
        "\"message\":\"家长控制运行时未观察到生效\"},"
        "\"state\":{\"day_index\":1,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":false,"
        "\"played_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},\"completed_at\":108}";
    const char *expiry_not_observed =
        "{\"version\":1,\"request_id\":\"status-expiry\",\"type\":\"status\",\"status\":\"error\","
        "\"error\":{\"code\":306,\"reason\":\"pctl_effect_not_observed\","
        "\"message\":\"家长控制运行时未观察到生效\"},"
        "\"state\":{\"day_index\":1,\"restriction_enabled_available\":true,\"restriction_enabled\":true,"
        "\"temporary_unlocked_available\":true,\"temporary_unlocked\":false,"
        "\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
        "\"played_minutes\":61,\"play_timer_enabled\":1,\"restricted_now\":0,"
        "\"rule_source\":\"weekly\",\"calendar_covered\":true,\"calendar_update_warning\":false},"
        "\"setup\":{\"phase\":\"active\",\"restriction_cleared\":true,\"snapshot_available\":true,"
        "\"activate_after\":0,\"compatibility_status\":\"verified\",\"apply_status\":\"idle\","
        "\"apply_pending_confirmation\":false,\"recovery_active\":false,\"disable_reason\":\"\"},"
        "\"environment\":{\"available\":true,\"hos\":\"22.5.0\",\"model\":\"mariko-oled\","
        "\"atmosphere\":true,\"atmosphere_version\":\"1.11.2\"},\"recent_events\":[],\"completed_at\":108}";
    const char *release_manifest_invalid =
        "{\"version\":1,\"request_id\":\"setup-error\",\"type\":\"complete_setup\",\"status\":\"error\","
        "\"error\":{\"code\":504,\"reason\":\"release_manifest_invalid\","
        "\"message\":\"构建清单损坏或组件不一致\"},"
        "\"state\":{\"day_index\":1,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"played_minutes_available\":false,"
        "\"played_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},\"completed_at\":109}";
    const char *preview =
        "{\"version\":1,\"request_id\":\"preview\",\"type\":\"preview_offline_code\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":20,\"played_minutes_available\":true,"
        "\"played_minutes\":40,\"play_timer_enabled\":1,\"restricted_now\":0},"
        "\"preview\":{\"grant_minutes\":30,\"remaining_after_available\":true,"
        "\"remaining_after_minutes\":50,\"effective_add_minutes\":30,\"capped\":false,"
        "\"converts_unlimited_to_limited\":false},\"completed_at\":109}";
    const char *weekly_saved =
        "{\"version\":1,\"request_id\":\"weekly-ok\",\"type\":\"set_weekly_template\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":110}";
    const char *holiday_saved =
        "{\"version\":1,\"request_id\":\"holiday-ok\",\"type\":\"set_holiday_policy\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0,\"rule_source\":\"weekly\","
        "\"calendar_covered\":true},\"completed_at\":111}";
    const char *limit_restricted =
        "{\"version\":1,\"request_id\":\"limit-restricted\",\"type\":\"set_today_limit\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
        "\"played_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":1},\"completed_at\":112}";
    const char *limit_exhausted =
        "{\"version\":1,\"request_id\":\"limit-exhausted\",\"type\":\"set_today_limit\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":0,\"played_minutes_available\":true,"
        "\"played_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":113}";
    const char *limit_safe =
        "{\"version\":1,\"request_id\":\"limit-safe\",\"type\":\"set_today_limit\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":114}";

    memset(&model, 0, sizeof(model));
    check_true(ptc_ui_apply_result_json(&model, pending), "syncing result parses");
    check_int(model.view, PTC_UI_SETUP, "syncing result opens setup status");
    check_true(strcmp(model.setup_phase, "released") == 0, "syncing phase mapped");
    check_int((int)ptc_ui_setup_grace_remaining(&model, 100), 5, "sync countdown mapped");
    check_true(ptc_ui_apply_result_json(&model, active), "active result parses");
    check_int(model.view, PTC_UI_CHILD, "active result opens child home");
    check_true(strcmp(model.mode, "额度管理") == 0, "release product language is stable");
    check_int(model.remaining_minutes, 40, "remaining minutes mapped");
    check_true(strcmp(model.rule_source, "statutory_holiday") == 0 && model.calendar_covered,
        "effective holiday source and coverage map to the UI model");
    check_true(strcmp(model.compatibility_status, "verified") == 0,
        "compatibility status maps to the UI model");
    check_true(!strcmp(model.setup_last_error, "pctl_read_failed"), "setup failure is retained for diagnostics");
    check_true(model.environment_available && strcmp(model.environment_hos, "22.5.0") == 0 &&
               strcmp(model.environment_model, "mariko-oled") == 0 && model.environment_atmosphere,
               "support environment fields map independently for multiline display");
    check_true(model.recent_events_available && model.recent_event_count == 3 &&
               strstr(model.recent_events[0], "操作已完成") != NULL &&
               strstr(model.recent_events[0], ptc_ui_text(PTC_UI_T_SUCCESS)) != NULL &&
               model.recent_event_errors[0][0] == '\0' &&
               strcmp(model.recent_event_types[0], "set_weekly_template") == 0 &&
               strcmp(model.recent_event_request_ids[0], "weekly-1") == 0 &&
               model.recent_event_timestamps[0] == INT64_C(4294967296),
               "recent event keeps readable summary and complete diagnostic detail");
    check_true(model.recent_event_errors[1][0] == '\0' &&
               strcmp(model.recent_event_errors[2], "pctl_read_failed") == 0 &&
               strstr(model.recent_events[2], "pctl_read_failed") != NULL,
               "legacy success and real event failures retain their display classifications");
    ptc_ui_mark_status_updated(&model, 1000);
    check_int((int)ptc_ui_status_age_seconds(&model, 1030), 30, "status age is measured from last refresh");
    check_int((int)ptc_ui_status_age_seconds(&model, 999), -1, "clock rollback invalidates status age");
    check_true(ptc_ui_apply_result_json(&model, protection), "protection result parses");
    check_true(strstr(model.message, "保护模式") != NULL, "protection guidance is visible");
    check_true(ptc_ui_apply_result_json(&model, effect_not_observed), "306 result parses");
    check_int(model.error_code, 306, "306 error code is retained");
    check_true(strstr(model.feedback_detail, "手动") != NULL &&
               strstr(model.feedback_detail, "重新检测") != NULL,
               "306 provides manual control guidance");
    check_true(ptc_ui_apply_result_json(&model, expiry_not_observed), "expiry 306 status parses");
    check_int(model.error_code, 306, "expiry 306 error code is retained");
    check_true(model.status_loaded && model.remaining_available && model.remaining_minutes == 0 &&
               model.played_minutes == 61 && model.restricted_now == 0,
               "expiry 306 retains its real runtime state for diagnostics");
    check_true(strstr(model.feedback_detail, "时间已用完") != NULL &&
               strstr(model.feedback_detail, "导出诊断") != NULL,
               "expiry 306 explains the observed failure and support action");
    check_true(ptc_ui_apply_result_json(&model, release_manifest_invalid), "504 result parses");
    check_int(model.error_code, 504, "504 error code is retained");
    check_true(strstr(model.feedback_detail, "完整重启主机") != NULL &&
               strstr(model.feedback_detail, "Issue") != NULL &&
               strstr(model.feedback_detail, "感谢反馈") != NULL,
               "504 provides restart and issue-report guidance");
    check_true(ptc_ui_apply_result_json(&model, preview), "offline-code preview parses");
    check_int(model.code_grant_minutes, 30, "preview grant minutes mapped");
    check_true(model.code_preview_after_available && model.code_preview_after_minutes == 50,
               "preview post-redemption remainder mapped");
    check_true(ptc_ui_apply_result_json(&model, weekly_saved), "weekly success result parses");
    check_true(strstr(model.message, "周计划已保存") != NULL && strstr(model.message, "后台") == NULL &&
               model.feedback_detail[0] != '\0',
               "weekly success message gives a parent-facing conclusion and basis");
    model.draft_holiday_enabled = false;
    check_true(ptc_ui_apply_result_json(&model, holiday_saved), "disabled holiday success result parses");
    check_true(strstr(model.message, "未启用") != NULL && strstr(model.message, "重新计算") == NULL,
               "disabled holiday save does not claim that today's rule changed");
    model.draft_holiday_enabled = true;
    check_true(ptc_ui_apply_result_json(&model, holiday_saved), "enabled holiday success result parses");
    check_true(strstr(model.message, "普通日期") != NULL && strstr(model.message, "不受影响") != NULL &&
               strstr(model.feedback_detail, "周计划") != NULL,
               "enabled ordinary-date holiday save gives the direct result and basis");
    check_true(ptc_ui_apply_result_json(&model, limit_restricted), "restricted today-limit result parses");
    check_true(strstr(model.message, "当前已进入时间限制") != NULL &&
               strstr(model.feedback_detail, "今日不限时") != NULL &&
               strstr(model.feedback_detail, "临时加时") != NULL &&
               strstr(model.feedback_detail, "加时码") != NULL,
               "restricted today-limit result explains every supported release path");
    check_true(ptc_ui_apply_result_json(&model, limit_exhausted), "exhausted today-limit result parses");
    check_true(strstr(model.message, "可能即将生效") != NULL &&
               strstr(model.message, "已进入时间限制") == NULL &&
               model.feedback_detail[0] != '\0',
               "zero remaining without restriction avoids claiming the restriction was observed");
    check_true(ptc_ui_apply_result_json(&model, limit_safe), "safe today-limit result parses");
    check_true(strstr(model.message, "当前状态已刷新") != NULL && model.feedback_detail[0] == '\0',
               "today-limit result with remaining time keeps the ordinary success message");
    check_true(ptc_ui_apply_result_json(&model,
        "{\"version\":1,\"request_id\":\"school-save\",\"type\":\"set_school_policy\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":115}"),
        "set_school_policy result parses");
    check_true(strstr(model.message, "上课时段已保存") != NULL,
               "set_school_policy maps to school policy saved message");
    check_true(ptc_ui_apply_result_json(&model,
        "{\"version\":1,\"request_id\":\"school-skip\",\"type\":\"skip_school\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":116}"),
        "skip_school result parses");
    check_true(strstr(model.message, "本段上课限制已跳过") != NULL,
               "skip_school maps to school skip saved message");
    check_true(ptc_ui_apply_result_json(&model,
        "{\"version\":1,\"request_id\":\"school-unskip\",\"type\":\"clear_school_skip\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"played_minutes_available\":true,"
        "\"played_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":117}"),
        "clear_school_skip result parses");
    check_true(strstr(model.message, "本段上课跳过已撤销") != NULL,
               "clear_school_skip maps to school unskip saved message");
}

static void test_redemption_history_state(void)
{
    PtcUiModel model;
    PtcRedemptionHistoryRecord record;
    char *text = (char *)calloc(PTC_REDEMPTION_HISTORY_FILE_SIZE, 1);
    char line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
    size_t used = 0;
    int index;
    PtcUiRect previous;
    PtcUiRect next;
    PtcUiRect cancel;
    PtcUiRect clear;

    memset(&model, 0, sizeof(model));
    check_true(ptc_ui_apply_redemption_history_text(&model, ""),
        "empty redemption history parses");
    check_true(model.redemption_history_available && model.redemption_history_count == 0 &&
        ptc_ui_redemption_history_page_count(&model) == 1,
        "empty redemption history exposes one empty page");
    check_true(!ptc_ui_apply_redemption_history_text(&model, "{\"version\":2}\n") &&
        !model.redemption_history_available && model.redemption_history_count == 0,
        "malformed redemption history is unavailable instead of partially displayed");

    memset(&record, 0, sizeof(record));
    record.redeemed_at = 999;
    record.day_index = 2380;
    record.token_version = 2;
    record.grant_minutes = 30;
    record.effective_add_minutes = 30;
    record.remaining_after_available = false;
    record.remaining_after_minutes = -1;
    check_true(ptc_redemption_history_format_line(line, sizeof(line), &record),
        "history row without remaining time formats");
    check_true(ptc_ui_apply_redemption_history_text(&model, line) &&
        model.redemption_history_count == 1 &&
        !model.redemption_history[0].remaining_after_available &&
        model.redemption_history[0].remaining_after_minutes == -1,
        "history preserves an unavailable post-redemption remaining value");

    record.remaining_after_available = true;
    record.remaining_after_minutes = 75;
    text[0] = '\0';
    for (index = 0; index < (int)PTC_REDEMPTION_HISTORY_MAX_RECORDS + 1; ++index) {
        size_t length;
        record.redeemed_at = 1000 + index;
        check_true(ptc_redemption_history_format_line(line, sizeof(line), &record),
            "redemption history fixture formats");
        length = strlen(line);
        check_true(used + length + 2u <= PTC_REDEMPTION_HISTORY_FILE_SIZE, "redemption history fixture fits");
        memcpy(text + used, line, length);
        used += length;
        text[used++] = '\n';
        text[used] = '\0';
    }
    check_true(ptc_ui_apply_redemption_history_text(&model, text),
        "valid redemption history parses");
    check_true(model.redemption_history_available &&
        model.redemption_history_count == (int)PTC_REDEMPTION_HISTORY_MAX_RECORDS &&
        model.redemption_history[0].redeemed_at == 1001 &&
        model.redemption_history[PTC_REDEMPTION_HISTORY_MAX_RECORDS - 1u].redeemed_at ==
            1000 + (int64_t)PTC_REDEMPTION_HISTORY_MAX_RECORDS,
        "history retains the newest 300 rows in storage order");
    check_int(ptc_ui_redemption_history_page_count(&model), 50,
        "three hundred history rows use fifty six-row pages");
    for (index = 0; index < 60; ++index) ptc_ui_change_redemption_history_page(&model, 1);
    check_int(model.redemption_history_page, 49, "history next-page movement stops at the last page");
    for (index = 0; index < 60; ++index) ptc_ui_change_redemption_history_page(&model, -1);
    check_int(model.redemption_history_page, 0, "history previous-page movement stops at the first page");
    free(text);

    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    check_hit(hit_center(&model, ptc_ui_grant_aux_rect(0)), PTC_UI_HIT_GRANT_AUX, 0,
        "first auxiliary grant card opens redemption history");
    model.overlay = PTC_UI_OVERLAY_REDEMPTION_HISTORY;
    previous = ptc_ui_redemption_history_prev_rect();
    next = ptc_ui_redemption_history_next_rect();
    cancel = ptc_ui_cancel_rect(model.overlay);
    clear = ptc_ui_confirm_rect(model.overlay);
    check_hit(hit_center(&model, previous), PTC_UI_HIT_HISTORY_PREV, 0,
        "history previous-page button is touchable");
    check_hit(hit_center(&model, next), PTC_UI_HIT_HISTORY_NEXT, 0,
        "history next-page button is touchable");
    check_hit(hit_center(&model, cancel), PTC_UI_HIT_OVERLAY_CANCEL, 0,
        "history back button is touchable");
    check_hit(hit_center(&model, clear), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
        "history clear button is touchable");
    check_true(!rects_overlap(previous, next) && !rects_overlap(previous, cancel) &&
        !rects_overlap(next, cancel) && !rects_overlap(cancel, clear),
        "history paging, back and clear touch targets do not overlap");
}

static void test_typed_usage_history(void)
{
    PtcUiModel model = {0};
    char line[256];
    const char *valid = "{\"version\":1,\"request_id\":\"history-state\",\"type\":\"status\",\"status\":\"ok\",\"state\":{"
        "\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":40,\"play_timer_enabled\":1,\"restricted_now\":0,"
        "\"usage_summary\":{\"available\":true,\"known_days_7\":5,\"consumed_minutes_7\":210,"
        "\"known_days_30\":18,\"consumed_minutes_30\":720,\"direct\":{\"source\":\"pctl_1952\","
        "\"scope\":\"console_usable_time\",\"coverage\":\"partial\",\"known_days_7\":3,"
        "\"known_days_30\":8,\"consumed_minutes_7\":234,\"consumed_minutes_30\":901,"
        "\"latest_available\":false}}},\"completed_at\":1000}";
    check_true(ptc_ui_apply_result_json(&model, valid) && model.usage_direct_present &&
        model.usage_direct_days_7 == 3 && model.usage_direct_minutes_30 == 901 &&
        !model.usage_latest_available && model.usage_consumed_minutes_30 == 720,
        "UI keeps console partial observations separate from quota estimates");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);
    ptc_ui_format_usage_history(&model, true, line, sizeof(line));
    check_true(strstr(line, "partial") && strstr(line, "234") && strstr(line, "read failed"),
        "console history discloses partial coverage and read failure");
    ptc_ui_format_usage_history(&model, false, line, sizeof(line));
    check_true(strstr(line, "estimate") && strstr(line, "720") && !strstr(line, "read failed"),
        "legacy history stays labeled as estimate without a mixed total");
    model.usage_direct_days_7 = model.usage_direct_days_30 = 0;
    ptc_ui_format_usage_history(&model, true, line, sizeof(line));
    check_true(strstr(line, "unavailable") && strstr(line, "unknown"), "no observed days never displays known zero");
    for (unsigned bad = 0; bad < 4; ++bad) {
        cJSON *root = cJSON_Parse(valid);
        cJSON *direct = cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "state"), "usage_summary"), "direct");
        if (bad == 0) cJSON_ReplaceItemInObject(direct, "source", cJSON_CreateString("pdm"));
        if (bad == 1) cJSON_SetNumberValue(cJSON_GetObjectItem(direct, "known_days_7"), 3.5);
        if (bad == 2) cJSON_SetNumberValue(cJSON_GetObjectItem(direct, "consumed_minutes_30"), -1);
        if (bad == 3) cJSON_DeleteItemFromObject(direct, "coverage");
        char *json = cJSON_PrintUnformatted(root);
        check_true(json && ptc_ui_apply_result_json(&model, json) && !model.usage_direct_present,
            "UI rejects unknown source, partial metadata and invalid history ranges");
        cJSON_free(json); cJSON_Delete(root);
    }
    cJSON *root = cJSON_Parse(valid);
    cJSON_DeleteItemFromObject(cJSON_GetObjectItem(root, "state"), "usage_summary");
    char *old_status = cJSON_PrintUnformatted(root);
    check_true(old_status && ptc_ui_apply_result_json(&model, old_status) &&
        !model.usage_direct_present && !model.usage_summary_available && model.usage_consumed_minutes_30 == 0,
        "new status without history clears earlier summaries");
    cJSON_free(old_status); cJSON_Delete(root);
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
}

static void test_balanced_feature_state(void)
{
    PtcUiModel model;
    PtcActivityHistoryRecord record;
    char *text = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
    char line[PTC_ACTIVITY_HISTORY_LINE_SIZE];
    size_t used = 0;
    int index;
    const char *status =
        "{\"version\":1,\"request_id\":\"balanced-status\",\"type\":\"status\",\"status\":\"ok\","
        "\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,"
        "\"unrestricted_today\":0,\"remaining_available\":true,\"remaining_minutes\":40,"
        "\"played_minutes_available\":true,\"played_minutes\":20,\"play_timer_enabled\":1,"
        "\"restricted_now\":0,\"rule_source\":\"scheduled_override\",\"calendar_covered\":true,"
        "\"forecast\":["
        "{\"day_index\":2380,\"mode\":1,\"minutes\":60,\"rule_source\":\"scheduled_override\",\"calendar_covered\":true},"
        "{\"day_index\":2381,\"mode\":2,\"minutes\":0,\"rule_source\":\"scheduled_override\",\"calendar_covered\":true},"
        "{\"day_index\":2382,\"mode\":1,\"minutes\":45,\"rule_source\":\"makeup_workday\",\"calendar_covered\":true},"
        "{\"day_index\":2383,\"mode\":1,\"minutes\":60,\"rule_source\":\"weekly\",\"calendar_covered\":true},"
        "{\"day_index\":2384,\"mode\":1,\"minutes\":60,\"rule_source\":\"weekly\",\"calendar_covered\":true},"
        "{\"day_index\":2385,\"mode\":1,\"minutes\":60,\"rule_source\":\"weekly\",\"calendar_covered\":true},"
        "{\"day_index\":2386,\"mode\":2,\"minutes\":0,\"rule_source\":\"weekly\",\"calendar_covered\":true}],"
        "\"autonomy\":{\"daily_buffer_minutes\":10,\"claimed_today\":false,"
        "\"available\":true,\"reason\":\"available\"},"
        "\"usage_summary\":{\"available\":true,\"known_days_7\":5,"
        "\"consumed_minutes_7\":210,\"known_days_30\":18,\"consumed_minutes_30\":720}},"
        "\"completed_at\":1000}";

    memset(&model, 0, sizeof(model));
    check_true(ptc_ui_apply_result_json(&model, status),
        "balanced status with forecast, autonomy and usage parses");
    check_true(model.forecast_available && model.forecast[0].day_index == 2380 &&
        strcmp(model.forecast[0].rule_source, "scheduled_override") == 0 &&
        model.forecast[1].mode == 2,
        "UI preserves today/tomorrow forecast and rule source");
    check_true(model.daily_buffer_minutes == 10 && !model.daily_buffer_claimed &&
        model.daily_buffer_available && strcmp(model.daily_buffer_reason, "available") == 0,
        "UI exposes the available daily buffer without claiming it");
    check_true(model.usage_summary_available && model.usage_known_days_7 == 5 &&
        model.usage_consumed_minutes_7 == 210 && model.usage_known_days_30 == 18 &&
        model.usage_consumed_minutes_30 == 720,
        "UI preserves reliable-day counts for 7/30-day quota estimates");

    model.view = PTC_UI_CHILD;
    strcpy(model.setup_phase, "active");
    ptc_ui_mark_status_updated(&model, child_noon());
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_CHILD_BUFFER, 0,
        "available child buffer is touchable");
    model.daily_buffer_available = false;
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0,
        "unavailable child buffer cannot be claimed by touch");
    ptc_ui_mark_status_updated(&model, 1000);

    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
    model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
    check_hit(hit_center(&model, ptc_ui_bedtime_manage_rect(0)),
        PTC_UI_HIT_BEDTIME_MANAGE, 0, "bedtime skip shortcut is touchable");
    check_hit(hit_center(&model, ptc_ui_bedtime_manage_rect(1)),
        PTC_UI_HIT_BEDTIME_MANAGE, 1, "bedtime skip restore is touchable");
    check_true(!rects_overlap(ptc_ui_bedtime_manage_rect(0), ptc_ui_bedtime_manage_rect(1)) &&
               !rects_overlap(ptc_ui_bedtime_manage_rect(0), ptc_ui_bedtime_master_switch_rect()) &&
               !rects_overlap(ptc_ui_bedtime_manage_rect(1), ptc_ui_bedtime_master_switch_rect()),
        "bedtime management buttons have separate touch targets");
    check_hit(hit_center(&model, ptc_ui_bedtime_section_rect(2)),
        PTC_UI_HIT_BEDTIME_SECTION, 2, "bedtime sections are touchable");
    check_hit(hit_center(&model, ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_WEEKLY, 0)),
        PTC_UI_HIT_BEDTIME_FIELD, 0, "bedtime weekday cards are touchable");
    model.overlay = PTC_UI_OVERLAY_SCHEDULED;
    check_hit(hit_center(&model, ptc_ui_scheduled_field_rect(2)),
        PTC_UI_HIT_SCHEDULED_FIELD, 2, "scheduled duration field is touchable");
    model.overlay = PTC_UI_OVERLAY_AUTONOMY;
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, ptc_ui_autonomy_option_rect(i)),
            PTC_UI_HIT_AUTONOMY_OPTION, i, "autonomy 2x2 option is touchable");
    }
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()),
        PTC_UI_HIT_OVERLAY_CANCEL, 0, "autonomy full-page top back is touchable");
    check_hit(hit_center(&model, ptc_ui_scheduled_refresh_rect()),
        PTC_UI_HIT_PARENT_REFRESH, 0, "autonomy full-page footer refresh is touchable");
    check_hit(hit_center(&model, ptc_ui_discard_rect(PTC_UI_OVERLAY_AUTONOMY)),
        PTC_UI_HIT_OVERLAY_DISCARD, 0, "autonomy discard button is touchable");
    check_hit(hit_center(&model, ptc_ui_confirm_rect(PTC_UI_OVERLAY_AUTONOMY)),
        PTC_UI_HIT_OVERLAY_CONFIRM, 0, "autonomy save button is touchable");
    model.overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    model.numpad_purpose = PTC_UI_NUMPAD_MINUTES;
    model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
    check_hit(hit_center(&model, ptc_ui_today_mode_rect(0)),
        PTC_UI_HIT_TODAY_MODE, 0, "today limit mode is touchable");
    check_hit(hit_center(&model, ptc_ui_today_mode_rect(1)),
        PTC_UI_HIT_TODAY_MODE, 1, "today unlimited mode is touchable");
    check_hit(hit_center(&model, ptc_ui_today_limit_refresh_rect()),
        PTC_UI_HIT_TODAY_LIMIT_REFRESH, 0, "today limit editor refresh is touchable");
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.confirm_return_overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    check_true(ptc_ui_cancel_overlay(&model) &&
               model.overlay == PTC_UI_OVERLAY_MINUTE_EDITOR &&
               model.operation == PTC_UI_OPERATION_SET_TODAY_LIMIT,
               "cancelled danger confirmation restores the limit editor");
    model.today_limit_unlimited_draft = true;
    check_hit(hit_center(&model, ptc_ui_minute_editor_key_rect(0)),
        PTC_UI_HIT_NONE, 0, "unlimited draft disables minute input");
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    check_hit(hit_center(&model, ptc_ui_quota_refresh_rect()),
        PTC_UI_HIT_QUOTA_REFRESH, 0, "quota confirmation refresh is touchable");

    memset(&model, 0, sizeof(model));
    memset(&record, 0, sizeof(record));
    record.day_index = 2380;
    snprintf(record.action, sizeof(record.action), "scheduled_update");
    record.minutes = 60;
    record.effective_minutes = 60;
    text[0] = '\0';
    for (index = 0; index < (int)PTC_ACTIVITY_HISTORY_MAX_RECORDS + 1; ++index) {
        size_t length;
        record.occurred_at = 1000 + index;
        check_true(ptc_activity_history_format_line(line, sizeof(line), &record),
            "UI activity fixture formats");
        length = strlen(line);
        check_true(used + length + 2u <= PTC_ACTIVITY_HISTORY_FILE_SIZE, "UI activity fixture fits");
        memcpy(text + used, line, length);
        used += length;
        text[used++] = '\n';
        text[used] = '\0';
    }
    check_true(ptc_ui_apply_activity_history_text(&model, text) &&
        model.activity_history_count == (int)PTC_ACTIVITY_HISTORY_MAX_RECORDS &&
        model.activity_history[0].occurred_at == 1001 &&
        model.activity_history[PTC_ACTIVITY_HISTORY_MAX_RECORDS - 1u].occurred_at ==
            1000 + (int64_t)PTC_ACTIVITY_HISTORY_MAX_RECORDS,
        "UI retains the newest five hundred family activity rows");
    check_int(ptc_ui_activity_history_page_count(&model), 63,
        "five hundred family activity rows use sixty-three pages");
    free(text);
    model.view = PTC_UI_PARENT;
    model.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
    model.activity_overlay_tab = 1;
    check_hit(hit_center(&model, ptc_ui_settings_page_footer_rect(2)),
        PTC_UI_HIT_HISTORY_NEXT, 0, "family activity next-page button is touchable");
    for (int f = 0; f < PTC_UI_ACTIVITY_FILTER_COUNT; ++f) {
        check_hit(hit_center(&model, ptc_ui_activity_filter_rect(f)),
            PTC_UI_HIT_ACTIVITY_FILTER, f, "family activity filter pill is touchable");
    }
    model.activity_history_count = 10;
    snprintf(model.activity_history[0].action, sizeof(model.activity_history[0].action), "eye_care_rest_start");
    snprintf(model.activity_history[1].action, sizeof(model.activity_history[1].action), "bedtime_start");
    snprintf(model.activity_history[2].action, sizeof(model.activity_history[2].action), "school_start");
    snprintf(model.activity_history[3].action, sizeof(model.activity_history[3].action), "dock_limit_start");
    snprintf(model.activity_history[4].action, sizeof(model.activity_history[4].action), "daily_limit_reached");
    snprintf(model.activity_history[5].action, sizeof(model.activity_history[5].action), "offline_grant");
    snprintf(model.activity_history[6].action, sizeof(model.activity_history[6].action), "daily_buffer");
    snprintf(model.activity_history[7].action, sizeof(model.activity_history[7].action), "weekly_update");
    snprintf(model.activity_history[8].action, sizeof(model.activity_history[8].action), "emergency_disabled");
    snprintf(model.activity_history[9].action, sizeof(model.activity_history[9].action), "control_resumed");
    model.activity_history_filter = 0; check_int(ptc_ui_activity_filtered_count(&model), 10, "filter 0 shows all");
    model.activity_history_filter = 1; check_int(ptc_ui_activity_filtered_count(&model), 5, "filter 1 shows control enforcement");
    model.activity_history_filter = 2; check_int(ptc_ui_activity_filtered_count(&model), 2, "filter 2 shows grants & buffer");
    model.activity_history_filter = 3; check_int(ptc_ui_activity_filtered_count(&model), 1, "filter 3 shows rule edits");
    model.activity_history_filter = 4; check_int(ptc_ui_activity_filtered_count(&model), 2, "filter 4 shows safety & protection");
    model.overlay = PTC_UI_OVERLAY_SHORTCUT_MANAGER;
    check_hit(hit_center(&model, ptc_ui_shortcut_prefix_rect(0)), PTC_UI_HIT_SHORTCUT_DISABLE, 0, "shortcut prefix 0 disables custom");
    check_hit(hit_center(&model, ptc_ui_shortcut_prefix_rect(1)), PTC_UI_HIT_SHORTCUT_PREFIX, 1, "shortcut prefix 1 selects L+R");
    check_hit(hit_center(&model, ptc_ui_shortcut_prefix_rect(2)), PTC_UI_HIT_SHORTCUT_PREFIX, 2, "shortcut prefix 2 selects ZL+ZR");
    model.overlay = PTC_UI_OVERLAY_SUPPORT_GUIDE;
    for (int s = 0; s < 4; ++s) {
        check_hit(hit_center(&model, ptc_ui_support_guide_step_rect(s)), PTC_UI_HIT_SUPPORT_GUIDE_STEP, s, "support guide step pill is touchable");
    }
    check_hit(hit_center(&model, ptc_ui_support_guide_refresh_rect()), PTC_UI_HIT_PARENT_REFRESH, 0, "support guide refresh button is touchable");
    model.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
    model.activity_overlay_tab = 1;
    check_hit(hit_center(&model, ptc_ui_settings_page_primary_rect()),
        PTC_UI_HIT_OVERLAY_CONFIRM, 0, "family activity clear button is touchable");
    check_hit(hit_center(&model, ptc_ui_settings_page_back_rect()),
        PTC_UI_HIT_OVERLAY_CANCEL, 0, "family activity back button is touchable");
}

static void test_home_redesign(void)
{
    PtcUiModel model;
    char text[128];
    const PtcUiOperation expected[] = {PTC_UI_OPERATION_SET_TODAY_LIMIT,
        PTC_UI_OPERATION_ADD_TODAY_MINUTES, PTC_UI_OPERATION_DISABLE_TODAY_LIMIT,
        PTC_UI_OPERATION_RESTORE_TODAY_POLICY, PTC_UI_OPERATION_SKIP_BEDTIME,
        PTC_UI_OPERATION_NONE, PTC_UI_OPERATION_SKIP_EYE_CARE, PTC_UI_OPERATION_WAIVE_DOCK};
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_TODAY;
    check_hit(hit_center(&model, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0, "parent today header language switcher");
    const PtcUiRect quota_group = {480, 176, 764, 230};
    const PtcUiRect other_group = {480, 416, 764, 212};
    check_true(!rects_overlap(quota_group, other_group) &&
               !rects_overlap(quota_group, ptc_ui_home_summary_rect(true)) &&
               !rects_overlap(other_group, ptc_ui_home_summary_rect(true)),
               "today section backgrounds do not overlap each other or the summary");
    check_int(ptc_ui_parent_action_count(PTC_UI_PARENT_TODAY), 8, "today has eight actions");
    PtcUiRect quick = ptc_ui_today_card_rect(1);
    check_true(quick.x == 492 && quick.y == 204 && quick.w == 740 && quick.h == 90,
               "I01 quick row keeps the today action bounds");
    check_true(!ptc_ui_today_quick_add_rect(-1).w && !ptc_ui_today_quick_add_rect(4).w,
               "I01 invalid option has no target");
    for (int option = 0; option < 4; ++option) {
        PtcUiRect r = ptc_ui_today_quick_add_rect(option);
        check_true(r.x == quick.x + option * 187 && r.y == quick.y && r.w == 179 && r.h == 90,
                   "I01 options fill the row with eight-pixel gaps");
        int x = r.x + r.w / 2, y = r.y + r.h / 2;
        int points[][2] = {{x,y}, {r.x,y}, {r.x+r.w-1,y}, {x,r.y}, {x,r.y+r.h-1}};
        for (int p = 0; p < 5; ++p)
            check_hit(ptc_ui_hit_test(&model, points[p][0], points[p][1]), PTC_UI_HIT_QUICK_ADD_OPTION,
                      option, "I01 center and all inside edges select the visible option");
        for (int gap = 0; gap < 8 && option < 3; ++gap)
            check_hit(ptc_ui_hit_test(&model, r.x + r.w + gap, y), PTC_UI_HIT_NONE, 0, "I01 gap is inert");
        model.selected_index = 1;
        model.today_quick_add_option = option;
        ptc_ui_move_parent_selection(&model, 0, -1);
        check_true(model.header_language_focused, "I01 quick row reaches language");
        ptc_ui_move_parent_selection(&model, 0, 1);
        check_true(!model.header_language_focused && model.selected_index == 1 && model.today_quick_add_option == option,
                   "I01 language returns to the same option");
        ptc_ui_move_parent_selection(&model, 0, 1);
        int below = option < 2 ? 0 : option;
        check_int(model.selected_index, below, "I01 down follows the quota column");
        ptc_ui_move_parent_selection(&model, 0, -1);
        check_true(model.selected_index == 1 && model.today_quick_add_option == below,
                   "I01 up returns to the corresponding preset");
    }
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.today_quick_add_option, 3, "I01 right stops at custom");
    for (int i = 2; i >= 0; --i) {
        ptc_ui_move_parent_selection(&model, -1, 0);
        check_int(model.today_quick_add_option, i, "I01 left changes exactly one option");
    }
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 8, "I01 left exits to the first guardian");
    check_true(quick.w > ptc_ui_today_card_rect(0).w * 2 && quick.y < ptc_ui_today_card_rect(0).y,
               "quick add occupies the full first row above the three quota lifecycle actions");
    for (int i = 0; i < 11; ++i) {
        for (int direction = 0; direction < 4; ++direction) {
            model.selected_index = i; model.parent_footer_focused = false;
            ptc_ui_move_parent_selection(&model, direction < 2 ? (direction == 0 ? -1 : 1) : 0,
                direction >= 2 ? (direction == 2 ? -1 : 1) : 0);
            check_true(model.selected_index >= 0 && model.selected_index < 11, "today focus stays in action and guardian targets");
        }
    }
    model.selected_index = 1; model.parent_footer_focused = false;
    model.today_quick_add_option = 0;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 0, "quick-add down reaches the quota lifecycle row");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 2, "quota right reaches unlimited on the same row");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 3, "unlimited right reaches clear on the same row");
    model.selected_index = 6;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 4, "eye skip right reaches bedtime skip");
    model.selected_index = 0;

    for (int i = 0; i < 8; ++i) {
        PtcUiRect rect = ptc_ui_today_card_rect(i);
        PtcUiRect group = i < 4 ? quota_group : other_group;
        if (i == 6) {
            model.status_loaded = true;
            model.status_updated_at = 1000;
            model.eye_care_policy.enabled = true;
            snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "resting");
            model.eye_care_break_id = 123;
            model.eye_care_rest_remaining_seconds = 90;
        }
        if (i == 7) {
            model.status_loaded = model.dock_available = true;
            model.status_updated_at = 1000;
            model.dock_policy.undocked_limit_enabled = true;
        }
        check_int(ptc_ui_today_operation(i), expected[i], "today card maps to its named operation");
        check_hit(i >= 6 ? ptc_ui_hit_test_at(&model, rect.x + rect.w / 2,
                      rect.y + rect.h / 2, 1000) : hit_center(&model, rect),
                  i == 1 ? PTC_UI_HIT_NONE : PTC_UI_HIT_PARENT_CARD, i == 1 ? 0 : i,
                  "today hit matches render position including the center gap");
        check_true(rect.h == (i < 4 ? 90 : 82) &&
                   rect.x >= group.x && rect.x + rect.w <= group.x + group.w &&
                   rect.y >= group.y + 24 && rect.y + rect.h <= group.y + group.h &&
                   !rects_overlap(rect, ptc_ui_home_summary_rect(true)),
                   "today cards fit below their section headings and stay clear of the summary");
        check_true(rect.y + rect.h < ptc_ui_notice_rect().y,
                   "every today card leaves room above the status capsule");
        for (int j = i + 1; j < 8; ++j)
            check_true(!rects_overlap(rect, ptc_ui_today_card_rect(j)), "today cards do not overlap");
        model.disable_flag_present = true;
        check_hit(i >= 6 ? ptc_ui_hit_test_at(&model, rect.x + rect.w / 2,
                      rect.y + rect.h / 2, 1000) : hit_center(&model, rect),
                  i >= 6 ? PTC_UI_HIT_PARENT_CARD : PTC_UI_HIT_NONE, i >= 6 ? i : 0,
                  "disabled today actions retain eye care and TV recovery targets");
        model.disable_flag_present = false;
        if (i == 6) {
            model.status_loaded = false;
            model.status_updated_at = 0;
            model.eye_care_policy.enabled = false;
        }
        if (i == 7) {
            model.status_loaded = model.dock_available = false;
            model.status_updated_at = 0;
            model.dock_policy.undocked_limit_enabled = false;
        }
    }
    {
        PtcUiModel state = model;
        const char *reason;
        state.status_loaded = true;
        state.status_updated_at = 1000;
        state.unrestricted_today = 1;
        reason = ptc_ui_today_action_unavailable_reason(&state, 1, 1000);
        check_true(reason && strstr(reason, "不限时") != NULL,
                   "unlimited day explains why quick add is unavailable");
        state.unrestricted_today = 0;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 1, state.status_updated_at) == NULL,
                   "limited day keeps quick add available");

        reason = ptc_ui_today_action_unavailable_reason(&state, 4, 1000);
        check_true(reason && strstr(reason, "已关闭") != NULL,
                   "closed play-block plan explains why skip is unavailable");
        state.school_policy.enabled = true;
        state.parent_page = PTC_UI_PARENT_TODAY;
        reason = ptc_ui_today_action_unavailable_reason(&state, 4, 1000);
        check_true(reason && strstr(reason, "暂无可跳过") != NULL,
                   "enabled school schedule without a window explains why skip is unavailable");
        state.school_status.current.active = true;
        state.school_status.current.window_instance_id = 77;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 4, 1000) == NULL,
                   "active school window enables today block-skip action");
        state.school_status.current.active = false;
        state.school_status.next.active = true;
        state.school_status.next.window_instance_id = 78;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 4, 1000) == NULL,
                   "upcoming school window enables today block-skip action");
        state.school_status.next.active = false;
        state.school_policy.enabled = false;
        state.bedtime_policy.enabled = true;
        reason = ptc_ui_today_action_unavailable_reason(&state, 4, 1000);
        check_true(reason && strstr(reason, "没有可跳过") != NULL,
                   "enabled plan without a window explains why skip is unavailable");
        state.bedtime_next_available = true;
        state.bedtime_next_window_instance_id = 42;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 4, state.status_updated_at) == NULL,
                   "upcoming bedtime window enables skip");
        state.bedtime_skipped_window_available = true;
        state.bedtime_skipped_window_instance_id = 41;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 4, 1000) == NULL,
                   "previous skipped window does not disable the next window");
        state.bedtime_skipped_window_instance_id = 42;
        reason = ptc_ui_today_action_unavailable_reason(&state, 4, 1000);
        check_true(reason && strstr(reason, "已跳过") != NULL,
                   "the same upcoming window cannot be skipped twice");
        state.bedtime_skipped_window_available = false;
        state.bedtime_next_available = false;
        state.bedtime_active = true;
        state.bedtime_window_instance_id = 42;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 4, state.status_updated_at) == NULL,
                   "active unskipped bedtime window enables skip");
        state.bedtime_skipped = true;
        reason = ptc_ui_today_action_unavailable_reason(&state, 4, 1000);
        check_true(reason && strstr(reason, "已跳过") != NULL,
                   "skipped bedtime window cannot be skipped twice");
        check_true(ptc_ui_today_action_unavailable_reason(&state, 1, 1121) == NULL &&
                   ptc_ui_today_action_unavailable_reason(&state, 4, 1121) == NULL,
                   "stale state defers unavailable decisions until refresh");

        state.bedtime_active = false;
        state.bedtime_skipped = false;
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1000);
        check_true(reason && strstr(reason, "已关闭") != NULL,
            "eye care skip explains disabled policy");
        state.eye_care_policy.enabled = true;
        state.eye_care_policy.play_minutes = 40;
        state.eye_care_used_minutes = 12;
        snprintf(state.eye_care_phase, sizeof(state.eye_care_phase), "playing");
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1000);
        check_true(reason && strstr(reason, "不在护眼休息") != NULL,
            "eye care skip is unavailable while playing");
        ptc_ui_format_eye_care_cycle(&state, 1000, text, sizeof(text));
        check_true(strstr(text, "28") != NULL && strstr(text, "约") != NULL,
            "playing preview uses minute precision without a fabricated seconds timer");
        ptc_ui_format_eye_care_cycle(&state, 1121, text, sizeof(text));
        check_true(strstr(text, "28") != NULL && !ptc_ui_status_is_fresh(&state, 1121),
            "stale play countdown retains last observed minutes without authorizing writes");
        ptc_ui_format_eye_care_cycle(&state, 1000 + 86400, text, sizeof(text));
        check_true(strcmp(text, ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH)) == 0,
            "previous-day play countdown requires a new snapshot");
        snprintf(state.eye_care_phase, sizeof(state.eye_care_phase), "resting");
        state.eye_care_break_id = 99;
        state.eye_care_rest_remaining_seconds = 90;
        state.eye_care_policy.rest_minutes = 10;
        state.blocked_today = 1;
        state.restricted_now = 1;
        state.remaining_available = true;
        state.remaining_minutes = 0;
        state.daily_restriction_active = false;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 6, 1001) == NULL,
            "eye care PCTL block does not disable the current break skip");
        ptc_ui_format_today_mode(&state, text, sizeof(text));
        check_true(strstr(text, "护眼") != NULL && strstr(text, "禁止游玩") == NULL,
            "today mode distinguishes an eye care break from a daily block");
        ptc_ui_format_parent_status_summary(&state, 1001, text, sizeof(text));
        check_true(strstr(text, "休息") != NULL && strstr(text, "额度") == NULL,
            "today detail summary shows eye care countdown instead of exhausted quota");
        ptc_ui_format_home_remaining(&state, 1001, text, sizeof(text));
        check_true(strstr(text, "护眼") != NULL && strstr(text, "禁止游玩") == NULL,
            "left preview names the eye care break");
        {
            PtcUiTimeProjection header;
            PtcUiNoticeProjection notice;
            state.view = PTC_UI_PARENT;
            ptc_ui_project_time_status(&state, 1001, &header);
            check_true(strstr(header.remaining_text, "护眼") != NULL &&
                !header.progress_available,
                "persistent header does not show the temporary PCTL zero as daily quota");
            ptc_ui_project_notice(&state, &notice);
            check_true(strstr(notice.summary, "护眼") != NULL &&
                strstr(notice.details, "独立周期") != NULL,
                "X details explain the eye care restriction instead of exhausted quota");
        }
        state.daily_restriction_active = true;
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1001);
        check_true(reason && strstr(reason, "每日额度") != NULL,
            "real daily restriction still prevents eye care skip");
        state.daily_restriction_active = false;
        ptc_ui_format_eye_care_cycle(&state, 1001, text, sizeof(text));
        check_true(strstr(text, "1:29") != NULL,
            "resting preview counts down elapsed seconds");
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1090);
        ptc_ui_format_eye_care_cycle(&state, 1090, text, sizeof(text));
        check_true(reason && strstr(reason, "刷新") != NULL && strstr(text, "刷新") != NULL,
            "expired eye care countdown requires refresh and blocks skip");
        state.disable_flag_present = true;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 6, 1090) == NULL,
            "protected expired break retains parent recovery action");
        state.view = PTC_UI_PARENT;
        state.parent_page = PTC_UI_PARENT_TODAY;
        {
            PtcUiRect rect = ptc_ui_today_card_rect(6);
            check_hit(ptc_ui_hit_test_at(&state, rect.x + rect.w / 2, rect.y + rect.h / 2, 1090),
                PTC_UI_HIT_PARENT_CARD, 6,
                "protected expired break remains touchable");
        }
        state.disable_flag_present = false;
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1121);
        check_true(reason && strstr(reason, "刷新") != NULL,
            "stale eye care state cannot submit a skip");
        state.status_updated_at = 1100;
        state.bedtime_active = true;
        reason = ptc_ui_today_action_unavailable_reason(&state, 6, 1101);
        check_true(reason && strstr(reason, "就寝") != NULL,
            "bedtime takes precedence over eye care skip");
        state.bedtime_active = false;
        snprintf(state.eye_care_phase, sizeof(state.eye_care_phase), "paused");
        ptc_ui_format_eye_care_cycle(&state, 1101, text, sizeof(text));
        check_true(strstr(text, "暂停") != NULL, "paused eye care phase is explicit");
        snprintf(state.eye_care_phase, sizeof(state.eye_care_phase), "unknown");
        ptc_ui_format_eye_care_cycle(&state, 1101, text, sizeof(text));
        check_true(strstr(text, "未知") != NULL, "unknown eye care reading is explicit");
    }
    {
        const int counts[] = {7, 4, 5, 6};
        for (int group = 0; group < 4; ++group) {
            for (int index = 0; index < counts[group]; ++index) {
                PtcUiRect rect = group == 0 ? ptc_ui_plan_card_rect(index) :
                    (group == 3 ? ptc_ui_support_card_rect(index) : ptc_ui_parent_card_rect(index));
                check_true(rect.h == (group == 0 && index >= 3 ? 90 : 120) && rect.y + rect.h < ptc_ui_notice_rect().y,
                           "every top-level action card uses the compact height and clears the status capsule");
                for (int next = index + 1; next < counts[group]; ++next) {
                    PtcUiRect other = group == 0 ? ptc_ui_plan_card_rect(next) :
                        (group == 3 ? ptc_ui_support_card_rect(next) : ptc_ui_parent_card_rect(next));
                    check_true(!rects_overlap(rect, other), "top-level action cards keep separate hit areas");
                }
            }
        }
        for (int index = 0; index < 6; ++index) {
            PtcUiRect rect = ptc_ui_settings_card_rect(index);
            check_true(rect.w == 248 && rect.h == 152 && rect.y + rect.h <= 568 &&
                       rect.y + rect.h < ptc_ui_notice_rect().y,
                       "settings cards use Scheme A 2x3 geometry and clear quick strip and status capsule");
            for (int next = index + 1; next < 6; ++next) {
                PtcUiRect other = ptc_ui_settings_card_rect(next);
                check_true(!rects_overlap(rect, other), "settings action cards keep separate hit areas");
            }
        }
    }
    check_int(ptc_ui_today_operation(-1), PTC_UI_OPERATION_NONE, "invalid action cannot dispatch");
    check_int(ptc_ui_today_operation(4), PTC_UI_OPERATION_SKIP_BEDTIME, "fifth action dispatches bedtime skip");
    check_int(ptc_ui_today_operation(5), PTC_UI_OPERATION_NONE, "buffer status card does not dispatch a write");
    check_int(ptc_ui_today_operation(6), PTC_UI_OPERATION_SKIP_EYE_CARE, "seventh action dispatches eye care skip");
    check_int(ptc_ui_today_operation(7), PTC_UI_OPERATION_WAIVE_DOCK, "eighth action dispatches TV waiver");
    check_int(ptc_ui_today_operation(8), PTC_UI_OPERATION_NONE, "out of range action cannot dispatch");
    {
        PtcUiModel state = model;
        PtcUiRect rect = ptc_ui_today_card_rect(7);
        state.status_loaded = state.dock_available = true;
        state.status_updated_at = 1000;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 7, 1000) != NULL,
            "TV waiver explains disabled policy");
        state.dock_policy.force_docked = true;
        state.disable_flag_present = true;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 7, 1000) == NULL,
            "TV recovery remains available with disable flag");
        check_hit(ptc_ui_hit_test_at(&state, rect.x + rect.w / 2, rect.y + rect.h / 2, 1000),
            PTC_UI_HIT_PARENT_CARD, 7, "TV recovery is touchable with disable flag");
        state.dock_waived_today = true;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 7, 1000) != NULL,
            "TV waiver cannot be repeated after success");
        check_hit(ptc_ui_hit_test_at(&state, rect.x + rect.w / 2, rect.y + rect.h / 2, 1000),
            PTC_UI_HIT_NONE, 0, "already waived TV card has no active hit target");
        state.dock_waived_today = false;
        state.dock_policy.force_docked = false;
        state.dock_policy.undocked_limit_enabled = true;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 7, 1120) == NULL &&
            ptc_ui_today_action_unavailable_reason(&state, 7, 1121) != NULL,
            "TV waiver requires fresh status within the shared boundary");
        state.dock_available = false;
        check_true(ptc_ui_today_action_unavailable_reason(&state, 7, 1000) != NULL,
            "TV waiver rejects missing dock status");
    }
    model.selected_index = 6;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_true(!model.parent_footer_focused && model.selected_index == 4,
        "right from eye care reaches bedtime skip on the same row");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 6, "left from bedtime returns to eye care skip");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 5, "down from eye care reaches buffer in the same column");
    model.selected_index = 4;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 7, "down from bedtime reaches TV waiver in the same column");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 4, "up from TV waiver returns to bedtime");
    ptc_ui_move_parent_selection(&model, 0, 1);
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 5, "left from TV waiver reaches buffer");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 7, "right from buffer reaches TV waiver");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused && model.parent_content_selection == 7, "footer remembers TV waiver card");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(!model.parent_footer_focused && model.selected_index == 7, "up restores TV waiver focus");
    model.selected_index = 6;
    snprintf(model.message, sizeof(model.message), "keep result");
    for (int parent = 0; parent <= 1; ++parent) {
        model.view = parent ? PTC_UI_PARENT : PTC_UI_CHILD;
        check_hit(hit_center(&model, ptc_ui_home_details_rect(parent)), PTC_UI_HIT_HOME_DETAILS, 0, "details touch entry");
        if (parent) {
            check_hit(hit_center(&model, ptc_ui_home_rules_rect()), PTC_UI_HIT_NONE, 0, "rule source badge is informational");
            check_hit(hit_center(&model, ptc_ui_today_quota_card_rect()), PTC_UI_HIT_NONE, 0, "quota card is read-only telemetry");
        }
        check_true(ptc_ui_open_home_details(&model), "details open without a request");
        check_hit(hit_center(&model, ptc_ui_child_submit_rect()), PTC_UI_HIT_NONE, 0, "details block underlying input");
        check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_NONE, 0, "details have no hidden confirm action");
        check_hit(hit_center(&model, ptc_ui_home_details_action_rect(&model, 2)), PTC_UI_HIT_HOME_DETAILS_ACTION, 2, "details return is touchable");
        check_true(ptc_ui_cancel_overlay(&model) && model.selected_index == 6 && strcmp(model.message, "keep result") == 0,
            "details close preserves focus and result");
    }
    model.waiting = true;
    check_true(!ptc_ui_open_home_details(&model), "pending requests cannot be displaced by details");
    model.waiting = false;
    ptc_ui_format_home_remaining(&model, 1000, text, sizeof(text));
    check_true(strcmp(text, "等待刷新") == 0, "unloaded remaining is not zero");
    model.status_loaded = true;
    ptc_ui_mark_status_updated(&model, 1000);
    model.remaining_available = true;
    model.remaining_minutes = 1440;
    ptc_ui_format_home_remaining(&model, 1001, text, sizeof(text));
    check_true(strcmp(text, "1440 分钟") == 0, "maximum remaining is shown");
    ptc_ui_format_home_remaining(&model, 1121, text, sizeof(text));
    check_true(strcmp(text, "状态待确认") == 0, "stale remaining is not advertised as current");
    model.remaining_minutes = 0;
    ptc_ui_format_home_remaining(&model, 1001, text, sizeof(text));
    check_true(strcmp(text, "0 分钟") == 0 && ptc_ui_home_notice_expanded(&model), "zero shows expanded guidance");
    model.remaining_available = false;
    ptc_ui_format_home_remaining(&model, 1001, text, sizeof(text));
    check_true(strcmp(text, "暂不可用") == 0, "missing remaining is not guessed");
    model.unrestricted_today = 1;
    ptc_ui_format_home_remaining(&model, 1001, text, sizeof(text));
    check_true(strcmp(text, "不限时") == 0, "unlimited remains explicit");
    model.unrestricted_today = 0;
    model.temporary_unlocked_available = true;
    model.temporary_unlocked = true;
    check_true(ptc_ui_home_notice_expanded(&model), "temporary unlock is persistently visible");
    model.temporary_unlocked = false;
    snprintf(model.result_status, sizeof(model.result_status), "error");
    check_true(ptc_ui_home_notice_expanded(&model), "failure is expanded");
    ptc_ui_format_home_remaining(&model, 1001, text, sizeof(text));
    check_true(strcmp(text, "状态待确认") == 0, "transport errors do not present cached remaining as live");
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    check_true(!ptc_ui_home_notice_expanded(&model), "ordinary success is compact");
    ptc_ui_format_home_total(&model, text, sizeof(text));
    check_true(strcmp(text, "今日总额度  暂不可用") == 0, "missing total is not inferred");
    model.forecast_available = true;
    model.day_index = model.forecast[0].day_index = 2380;
    model.forecast[0].mode = PTC_RULE_MODE_LIMIT;
    model.forecast[0].minutes = 120;
    ptc_ui_format_home_total(&model, text, sizeof(text));
    check_true(strcmp(text, "今日总额度  120 分钟") == 0, "total uses current backend forecast");
    model.view = PTC_UI_CHILD;
    model.disable_flag_present = true;
    check_hit(hit_center(&model, ptc_ui_child_footer_rect(0)), PTC_UI_HIT_NONE, 0, "footer cannot bypass disabled redemption");
    check_hit(hit_center(&model, ptc_ui_child_refresh_rect()), PTC_UI_HIT_CHILD_REFRESH, 0, "disabled control can still refresh");
    child_claim_fixture(&model);
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "disabled control cannot claim cached buffer");
    model.disable_flag_present = false;
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_CHILD_BUFFER, 0, "available buffer stays one step away");
    model.waiting = true;
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "pending buffer cannot be resubmitted");
    model.waiting = false;
    model.daily_buffer_available = false;
    model.daily_buffer_claimed = true;
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "claimed buffer is read only");
    model.daily_buffer_claimed = false;
    model.daily_buffer_minutes = 0;
    check_hit(child_hit(&model, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "closed buffer is read only");
    ptc_ui_mark_status_updated(&model, 1000);
}

static void test_redemption_failure_next_steps(void)
{
    PtcUiModel model = {0};
    const int codes[] = {206, 205, 203, 208, 501, 312, 999};
    const char *steps[] = {"另一枚代码", "主机日期", "核对 8 位数字", "稍候", "SD 卡空间", "支持与恢复", "支持与恢复"};
    char json[8192];
    PtcResultState state;
    ptc_result_state_default(&state, 2380);
    for (unsigned i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        check_true(ptc_result_error_json(json, sizeof(json), "failed-code", "offline_code",
            "release", false, (PtcErrorCode)codes[i], &state, 1000) == 0, "build backend failure fixture");
        check_true(ptc_ui_apply_result_json(&model, json), "restored failure result parses");
        check_true(strstr(ptc_ui_code_failure_guidance(model.error_code), steps[i]) != NULL,
            "failure next step follows the backend error");
        model.view = PTC_UI_CHILD;
        model.overlay = PTC_UI_OVERLAY_CODE_RESULT;
        model.code_result_failed = true;
        check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
            "each failure keeps a reachable return action");
        ptc_ui_cancel_overlay(&model);
        check_int(model.view, PTC_UI_CHILD, "failure returns to child area");
    }
}

static void test_visual_action_boundaries(void)
{
    PtcUiModel model = {0};
    PtcUiRect keypad = ptc_ui_dialog_rect(620, 700);
    check_true(keypad.y >= 10 && keypad.y + keypad.h <= 710,
               "tall keypad leaves a visible margin at both screen edges");
    model.overlay = PTC_UI_OVERLAY_NUMPAD;
    model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
    check_hit(hit_center(&model, ptc_ui_numpad_key_rect(0)), PTC_UI_HIT_NUMPAD_KEY, 0,
              "repositioned keypad drawing and touch targets share the dialog origin");
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.view = PTC_UI_CHILD;
    PtcUiRect code = ptc_ui_child_submit_rect();
    PtcUiRect summary = ptc_ui_home_summary_rect(false);
    check_int(summary.w, 1184, "child dual-hero board uses the full content width");
    check_int(code.x, summary.x, "child action row starts flush with the hero left edge");
    check_int(code.h, 48, "child action row uses a compact single-row height");
    check_int(ptc_ui_child_buffer_rect().h, code.h, "child actions share one single-row height");
    check_int(ptc_ui_home_details_rect(false).h, code.h, "child details action shares the single-row height");
    check_true(summary.y + summary.h < code.y,
               "child dual-hero area and bottom action row keep a visible vertical gap");
    check_hit(ptc_ui_hit_test(&model, code.x + 1, code.y + code.h / 2),
              PTC_UI_HIT_CHILD_SUBMIT_CODE, 0, "primary action inner edge is touchable");
    check_hit(ptc_ui_hit_test(&model, code.x - 1, code.y + code.h / 2),
              PTC_UI_HIT_NONE, 0, "space beside primary action is not touchable");
    check_true(!rects_overlap(code, ptc_ui_child_buffer_rect()) &&
               !rects_overlap(ptc_ui_child_buffer_rect(), ptc_ui_home_details_rect(false)) &&
               !rects_overlap(ptc_ui_home_details_rect(false), ptc_ui_child_status_rect()),
               "child primary, secondary, detail and parent actions do not overlap");
    /* Full-width dual-hero (today projection + 7-day calendar) stacked above a
     * subtle single-row action bar ending at y=644 above the footer. */
    {
        PtcUiRect hero = ptc_ui_child_hero_rect();
        PtcUiRect forecast = ptc_ui_child_forecast_rect();
        PtcUiRect status = ptc_ui_child_status_rect();
        PtcUiRect buffer = ptc_ui_child_buffer_rect();
        PtcUiRect details = ptc_ui_home_details_rect(false);
        int bottom = status.y + status.h;
        check_true(hero.x == forecast.x && hero.w == forecast.w &&
                   hero.y + hero.h + 12 == forecast.y,
                   "child hero and 7-day forecast share full width and keep a 12px gap");
        check_true(forecast.y + forecast.h + 12 == code.y && bottom == 644 &&
                   bottom < ptc_ui_child_footer_rect(1).y,
                   "child action row sits 12px below forecast and ends at 644 above footer");
        check_true(code.y == buffer.y && buffer.y == details.y && details.y == status.y &&
                   buffer.x - (code.x + code.w) == 12 &&
                   details.x - (buffer.x + buffer.w) == 12 &&
                   details.x + details.w < status.x,
                   "child bottom action row aligns horizontally with clean spacing");
        check_true(status.x + status.w == hero.x + hero.w && status.h == code.h,
                   "child parent entry aligns flush with the hero right edge");
    }
    /* 孩子区使用详情多一条导读条：正文整体下移，但底部按钮底边与家长区一致，
     * 避免触控命中和视觉下沿出现两套坐标。 */
    {
        PtcUiRect guide = ptc_ui_home_details_guide_rect();
        check_true(guide.x == 40 && guide.w == 1200 && guide.y + guide.h <= 144,
                   "child details guide sits between the page title and the first card row");
        PtcUiModel child_details = {0};
        child_details.view = PTC_UI_CHILD;
        child_details.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
        child_details.home_details_page = 0;
        PtcUiRect child_btn = ptc_ui_home_details_action_rect(&child_details, 0);
        PtcUiModel parent_details = child_details;
        parent_details.view = PTC_UI_PARENT;
        PtcUiRect parent_btn = ptc_ui_home_details_action_rect(&parent_details, 0);
        check_true(child_btn.y >= guide.y + guide.h && child_btn.y + child_btn.h <= 616,
                   "child details decision entry starts below the guide and stays on the page");
        check_true(child_btn.y + child_btn.h == parent_btn.y + parent_btn.h,
                   "child and parent details decision entries share one bottom edge");
        check_int(child_btn.x, parent_btn.x, "child details decision entry keeps the parent column");
        check_int(child_btn.w, parent_btn.w, "child details decision entry keeps the parent width");
        for (int view = 0; view < 2; ++view) {
            PtcUiModel *details = view ? &parent_details : &child_details;
            for (int panel = 0; panel < 5; ++panel) {
                PtcUiRect rect = ptc_ui_today_details_panel_rect(details, panel);
                check_true(rect.x >= 40 && rect.x + rect.w <= 1240 &&
                           rect.y >= (view ? 72 : guide.y + guide.h) && rect.y + rect.h <= 616,
                           "today A panels stay between title/guide and footer");
                check_true(!rects_overlap(rect, ptc_ui_home_details_action_rect(details, 0)),
                           "today A rules entry stays outside all panels");
                for (int other = panel + 1; other < 5; ++other)
                    check_true(!rects_overlap(rect, ptc_ui_today_details_panel_rect(details, other)),
                               "today A separates status, schedule, estimate and balance");
            }
            PtcUiRect prediction = ptc_ui_today_details_panel_rect(details, 2);
            for (int event = 0; event < 3; ++event) {
                PtcUiRect rect = ptc_ui_today_details_event_rect(details, event);
                check_true(rect.x >= prediction.x + 20 && rect.x + rect.w <= prediction.x + prediction.w - 20 &&
                           rect.y >= prediction.y + 108 && rect.y + rect.h <= prediction.y + prediction.h - 48,
                           "event labels stay below the rail and above the estimate note");
                for (int other = event + 1; other < 3; ++other)
                    check_true(!rects_overlap(rect, ptc_ui_today_details_event_rect(details, other)),
                               "dense event labels have separate measured cells");
            }
        }
    }
    model.waiting = true;
    check_hit(hit_center(&model, code), PTC_UI_HIT_NONE, 0, "syncing primary action remains blocked");
    model.waiting = false;
    model.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
    check_true(hit_center(&model, code).kind != PTC_UI_HIT_CHILD_SUBMIT_CODE,
               "details modal does not activate the primary action behind it");
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.view = PTC_UI_PARENT;
    for (int i = 0; i < 4; ++i) {
        PtcUiRect action = ptc_ui_today_card_rect(i);
        check_true(action.x >= 0 && action.y >= 0 && action.x + action.w <= 1280 && action.y + action.h < 520,
                   "today actions remain above the feedback area and within the screen");
        if (i == 1) check_hit(hit_center(&model, ptc_ui_today_quick_add_rect(0)),
                              PTC_UI_HIT_QUICK_ADD_OPTION, 0, "quick action is reachable");
        else check_hit(hit_center(&model, action), PTC_UI_HIT_PARENT_CARD, i, "each visual today action is reachable");
        for (int j = i + 1; j < 4; ++j)
            check_true(!rects_overlap(action, ptc_ui_today_card_rect(j)), "today action targets remain separated");
    }
    model.disable_flag_present = true;
    check_hit(hit_center(&model, ptc_ui_today_card_rect(0)), PTC_UI_HIT_NONE, 0,
              "primary styling never enables control while disabled");
    PtcUiRect parent_summary = ptc_ui_home_summary_rect(true);
    PtcUiRect parent_rules = ptc_ui_home_rules_rect();
    check_true(parent_rules.x >= parent_summary.x &&
               parent_rules.y >= parent_summary.y &&
               parent_rules.x + parent_rules.w <= parent_summary.x + parent_summary.w &&
               parent_rules.y + parent_rules.h <= parent_summary.y + parent_summary.h,
               "parent rules action remains strictly contained within summary card");
    PtcUiRect parent_details = ptc_ui_parent_footer_details_rect();
    check_true(parent_details.y == 664 && parent_details.h == 44,
               "parent footer details action sits on the footer baseline");
}

static void test_grant_flow_polish(void)
{
    PtcUiModel model = {0};
    char text[128];
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.remaining_available = true;
    model.remaining_minutes = 10;
    for (int age = 0; age <= 120; ++age)
        check_true(ptc_ui_status_is_fresh(&model, 1000 + age), "status remains fresh through 120 seconds");
    check_true(!ptc_ui_status_is_fresh(&model, 1121), "121 seconds is stale");
    check_true(!ptc_ui_status_is_fresh(&model, 999), "clock rollback is not fresh");
    ptc_ui_format_status_age(&model, 1121, text, sizeof(text));
    check_true(strcmp(text, "状态待确认，请刷新") == 0, "stale status gives next step");
    model.error_code = 301;
    check_true(!ptc_ui_status_is_fresh(&model, 1001), "failed refresh does not revive cached status");
    model.error_code = 0;
    snprintf(model.result_status, sizeof(model.result_status), "error");
    check_true(!ptc_ui_status_is_fresh(&model, 1001), "error result without code is not fresh");
    model.result_status[0] = '\0';
    model.status_updated_at = 0;
    check_true(!ptc_ui_status_is_fresh(&model, 1001), "missing timestamp is not fresh");
    ptc_ui_format_code("12345678", text, sizeof(text));
    check_true(strcmp(text, "1234 5678") == 0, "eight digits grouped four by four");
    ptc_ui_format_code("12345", text, sizeof(text));
    check_true(strcmp(text, "1234 5___") == 0, "partial entry keeps four-digit grouping");
    ptc_ui_format_code(NULL, text, sizeof(text));
    check_true(strcmp(text, "____ ____") == 0, "empty code has eight slots");
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.grant_hub_mode = 2;
    model.selected_index = 6;
    model.grant_has_code = true;
    model.grant_issued_minutes = 20;
    model.grant_minutes = 60;
    snprintf(model.grant_code, sizeof(model.grant_code), "12345678");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 5,
        "shared duration field is reachable by controller");
    check_hit(hit_center(&model, ptc_ui_grant_adjust_rect(0)), PTC_UI_HIT_GRANT_ADJUST, 0,
        "shared duration field is reachable by touch");
    for (int i = 1; i <= PTC_UI_GRANT_LOCAL_ADJUST_LAST; ++i)
        check_true(ptc_ui_grant_adjust_rect(i).w == 0 && ptc_ui_grant_adjust_rect(i).h == 0,
            "legacy adjustment touch targets are removed");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "down reaches generate");
    model.waiting = true;
    check_hit(hit_center(&model, ptc_ui_grant_generate_rect()), PTC_UI_HIT_NONE, 0, "refresh blocks overlapping generation");
    model.waiting = false;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused, "down reaches parent footer");
    model.parent_footer_focused = false;
    model.setup_completion_known = true;
    model.setup_wizard_completed = true;
    model.qr_code[0] = 21;
    ptc_ui_return_from_parent(&model);
    check_int(model.view, PTC_UI_CHILD, "return exits parent view");
    check_true(!ptc_ui_pairing_qr_visible(&model), "return from parent scrubs pairing QR");
    check_int(model.grant_issued_minutes, 20, "navigation preserves issued duration");
    check_true(strcmp(model.grant_code, "12345678") == 0, "navigation preserves issued code");
    model.code_completed_at = 2000;
    model.day_index = 2380;
    model.code_grant_minutes = 30;
    model.code_effective_add_minutes = 30;
    model.redemption_history_available = true;
    model.redemption_history_count = 1;
    model.redemption_history[0] = (PtcRedemptionHistoryRecord){
        .redeemed_at=2000, .day_index=2380, .grant_minutes=30, .effective_add_minutes=5,
        .remaining_after_available=true, .remaining_after_minutes=10};
    ptc_ui_match_redemption_result(&model);
    check_true(model.code_actual_add_available, "unique terminal history is available");
    check_int(model.code_actual_add_minutes, 5, "actual capped addition does not use preview or face value");
    model.code_result_pending = true;
    ptc_ui_match_redemption_result(&model);
    check_true(!model.code_actual_add_available, "pending never claims success");
    model.code_result_pending = false;
    model.code_result_failed = true;
    ptc_ui_match_redemption_result(&model);
    check_true(!model.code_actual_add_available, "failed redemption never claims addition");
    model.code_result_failed = false;
    model.redemption_history[1] = model.redemption_history[0];
    model.redemption_history_count = 2;
    ptc_ui_match_redemption_result(&model);
    check_true(!model.code_actual_add_available, "ambiguous same-second history is not guessed");
    model.redemption_history_count = 1;
    model.redemption_history[0].remaining_after_minutes = 11;
    ptc_ui_match_redemption_result(&model);
    check_true(!model.code_actual_add_available, "mismatching result snapshot is not guessed");
    model.redemption_history_available = false;
    ptc_ui_match_redemption_result(&model);
    check_true(!model.code_actual_add_available, "missing history never falls back to preview");
}

static void test_plan_polish(void)
{
    PtcUiModel model = {0};
    PtcUiPlanImpactProjection impact_projection;
    PtcRules rules;
    char text[512];
    char detail[512];
    ptc_rules_default(&rules);
    memcpy(model.current_week, rules.week, sizeof(rules.week));
    memcpy(model.draft_week, rules.week, sizeof(rules.week));
    model.status_loaded = model.played_minutes_available = true;
    model.status_updated_at = 1000;
    model.day_index = 2380;
    model.played_minutes = 20;
    model.draft_week[ptc_weekday_from_day_index(2380)].minutes = 90;
    ptc_ui_format_plan_impact(&model, PTC_UI_PLAN_WEEKLY, 1000, text, sizeof(text));
    check_true(strstr(text, "70 分钟") != NULL, "weekly draft computes remaining from consumption");
    model.scheduled_override = (PtcScheduledOverride){true, 2380, 2381, {PTC_RULE_MODE_LIMIT, 45}};
    model.draft_scheduled_override = model.scheduled_override;
    check_int(ptc_ui_plan_rule(&model, PTC_UI_PLAN_WEEKLY).source, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
              "scheduled plan overrides weekly preview");
    ptc_ui_format_plan_impact(&model, PTC_UI_PLAN_WEEKLY, 1000, text, sizeof(text));
    check_true(strstr(text, "今天不变") && strstr(text, "指定日期额度"), "covered weekly edit does not promise a change today");
    model.holiday_enabled = model.draft_holiday_enabled = true;
    model.holiday_rule = rules.holiday_rule;
    model.makeup_workday_rule = rules.makeup_workday_rule;
    model.draft_holiday_rule = (PtcDayRule){PTC_RULE_MODE_UNLIMITED, 0};
    check_int(ptc_ui_plan_rule(&model, PTC_UI_PLAN_HOLIDAY).source, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
              "scheduled plan also overrides holiday draft");
    snprintf(model.rule_source, sizeof(model.rule_source), "scheduled_override");
    ptc_ui_format_weekly_save_result(&model, text, sizeof(text), detail, sizeof(detail));
    check_true(strstr(text, "当前不变") && strstr(text, "指定日期额度"), "weekly success preserves scheduled explanation");
    ptc_ui_format_holiday_save_result(&model, text, sizeof(text), detail, sizeof(detail));
    check_true(strstr(text, "当前不变") && strstr(text, "指定日期额度"), "holiday success preserves scheduled explanation");
    model.today_override_present = true;
    model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 30};
    check_int(ptc_ui_plan_rule(&model, PTC_UI_PLAN_SCHEDULED).source, PTC_RULE_SOURCE_TODAY_OVERRIDE,
              "today override remains highest priority");
    check_int(ptc_ui_rule_after_today_restore(&model).source, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
              "restoring today reveals scheduled plan");
    model.today_override_present = false;
    model.draft_scheduled_override.rule.minutes = 10;
    ptc_ui_format_plan_impact(&model, PTC_UI_PLAN_SCHEDULED, 1000, text, sizeof(text));
    check_true(strstr(text, "还可玩 0 分钟") != NULL, "exhausted draft never shows negative remaining");
    ptc_ui_project_plan_impact(&model, PTC_UI_PLAN_SCHEDULED, true, 1000, &impact_projection);
    check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_EXHAUSTED,
              "exhausted plan change has a dedicated impact state");
    ptc_ui_format_plan_impact(&model, PTC_UI_PLAN_SCHEDULED, 1121, text, sizeof(text));
    check_true(strstr(text, "状态待确认") != NULL, "stale plan impact does not claim current balance");
    ptc_ui_project_plan_impact(&model, PTC_UI_PLAN_SCHEDULED, true, 1121, &impact_projection);
    check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_UNKNOWN,
              "stale plan change keeps its estimate unknown");
    {
        PtcUiModel projection_model = {0};
        uint8_t weekday;
        ptc_rules_default(&rules);
        projection_model.status_loaded = projection_model.played_minutes_available = true;
        projection_model.status_updated_at = 1000;
        projection_model.day_index = 2380;
        projection_model.played_minutes = 20;
        memcpy(projection_model.current_week, rules.week, sizeof(rules.week));
        memcpy(projection_model.draft_week, rules.week, sizeof(rules.week));
        weekday = ptc_weekday_from_day_index(projection_model.day_index);

        projection_model.draft_week[(weekday + 1u) % 7u].minutes = 95;
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_WEEKLY, true, 1000, &impact_projection);
        check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE,
                  "editing another weekday suppresses today's prediction");

        projection_model.draft_week[weekday].minutes = 90;
        projection_model.today_override_present = true;
        projection_model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 75};
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_WEEKLY, true, 1000, &impact_projection);
        check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE,
                  "a today override suppresses a covered weekly prediction");

        projection_model.today_override_present = false;
        projection_model.draft_week[weekday] = projection_model.current_week[weekday];
        projection_model.draft_scheduled_override = (PtcScheduledOverride){
            true, projection_model.day_index, projection_model.day_index,
            projection_model.current_week[weekday]};
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_SCHEDULED, true, 1000, &impact_projection);
        check_true(impact_projection.state == PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE &&
                   impact_projection.source_changes_today,
                   "same-quota source changes do not display a numeric prediction");

        projection_model.draft_scheduled_override = (PtcScheduledOverride){
            true, (uint16_t)(projection_model.day_index + 2u),
            (uint16_t)(projection_model.day_index + 4u), {PTC_RULE_MODE_LIMIT, 30}};
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_SCHEDULED, true, 1000, &impact_projection);
        check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE,
                  "a future scheduled range suppresses today's prediction");

        projection_model.draft_scheduled_override = (PtcScheduledOverride){
            true, projection_model.day_index, projection_model.day_index,
            {PTC_RULE_MODE_UNLIMITED, 0}};
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_SCHEDULED, true, 1000, &impact_projection);
        check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_CHANGES_TODAY,
                  "an unlimited draft remains a real same-day change");

        projection_model.draft_scheduled_override.enabled = false;
        projection_model.holiday_enabled = false;
        projection_model.draft_holiday_enabled = true;
        projection_model.draft_holiday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 30};
        ptc_ui_project_plan_impact(&projection_model, PTC_UI_PLAN_HOLIDAY, true, 1000, &impact_projection);
        check_int(impact_projection.state, PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE,
                  "a holiday rule on an ordinary date suppresses today's prediction");
    }
    model.overlay = PTC_UI_OVERLAY_SCHEDULED;
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, ptc_ui_scheduled_field_rect(i)), PTC_UI_HIT_SCHEDULED_FIELD, i,
                  "every scheduled field is touchable");
        check_true(!rects_overlap(ptc_ui_scheduled_field_rect(i), ptc_ui_confirm_rect(model.overlay)),
                   "scheduled field does not overlap save");
    }
    for (int q = 0; q < 14; ++q) {
        check_hit(hit_center(&model, ptc_ui_scheduled_quick_rect(q)), PTC_UI_HIT_SCHEDULED_QUICK, q,
                  "scheduled quick control is touchable");
    }
    check_hit(hit_center(&model, ptc_ui_discard_rect(model.overlay)), PTC_UI_HIT_OVERLAY_DISCARD, 0,
              "scheduled discard button is touchable");
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "scheduled breadcrumb back button is touchable");
    check_hit(hit_center(&model, ptc_ui_scheduled_refresh_rect()), PTC_UI_HIT_PARENT_REFRESH, 0,
              "scheduled footer refresh button is touchable");
    model.waiting = true;
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_NONE, 0,
              "pending schedule blocks repeated touch save");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_NONE, 0,
              "pending schedule cannot discard in-flight draft");
    model.waiting = false;
    ptc_ui_cancel_overlay(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_SCHEDULED_LEAVE, "dirty scheduled plan asks before leaving");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "continue scheduled editing touch target");
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "discard scheduled editing touch target");
    ptc_ui_cancel_overlay(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_SCHEDULED, "cancel leave returns to draft");
    check_int(model.draft_scheduled_override.rule.minutes, 10, "return retains draft");
    PtcResultState state;
    char json[8192];
    ptc_result_state_default(&state, 2380);
    check_int(ptc_result_error_json(json, sizeof(json), "plan-error", "set_scheduled_override",
        "release", false, (PtcErrorCode)501, &state, 1000), 0, "build scheduled save failure");
    check_true(ptc_ui_apply_result_json(&model, json), "apply scheduled save failure");
    PtcScheduledOverride pending_draft = model.draft_scheduled_override;
    model.draft_scheduled_override = model.scheduled_override;
    ptc_ui_reconcile_scheduled_result(&model, &pending_draft, true);
    check_true(ptc_ui_scheduled_dirty(&model), "failed save leaves scheduled draft available");
    check_int(model.draft_scheduled_override.rule.minutes, 10, "rule reload after failure retains exact draft");
    check_int(ptc_result_ok_json(json, sizeof(json), "plan-refresh", "status", "release", false,
        &state, 1001), 0, "build unrelated status result");
    check_true(ptc_ui_apply_result_json(&model, json), "apply status while editing");
    model.draft_scheduled_override = model.scheduled_override;
    ptc_ui_reconcile_scheduled_result(&model, &pending_draft, true);
    check_int(model.draft_scheduled_override.rule.minutes, 10, "status refresh cannot overwrite draft");
    ptc_ui_discard_scheduled(&model);
    check_true(!ptc_ui_scheduled_dirty(&model) && model.overlay == PTC_UI_OVERLAY_NONE,
               "explicit discard restores saved plan and returns");
    model.overlay = PTC_UI_OVERLAY_SCHEDULED;
    ptc_ui_cancel_overlay(&model);
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "unchanged scheduled plan returns immediately");
    model.overlay = PTC_UI_OVERLAY_SCHEDULED;
    check_int(ptc_result_ok_json(json, sizeof(json), "plan-saved", "set_scheduled_override", "release", false,
        &state, 1002), 0, "build scheduled save success");
    check_true(ptc_ui_apply_result_json(&model, json), "apply scheduled save success");
    model.scheduled_override = model.draft_scheduled_override = pending_draft;
    ptc_ui_reconcile_scheduled_result(&model, &pending_draft, true);
    check_true(!ptc_ui_scheduled_dirty(&model) && model.overlay == PTC_UI_OVERLAY_NONE,
               "successful persisted plan ends editing without discarding saved values");
}

static void test_today_decision_and_plan_review(void)
{
    PtcUiModel model = {0};
    PtcRules rules;
    PtcUiTodayDecision decision;
    char badge[32];
    char detail[128];
    uint16_t holiday_day = 0;
    ptc_rules_default(&rules);
    memcpy(model.current_week, rules.week, sizeof(rules.week));
    memcpy(model.draft_week, rules.week, sizeof(rules.week));
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.played_minutes_available = true;
    model.played_minutes = 20;
    model.day_index = 2380;

    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_int(decision.today_override.state, PTC_UI_DECISION_NOT_CONFIGURED,
              "decision reports a missing today adjustment");
    check_int(decision.weekly.state, PTC_UI_DECISION_SELECTED,
              "weekly plan is selected when higher layers do not match");
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "未设置") == 0 && strstr(detail, "周计划") != NULL,
               "today card explains the active fallback rule");

    model.today_override_cleared_in_session = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "已清除") == 0, "session clear is explicitly visible");
    model.today_override_present = true;
    model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 90};
    model.today_override_cleared_in_session = false;
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_int(decision.today_override.state, PTC_UI_DECISION_SELECTED,
              "today adjustment wins the decision chain");
    check_int(decision.weekly.state, PTC_UI_DECISION_OVERRIDDEN,
              "weekly layer remains visible when overridden");
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "生效中") == 0 && strstr(detail, "90") != NULL,
               "active today adjustment exposes its quota");
    model.today_override_rule.mode = PTC_RULE_MODE_UNLIMITED;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "不限时") == 0 && strstr(detail, "不限时") != NULL,
               "unlimited today adjustment has its own status");
    model.today_override_rule.mode = PTC_RULE_MODE_LIMIT;

    model.bedtime_active = true;
    model.bedtime_skipped = false;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "就寝限制中") == 0 && strstr(detail, "就寝限制中") != NULL,
               "active bedtime indicates restriction on today card even with override");
    model.today_override_present = false;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strstr(detail, "就寝限制中") != NULL && strstr(detail, "周计划") != NULL,
               "active bedtime indicates restriction when falling back to weekly plan");
    model.bedtime_active = false;
    model.today_override_present = true;

    model.school_status.current.active = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "上课限制中") == 0 && strstr(detail, "上课限制中") != NULL &&
               strstr(detail, "就寝") == NULL,
               "active school restriction uses school badge on today card with override");
    model.today_override_present = false;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strstr(detail, "上课限制中") != NULL && strstr(detail, "周计划") != NULL,
               "active school restriction reports weekly fallback on today card");
    model.school_status.current.active = false;
    model.today_override_present = true;

    model.apply_pending_confirmation = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "等待生效") == 0, "pending apply is not advertised as already active");
    model.apply_pending_confirmation = false;
    model.recovery_active = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "恢复中") == 0, "active recovery has its own today-card state");
    model.recovery_active = false;

    model.temporary_unlocked_available = model.temporary_unlocked = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "暂不计时") == 0, "temporary unlock explains the paused timer");
    model.temporary_unlocked = false;
    model.disable_flag_present = true;
    ptc_ui_format_today_adjustment_status(&model, 1000, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "控制停用") == 0, "disabled control outranks active-rule status");
    model.disable_flag_present = false;
    ptc_ui_format_today_adjustment_status(&model, 1121, badge, sizeof(badge), detail, sizeof(detail));
    check_true(strcmp(badge, "待确认") == 0, "stale today state is not advertised as active");
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1121, &decision);
    check_int(decision.today_override.state, PTC_UI_DECISION_UNKNOWN,
              "stale decision chain does not reuse an old active rule");

    model.today_override_present = false;
    model.scheduled_override = (PtcScheduledOverride){true, 2380, 2381, {PTC_RULE_MODE_LIMIT, 45}};
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_int(decision.scheduled_override.state, PTC_UI_DECISION_SELECTED,
              "matching scheduled plan wins over lower layers");
    check_int(decision.weekly.state, PTC_UI_DECISION_OVERRIDDEN,
              "scheduled plan visibly overrides weekly");

    check_true(ptc_day_index_from_date(2026, 1, 1, &holiday_day), "holiday test date converts");
    model.day_index = holiday_day;
    model.scheduled_override.enabled = false;
    model.holiday_enabled = true;
    model.holiday_rule = (PtcDayRule){PTC_RULE_MODE_UNLIMITED, 0};
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_int(decision.holiday.state, PTC_UI_DECISION_SELECTED,
              "statutory holiday is represented as the selected layer");

    /* P03: keep the same weekday, quota and usage while removing each higher priority rule. */
    {
        PtcUiModel review = model;
        PtcUiPlanImpactProjection impact;
        int today = ptc_weekday_from_day_index(holiday_day);
        const PtcRuleSource sources[] = {PTC_RULE_SOURCE_TODAY_OVERRIDE, PTC_RULE_SOURCE_SCHEDULED_OVERRIDE,
                                         PTC_RULE_SOURCE_STATUTORY_HOLIDAY, PTC_RULE_SOURCE_WEEKLY};
        review.current_week[today] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
        review.draft_week[today] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 90};
        review.played_minutes = 69;
        review.scheduled_override = (PtcScheduledOverride){true, holiday_day, holiday_day, {PTC_RULE_MODE_LIMIT, 75}};
        for (int i = 0; i < 4; ++i) {
            review.today_override_present = i == 0;
            review.scheduled_override.enabled = i <= 1;
            review.holiday_enabled = i <= 2;
            ptc_ui_project_plan_impact(&review, PTC_UI_PLAN_WEEKLY, true, 1000, &impact);
            check_true(impact.before.source == sources[i] && impact.after.source == sources[i],
                       "P03 both projections use the actual winner");
            check_true(!ptc_ui_plan_save_requires_hold(&review, PTC_UI_PLAN_WEEKLY, 1000),
                       "P03 no new restriction");
            if (i < 3) {
                ptc_ui_format_plan_impact(&review, PTC_UI_PLAN_WEEKLY, 1000, detail, sizeof(detail));
                check_true(impact.state == PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE && !impact.quota_changes_today &&
                    !impact.remaining_available && strstr(detail, ptc_ui_effective_rule_label(sources[i])),
                    "P03 override names actual source without a simulated balance");
            } else {
                check_true(impact.state == PTC_UI_PLAN_IMPACT_CHANGES_TODAY && impact.before.rule.minutes == 120 &&
                    impact.after.rule.minutes == 90 && impact.remaining_available && impact.remaining_minutes == 21,
                    "P03 90 minus 69 projects 21 minutes");
            }
        }
        review.draft_week[today] = review.current_week[today];
        review.draft_week[(today + 1) % 7] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 135};
        ptc_ui_project_plan_impact(&review, PTC_UI_PLAN_WEEKLY, true, 1000, &impact);
        check_true(impact.state == PTC_UI_PLAN_IMPACT_NO_TODAY_CHANGE && !impact.remaining_available,
                   "P03 other weekdays have no projected balance");
        review.draft_scheduled_override = (PtcScheduledOverride){true, holiday_day, holiday_day, review.current_week[today]};
        ptc_ui_project_plan_impact(&review, PTC_UI_PLAN_SCHEDULED, true, 1000, &impact);
        check_true(impact.source_changes_today && !impact.quota_changes_today && !impact.remaining_available &&
                   !ptc_ui_plan_save_requires_hold(&review, PTC_UI_PLAN_SCHEDULED, 1000),
                   "P03 switching only source does not forecast a balance or request a hold");
    }

    {
        uint16_t first_day = 0;
        uint16_t makeup_day = 0;
        uint16_t ordinary_day = 0;
        check_true(ptc_day_index_from_date(2026, 1, 1, &first_day), "calendar scan start converts");
        for (uint16_t candidate = first_day; candidate < (uint16_t)(first_day + 366); ++candidate) {
            bool covered = false;
            PtcCalendarDayType type = ptc_holiday_calendar_classify(candidate, &covered);
            if (covered && type == PTC_CALENDAR_DAY_MAKEUP_WORKDAY && makeup_day == 0) makeup_day = candidate;
            if (covered && type == PTC_CALENDAR_DAY_ORDINARY && ordinary_day == 0) ordinary_day = candidate;
        }
        check_true(makeup_day != 0 && ordinary_day != 0, "embedded calendar has makeup and ordinary dates");
        model.makeup_workday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 30};
        model.day_index = makeup_day;
        ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
        check_int(decision.holiday.state, PTC_UI_DECISION_SELECTED,
                  "makeup workday rule is represented as the selected layer");
        model.day_index = ordinary_day;
        ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
        check_int(decision.holiday.state, PTC_UI_DECISION_NOT_MATCHED,
                  "ordinary covered dates do not claim a holiday match");
    }

    check_true(ptc_day_index_from_date(2030, 1, 1, &holiday_day), "uncovered calendar date converts");
    model.day_index = holiday_day;
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_int(decision.holiday.state, PTC_UI_DECISION_CALENDAR_UNCOVERED,
              "calendar years outside the embedded range have a distinct decision state");

    model.day_index = 2380;
    model.holiday_enabled = false;
    model.bedtime_policy.enabled = true;
    model.bedtime_active = true;
    model.bedtime_skipped = true;
    model.daily_buffer_minutes = 10;
    model.daily_buffer_claimed = true;
    ptc_ui_build_today_decision(&model, PTC_UI_PLAN_SAVED, 1000, &decision);
    check_true(strstr(decision.bedtime, "已跳过") != NULL && strstr(decision.autonomy, "已领取") != NULL,
               "parallel bedtime skip and claimed autonomy states remain visible");

    model.draft_week[ptc_weekday_from_day_index(model.day_index)].minutes = 10;
    check_true(ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_WEEKLY, 1000),
               "plan review requires a hold when the new quota is exhausted");
    model.today_override_present = true;
    model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 90};
    check_true(!ptc_ui_plan_save_requires_hold(&model, PTC_UI_PLAN_WEEKLY, 1000),
               "covered weekly changes do not claim an immediate restriction");

    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
    model.selected_index = 2;
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 0, "holiday rule moves left to master switch");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "holiday master switch moves down to calendar button");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 4, "calendar button moves right to discard");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 6, "holiday discard moves left to calendar button");
    model.selected_index = 6;
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 0, "calendar button moves up to master switch");
    model.selected_index = 6;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "calendar button keeps its content selection on footer entry");
    check_true(model.parent_footer_focused, "merged calendar entry moves down to footer");
    check_int(model.parent_content_selection, 6, "footer return preserves the calendar entry");

    model.parent_page = PTC_UI_PARENT_TODAY;
    model.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
    model.home_details_page = 0;
    check_hit(hit_center(&model, ptc_ui_home_details_action_rect(&model, 2)),
              PTC_UI_HIT_HOME_DETAILS_ACTION, 2, "home details cancel button is touchable");
}

static void test_support_next_step(void)
{
    PtcUiModel model = {0};
    model.status_loaded = true;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    check_int(ptc_ui_support_recommended_action(&model), -1, "healthy support suggests no recovery");
    model.disable_flag_present = true;
    check_int(ptc_ui_support_recommended_action(&model), 0, "disabled support suggests resume");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "failed");
    check_int(ptc_ui_support_recommended_action(&model), 1, "failure suggests repair before resume");
    model.waiting = true;
    check_int(ptc_ui_support_recommended_action(&model), -1, "pending does not suggest a second operation");
    model.waiting = false;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    model.recovery_active = true;
    check_int(ptc_ui_support_recommended_action(&model), 4, "unavailable repair suggests diagnostics");
    check_true(strstr(ptc_ui_support_problem(&model), "恢复") != NULL, "recovery problem precedes disabled summary");
    model.recovery_active = model.disable_flag_present = false;
    model.error_code = 501;
    check_int(ptc_ui_support_recommended_action(&model), 4, "recent failure suggests diagnostics");
    model.error_code = 0;
    model.temporary_unlocked_available = true;
    model.temporary_unlocked = true;
    check_int(ptc_ui_support_recommended_action(&model), -1, "temporary unlock does not suggest repair");
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_SUPPORT_TEMP_UNLOCK_PROBLEM)) == 0,
               "temporary unlock reports specific status in support health summary");
    model.temporary_unlocked = false;
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_PENDING_ISSUES)) == 0,
               "clearing temporary unlock restores healthy support summary");
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.hot_reload_status = PTC_UI_HOT_RELOAD_PENDING;
    check_true(ptc_ui_support_can_load_backend(&model) && ptc_ui_support_recommended_action(&model) == 5 &&
                   strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_SUPPORT_BACKEND_LOAD_PENDING)) == 0,
               "manual installation advertises the pending backend load directly in support");
    model.parent_support_only = true;
    check_true(!ptc_ui_support_can_load_backend(&model), "read-only support cannot trigger hot reload");
    model.parent_support_only = false;
    model.hot_reload_capture_restart = true;
    check_true(!ptc_ui_support_can_load_backend(&model), "capture restart does not appear as a new version");
    model.hot_reload_capture_restart = false;
    model.waiting = true;
    check_true(!ptc_ui_support_can_load_backend(&model), "in-flight requests block the support shortcut");
    model.waiting = false;
    model.hot_reload_status = PTC_UI_HOT_RELOAD_CURRENT;
    model.temporary_unlocked = true;
    model.disable_flag_present = true;
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_CONTROL_IS_DISABLED)) == 0,
               "disable flag takes priority over temporary unlock in support summary");
    model.temporary_unlocked = false;
    model.disable_flag_present = false;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "protection");
    snprintf(model.setup_last_error, sizeof(model.setup_last_error), "pctl_layout_mismatch");
    check_true(ptc_ui_support_layout_mismatch(&model),
               "protection with pctl_layout_mismatch is identified explicitly");
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_SUPPORT_LAYOUT_MISMATCH_PROBLEM)) == 0,
               "layout mismatch reports dedicated problem text instead of generic check failure");
    check_true(strcmp(ptc_ui_safety_action_hint(&model, 1), ptc_ui_text(PTC_UI_T_SUPPORT_LAYOUT_MISMATCH_NEXT)) == 0,
               "layout mismatch repair hint guides resetting native Parental Controls or exporting diagnostics");
    check_int(ptc_ui_support_recommended_action(&model), 1,
              "layout mismatch keeps retry repair available after resetting native settings");
    snprintf(model.setup_last_error, sizeof(model.setup_last_error), "pctl_backup_failed");
    check_true(!ptc_ui_support_layout_mismatch(&model),
               "other protection errors are not misclassified as layout mismatch");
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_SECURITY_CHECK_FAILED_CONTROL_NEEDS_TO_BE)) == 0,
               "other protection errors retain generic security-check summary");
}

static void test_reworked_settings_and_block_targets(void)
{
    PtcUiModel model = {0};
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SETTINGS;
    PtcUiRect cta = ptc_ui_settings_help_cta_rect();
    for (int i = 0; i <= 7; ++i) {
        model.selected_index = i;
        check_hit(hit_center(&model, cta), PTC_UI_HIT_PARENT_CARD, i,
            "settings help CTA invokes the selected setting");
        PtcUiRect setting = i == 7 ? ptc_ui_settings_lan_rect() :
            i == 6 ? ptc_ui_settings_language_rect() : ptc_ui_settings_card_rect(i);
        check_hit(hit_center(&model, setting), PTC_UI_HIT_PARENT_CARD, i, "settings card remains touchable");
        check_true(!rects_overlap(cta, setting), "settings help CTA does not overlap the settings list");
    }
    PtcUiRect language = ptc_ui_settings_language_rect(), lan = ptc_ui_settings_lan_rect();
    check_true(language.x == 54 && lan.x == 444 && language.w == 378 && lan.w == 378 &&
               language.y == 568 && lan.y == 568 && language.h == 60 && lan.h == 60 &&
               !rects_overlap(language, lan), "settings quick bars use the specified geometry");
    for (int card = 1; card <= 5; card += 2) {
        model.selected_index = card;
        ptc_ui_move_parent_selection(&model, 0, 1);
        check_int(model.selected_index, 6, "Down from a preferences card always selects language");
        model.overlay = PTC_UI_OVERLAY_LANGUAGE;
        check_int(model.overlay, 37, "Eden language dialog ID");
        ptc_ui_cancel_overlay(&model);
        check_int(model.selected_index, 6, "closing language returns to the language bar");
        ptc_ui_move_parent_selection(&model, 0, -1);
        check_int(model.selected_index, card, "language Up returns to prior preferences card");
        ptc_ui_move_parent_selection(&model, 0, 1);
        ptc_ui_move_parent_selection(&model, 1, 0);
        check_int(model.selected_index, 7, "Right enters the LAN quick bar");
        ptc_ui_move_parent_selection(&model, -1, 0);
        check_int(model.selected_index, 6, "Left returns to language");
        ptc_ui_move_parent_selection(&model, 1, 0);
        ptc_ui_move_parent_selection(&model, 0, -1);
        check_int(model.selected_index, card, "LAN Up restores prior preferences card");
    }
    model.selected_index = 7;
    model.settings_last_card_index = 0;
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 5, "LAN Up falls back to theme");
    model.selected_index = 7;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused, "LAN Down enters parent footer");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_true(!model.parent_footer_focused && model.selected_index == 7, "footer Up restores LAN focus");

    model.overlay = PTC_UI_OVERLAY_LAN_REMOTE;
    check_int(model.overlay, 51, "LAN dialog ID");
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_OVERLAY_CANCEL, 0, "LAN header Back");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0, "LAN footer Back");
    PtcUiRect lan_warn = ptc_ui_lan_remote_warning_rect();
    check_true(!rects_overlap(lan_warn, ptc_ui_lan_remote_pairing_rect()) &&
               !rects_overlap(lan_warn, ptc_ui_lan_remote_summary_rect()),
               "LAN experimental warning banner clears pairing and summary panels");
    for (int i = 0; i <= PTC_UI_LAN_REMOTE_REFRESH; ++i) {
        PtcUiRect action = ptc_ui_lan_remote_action_rect(i);
        check_hit(hit_center(&model, action), PTC_UI_HIT_LAN_REMOTE_ACTION, i, "LAN button uses visible geometry");
        check_true(!rects_overlap(action, lan_warn), "LAN actions clear the experimental warning banner");
        check_true(!rects_overlap(action, ptc_ui_lan_remote_pairing_rect()) &&
                   !rects_overlap(action, ptc_ui_lan_remote_summary_rect()), "LAN actions clear the information panels");
        for (int j = 0; j < i; ++j)
            check_true(!rects_overlap(action, ptc_ui_lan_remote_action_rect(j)), "LAN hit targets remain separate");
    }
    uint8_t matrix[PTC_UI_LAN_QR_BUFFER_SIZE];
    memset(matrix, 1, sizeof(matrix));
    model.lan_qr_matrix = matrix;
    model.lan_qr_visible = true;
    ptc_ui_cancel_overlay(&model);
    check_true(!model.lan_qr_visible && !model.lan_qr_matrix && model.selected_index == 7,
               "closing LAN clears the QR and restores its shortcut");
    for (size_t i = 0; i < sizeof(matrix); ++i) {
        check_true(matrix[i] == 0, "LAN matrix is scrubbed on close");
        if (matrix[i]) break;
    }

    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
    model.bedtime_section = PTC_UI_BEDTIME_SCHOOL;
    model.last_bedtime_sub_section = PTC_UI_BEDTIME_CALENDAR;
    const PtcUiRect primary[] = {
        ptc_ui_block_shoulder_key_rect(0), ptc_ui_block_primary_tab_rect(0),
        ptc_ui_block_primary_tab_rect(1), ptc_ui_block_shoulder_key_rect(1)
    };
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, primary[i]), PTC_UI_HIT_BEDTIME_SECTION,
            i < 2 ? PTC_UI_BEDTIME_CALENDAR : PTC_UI_BEDTIME_SCHOOL, "primary block tab and shoulder cap are touchable");
        for (int j = 0; j < i; ++j)
            check_true(!rects_overlap(primary[i], primary[j]), "primary block navigation targets do not overlap");
    }
    check_hit(hit_center(&model, ptc_ui_bedtime_section_rect(PTC_UI_BEDTIME_CALENDAR)),
        PTC_UI_HIT_BEDTIME_FIELD, PTC_UI_SCHOOL_ENABLE, "school switch owns the space used by night sub-tabs");
    PtcUiRect edit = ptc_ui_school_field_rect(&model, PTC_UI_SCHOOL_EDIT_DATE);
    check_true(!ptc_ui_school_field_visible(&model, PTC_UI_SCHOOL_EDIT_DATE),
        "edit dates is hidden without a custom exception");
    check_hit(hit_center(&model, edit), PTC_UI_HIT_BEDTIME_FIELD, PTC_UI_SCHOOL_COPY,
        "copy uses the rightmost slot when edit dates is hidden");
    model.draft_school_policy.date_mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    check_hit(hit_center(&model, edit), PTC_UI_HIT_BEDTIME_FIELD, PTC_UI_SCHOOL_EDIT_DATE,
        "custom exception exposes edit dates");

    const PtcUiOverlay dialogs[] = {PTC_UI_OVERLAY_BEDTIME_LEAVE, PTC_UI_OVERLAY_BEDTIME_BULK};
    for (int i = 0; i < 2; ++i) {
        model.overlay = dialogs[i];
        PtcUiRect dialog = ptc_ui_dialog_for(model.overlay);
        const PtcUiRect buttons[] = {ptc_ui_confirm_rect(model.overlay), ptc_ui_cancel_rect(model.overlay),
            ptc_ui_discard_rect(model.overlay)};
        const PtcUiHitKind hits[] = {PTC_UI_HIT_OVERLAY_CONFIRM, PTC_UI_HIT_OVERLAY_CANCEL, PTC_UI_HIT_OVERLAY_DISCARD};
        for (int b = 0; b < (i == 0 ? 3 : 2); ++b) {
            PtcUiRect r = buttons[b];
            check_true(ptc_ui_rect_contains(dialog, r.x, r.y) &&
                ptc_ui_rect_contains(dialog, r.x + r.w - 1, r.y + r.h - 1), "dialog contains its action buttons");
            check_hit(hit_center(&model, r), hits[b], 0, "dialog action uses its visible rectangle");
            for (int j = 0; j < b; ++j)
                check_true(!rects_overlap(r, buttons[j]), "dialog buttons do not overlap");
        }
    }

    model.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
    check_hit(hit_center(&model, ptc_ui_notification_preload_rect()),
        PTC_UI_HIT_NOTIFICATION_PRELOAD, 0, "preload takes priority over the preview tab");
    for (int i = 0; i < 2; ++i) {
        PtcUiRect screen = ptc_ui_notification_preview_screen_rect(i);
        PtcUiRect guide = ptc_ui_notification_info_rect(i);
        check_true(screen.w == 320 && screen.h == 180 && screen.w * 9 == screen.h * 16 &&
            !rects_overlap(screen, guide), "16:9 notification screen leaves space for its guide");
        check_hit(hit_center(&model, guide), PTC_UI_HIT_NONE, 0, "notification guide is read-only");
    }
}

static void test_time_menu_modal_touch_guards(void)
{
    static const PtcUiOverlay plus_primary_modals[] = {
        PTC_UI_OVERLAY_MINUTES,
        PTC_UI_OVERLAY_WEEKLY,
        PTC_UI_OVERLAY_NUMPAD,
        PTC_UI_OVERLAY_CREDENTIAL,
        PTC_UI_OVERLAY_WEEKLY_LEAVE,
        PTC_UI_OVERLAY_SHORTCUT_MANAGER,
        PTC_UI_OVERLAY_WEEKLY_BULK,
        PTC_UI_OVERLAY_MINUTE_EDITOR,
        PTC_UI_OVERLAY_SCHEDULED,
        PTC_UI_OVERLAY_AUTONOMY,
        PTC_UI_OVERLAY_BEDTIME,
        PTC_UI_OVERLAY_BEDTIME_WINDOW,
        PTC_UI_OVERLAY_BEDTIME_SPECIAL,
    };
    static const PtcUiOverlay bedtime_modals[] = {
        PTC_UI_OVERLAY_BEDTIME_WINDOW,
        PTC_UI_OVERLAY_BEDTIME_SPECIAL,
        PTC_UI_OVERLAY_BEDTIME_BULK,
        PTC_UI_OVERLAY_BEDTIME_LEAVE,
    };
    PtcUiModel model = {0};
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;

    for (int section = PTC_UI_BEDTIME_WEEKLY; section <= PTC_UI_BEDTIME_SCHEDULED; ++section) {
        int field_count = section == PTC_UI_BEDTIME_WEEKLY ? 19 :
            (section == PTC_UI_BEDTIME_CALENDAR ? PTC_UI_BEDTIME_CALENDAR_FIELD_COUNT : 6);
        model.bedtime_section = (PtcUiBedtimeSection)section;
        check_hit(hit_center(&model, ptc_ui_bedtime_section_rect(section)),
            PTC_UI_HIT_BEDTIME_SECTION, section, "bedtime section tab is touchable");
        for (int field = 0; field < field_count; ++field) {
            check_hit(hit_center(&model, ptc_ui_bedtime_field_rect(section, field)),
                PTC_UI_HIT_BEDTIME_FIELD, field, "bedtime editor field is touchable");
        }
    }

    model.parent_page = PTC_UI_PARENT_TODAY;
    model.selected_index = 1;
    for (int option = 0; option < 4; ++option) {
        model.today_quick_add_option = option;
        model.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
        model.overlay = option == 3 ? PTC_UI_OVERLAY_MINUTE_EDITOR : PTC_UI_OVERLAY_CONFIRM;
        for (int target = 0; target < 4; ++target)
            check_true(hit_center(&model, ptc_ui_today_quick_add_rect(target)).kind != PTC_UI_HIT_QUICK_ADD_OPTION,
                       "I01 editor and confirmation mask every underlying option");
        ptc_ui_cancel_overlay(&model);
        check_true(model.overlay == PTC_UI_OVERLAY_NONE && model.selected_index == 1 &&
                   model.today_quick_add_option == option, "I01 cancellation restores the original option");
    }

    for (size_t index = 0; index < sizeof(plus_primary_modals) / sizeof(plus_primary_modals[0]); ++index) {
        PtcUiRect primary;
        model.overlay = plus_primary_modals[index];
        model.waiting = false;
        primary = ptc_ui_confirm_rect(model.overlay);
        check_hit(hit_center(&model, primary), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
            "visible Plus primary action is touchable");
        check_hit(ptc_ui_hit_test(&model, primary.x, primary.y),
            PTC_UI_HIT_OVERLAY_CONFIRM, 0, "Plus primary action includes its top-left boundary");
        check_hit(ptc_ui_hit_test(&model, primary.x + primary.w - 1, primary.y + primary.h - 1),
            PTC_UI_HIT_OVERLAY_CONFIRM, 0, "Plus primary action includes its bottom-right boundary");
        check_hit(ptc_ui_hit_test(&model, primary.x - 1, primary.y - 1),
            PTC_UI_HIT_NONE, 0, "Plus primary action excludes outside space");
    }

    model.overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    for (int field = 0; field < 2; ++field) {
        PtcUiRect field_rect = ptc_ui_minute_editor_field_rect((PtcUiDurationField)field);
        check_hit(hit_center(&model, field_rect), PTC_UI_HIT_DURATION_FIELD, field,
            "duration value field next to the keypad is touchable");
        for (int key = 0; key < 12; ++key)
            check_true(!rects_overlap(field_rect, ptc_ui_minute_editor_key_rect(key)),
                "duration value fields do not overlap keypad keys");
    }
    for (int quick = 0; quick < 2; ++quick) {
        check_true(ptc_ui_minute_editor_quick_rect(quick).w == 0,
            "duration quick adjustments are removed");
    }

    model.overlay = PTC_UI_OVERLAY_EYE_CARE;
    model.autonomy_policy.daily_buffer_minutes = 0;
    model.eye_care_policy.enabled = true;
    check_true(strcmp(ptc_ui_eye_care_plan_badge_label(&model),
        ptc_ui_text(PTC_UI_T_ENABLED)) == 0,
        "eye care badge stays enabled when autonomy buffer is off");
    model.autonomy_policy.daily_buffer_minutes = 10;
    model.eye_care_policy.enabled = false;
    check_true(strcmp(ptc_ui_eye_care_plan_badge_label(&model),
        ptc_ui_text(PTC_UI_T_DISABLED_2)) == 0,
        "eye care badge stays disabled when autonomy buffer is on");
    for (int field = 0; field < 9; ++field) {
        PtcUiRect rect = ptc_ui_eye_care_field_rect(field);
        check_true(rect.w > 0 && rect.h > 0, "eye care editor control has a visible hit area");
        check_hit(hit_center(&model, rect), PTC_UI_HIT_EYE_CARE_FIELD, field,
            "eye care switch and minute adjustments are touchable");
        check_true(!rects_overlap(rect, ptc_ui_cancel_rect(model.overlay)) &&
                   !rects_overlap(rect, ptc_ui_confirm_rect(model.overlay)),
            "eye care controls do not overlap dialog actions");
        for (int other = 0; other < field; ++other)
            check_true(!rects_overlap(rect, ptc_ui_eye_care_field_rect(other)),
                "eye care controls do not overlap each other");
    }
    check_hit(ptc_ui_hit_test(&model, 10, 10), PTC_UI_HIT_NONE, 0,
        "eye care dialog blocks touch input from the plan below");

    for (size_t index = 0; index < sizeof(bedtime_modals) / sizeof(bedtime_modals[0]); ++index) {
        model.overlay = bedtime_modals[index];
        check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)),
            PTC_UI_HIT_OVERLAY_CANCEL, 0, "bedtime modal return is touchable");
        check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)),
            PTC_UI_HIT_OVERLAY_CONFIRM, 0, "bedtime modal primary action is touchable");
        check_hit(ptc_ui_hit_test(&model, 10, 10), PTC_UI_HIT_NONE, 0,
            "bedtime modal empty space cannot reach the page below");
    }
    model.overlay = PTC_UI_OVERLAY_BEDTIME_WINDOW;
    for (int field = 0; field < 3; ++field) {
        PtcUiRect field_rect = ptc_ui_bedtime_overlay_field_rect(model.overlay, field);
        check_hit(hit_center(&model, field_rect), PTC_UI_HIT_BEDTIME_OVERLAY_FIELD, field,
            "weekly bedtime editor field is touchable");
        check_true(!rects_overlap(field_rect, ptc_ui_cancel_rect(model.overlay)) &&
                   !rects_overlap(field_rect, ptc_ui_confirm_rect(model.overlay)),
            "weekly bedtime fields remain clear of fixed dialog actions");
    }
    for (int preset = 0; preset < 5; ++preset) {
        PtcUiRect preset_rect = ptc_ui_bedtime_preset_rect(model.overlay, preset);
        check_hit(hit_center(&model, preset_rect), PTC_UI_HIT_BEDTIME_PRESET, preset,
            "weekly bedtime preset is directly touchable");
        check_true(!rects_overlap(preset_rect, ptc_ui_bedtime_timeline_rect(model.overlay)) &&
                   !rects_overlap(preset_rect, ptc_ui_cancel_rect(model.overlay)) &&
                   !rects_overlap(preset_rect, ptc_ui_confirm_rect(model.overlay)),
            "weekly bedtime presets do not overlap the timeline or dialog actions");
        for (int next = preset + 1; next < 5; ++next)
            check_true(!rects_overlap(preset_rect, ptc_ui_bedtime_preset_rect(model.overlay, next)),
                "weekly bedtime preset chips do not overlap");
    }
    model.overlay = PTC_UI_OVERLAY_BEDTIME_SPECIAL;
    model.bedtime_special_kind = 2;
    model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_INHERIT;
    for (int preset = 0; preset < 5; ++preset)
        check_hit(hit_center(&model, ptc_ui_bedtime_preset_rect(model.overlay, preset)),
            PTC_UI_HIT_NONE, 0, "inherited specified-date rule disables preset touch targets");
    model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_DISABLED;
    for (int preset = 0; preset < 5; ++preset)
        check_hit(hit_center(&model, ptc_ui_bedtime_preset_rect(model.overlay, preset)),
            PTC_UI_HIT_NONE, 0, "closed specified-date rule disables preset touch targets");
    model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
    for (int preset = 0; preset < 5; ++preset)
        check_hit(hit_center(&model, ptc_ui_bedtime_preset_rect(model.overlay, preset)),
            PTC_UI_HIT_BEDTIME_PRESET, preset, "custom specified-date rule enables preset touch targets");
    model.overlay = PTC_UI_OVERLAY_BEDTIME_LEAVE;
    check_hit(hit_center(&model, ptc_ui_discard_rect(model.overlay)),
        PTC_UI_HIT_OVERLAY_DISCARD, 0, "bedtime leave discard is touchable");
}

static void test_global_time_projection_and_direct_inputs(void)
{
    PtcUiModel model = {0};
    PtcUiTimeProjection status;
    uint16_t today;
    uint16_t value;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.remaining_available = true;
    model.remaining_minutes = 50;
    model.day_index = 2380;
    model.forecast_available = true;
    model.forecast[0] = (PtcResultForecastDay){2380, PTC_RULE_MODE_LIMIT, 100, "weekly", true};
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    ptc_ui_project_time_status(&model, 1000, &status);
    check_true(strlen(status.clock_text) == 5 && status.clock_text[2] == ':',
               "global status formats the current clock as HH:mm");
    check_true(strstr(status.date_text, "月") != NULL &&
               strstr(status.date_text, "日") != NULL &&
               strstr(status.date_text, "周") != NULL,
               "global status formats the current date with month, day, and weekday");
    check_true(status.progress_available && status.progress_per_mille == 500 &&
               status.state == PTC_UI_TIME_NORMAL,
               "global status uses forecast total for the remaining ratio");
    model.remaining_minutes = 200;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.progress_per_mille, 1000, "global status clamps ratio above total");
    model.remaining_minutes = 0;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_EXHAUSTED, "zero remaining is exhausted");
    model.remaining_minutes = 9;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_DANGER, "under ten minutes is dangerous");
    model.remaining_minutes = 29;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_REMINDER, "under thirty minutes is a reminder");
    model.unrestricted_today = 1;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_true(status.state == PTC_UI_TIME_UNLIMITED && status.progress_per_mille == 1000,
               "unlimited time is a full authoritative bar");
    model.unrestricted_today = 0;
    model.remaining_minutes = 1440;
    model.forecast[0].minutes = 1440;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.progress_per_mille, 1000, "1440 minute day renders full");
    model.forecast_available = false;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_true(!status.progress_available && strstr(status.remaining_text, "状态待确认"),
               "missing total never becomes a fake zero");
    model.forecast_available = true;
    model.forecast[0].minutes = 0;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_true(!status.progress_available && status.progress_per_mille == 0 &&
               strstr(status.remaining_text, "状态待确认"),
               "zero forecast total is treated as unknown rather than exhausted");
    model.forecast[0].minutes = 1440;
    model.limited_today = 1;
    ptc_ui_project_time_status(&model, 1121, &status);
    check_true(!status.progress_available && strstr(status.freshness_text, "确认") &&
               strstr(status.remaining_text, "上次确认：限时") &&
               strstr(status.remaining_text, "按 Y 刷新确认") &&
               strstr(status.remaining_text, "1440") == NULL,
               "stale state explains the last rule without repeating old minutes");
    model.unrestricted_today = 1;
    ptc_ui_project_time_status(&model, 1121, &status);
    check_true(strstr(status.remaining_text, "上次确认：不限时") != NULL,
               "stale unlimited state keeps its last confirmed category");
    model.bedtime_active = true;
    ptc_ui_project_time_status(&model, 1121, &status);
    check_true(strstr(status.remaining_text, "上次确认：就寝限制") != NULL,
               "stale bedtime state takes priority over the quota category");
    model.bedtime_active = false;
    model.school_status.current.active = true;
    ptc_ui_project_time_status(&model, 1121, &status);
    check_true(strstr(status.remaining_text, "上次确认：上课限制") != NULL,
               "stale school state projects school restriction label");
    ptc_ui_project_time_status(&model, 1000, &status);
    check_true(status.state == PTC_UI_TIME_DANGER && strcmp(status.remaining_text, "现在是上课时间") == 0,
               "fresh active school restriction displays school blocked label");
    model.school_status.current.active = false;
    model.unrestricted_today = 0;
    snprintf(model.result_status, sizeof(model.result_status), "error");
    ptc_ui_project_time_status(&model, 1001, &status);
    check_true(strstr(status.remaining_text, "上次确认：限时") != NULL &&
               strstr(status.freshness_text, "刷新失败") != NULL,
               "failed refresh keeps the old category explicitly stale");
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    model.status_loaded = false;
    ptc_ui_project_time_status(&model, 1001, &status);
    check_true(strstr(status.remaining_text, "尚未获取状态") != NULL &&
               strstr(status.remaining_text, "按 Y 刷新") != NULL,
               "first load provides a refresh action without a guessed balance");
    model.status_loaded = true;
    model.waiting = true;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_WAITING, "pending refresh projects a waiting state");
    model.waiting = false;
    model.temporary_unlocked_available = model.temporary_unlocked = true;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_TEMPORARY_UNLOCK, "temporary unlock is visible globally");
    model.disable_flag_present = true;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_DISABLED, "emergency disable outranks temporary unlock");
    snprintf(model.setup_phase, sizeof(model.setup_phase), "protection");
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_PROTECTION, "protection outranks disable");
    model.recovery_active = true;
    ptc_ui_project_time_status(&model, 1000, &status);
    check_int(status.state, PTC_UI_TIME_RECOVERY, "recovery is the highest operational status");

    check_true(ptc_day_index_from_date(2026, 7, 8, &today), "direct-input test date converts");
    check_true(ptc_ui_parse_date_yyyymmdd("20260708", today, &value) && value == today,
               "date input accepts today");
    check_true(ptc_ui_parse_date_yyyymmdd("20280229", today, &value), "date input accepts a leap day");
    check_true(!ptc_ui_parse_date_yyyymmdd("20270229", today, &value), "date input rejects invalid leap day");
    check_true(!ptc_ui_parse_date_yyyymmdd("20250708", today, &value), "date input rejects past dates");
    check_true(!ptc_ui_parse_date_yyyymmdd("2026-07-08", today, &value), "date input requires eight digits");
    check_true(ptc_ui_parse_span_days("1", &value) && value == 1, "span accepts one day");
    check_true(ptc_ui_parse_span_days("366", &value) && value == 366, "span accepts 366 days");
    check_true(!ptc_ui_parse_span_days("0", &value) && !ptc_ui_parse_span_days("367", &value),
               "span rejects values outside 1 to 366");
    check_true(ptc_ui_parse_time_hhmm("0000", &value) && value == 0, "HHMM accepts midnight");
    check_true(ptc_ui_parse_time_hhmm("2359", &value) && value == 1439, "HHMM accepts 23:59");
    check_true(!ptc_ui_parse_time_hhmm("2400", &value) && !ptc_ui_parse_time_hhmm("1260", &value),
               "HHMM rejects invalid hours and minutes");

    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    model.selected_index = 1;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 4, "plan right navigation chooses the nearest parallel card");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 1, "plan left navigation returns to the nearest quota card");
    model.selected_index = 2;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused, "plan group end moves down into the footer");
    for (int index = 0; index < 5; ++index)
        check_hit(hit_center(&model, ptc_ui_plan_card_rect(index)), PTC_UI_HIT_PARENT_CARD, index,
                  "grouped plan card remains touchable");

    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
    model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
    model.selected_index = 0;
    model.bedtime_editor_day = ptc_ui_weekday_for_display_slot(0);
    model.bedtime_section_focused = false;
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 1, "bedtime focus moves right within the weekly row");
    check_int(model.bedtime_editor_day, ptc_ui_weekday_for_display_slot(1),
              "bedtime weekly navigation updates inline editor day");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, 0, "bedtime focus moves left within the weekly row");
    ptc_ui_move_bedtime_focus(&model, 0, -1);
    check_true(model.bedtime_section_focused, "bedtime focus moves up to the active section tab");
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_true(model.bedtime_section_focused && model.bedtime_section == PTC_UI_BEDTIME_CALENDAR,
               "bedtime tab focus moves horizontally without wrapping");
    ptc_ui_move_bedtime_focus(&model, 0, 1);
    check_true(!model.bedtime_section_focused && model.selected_index == 0,
               "bedtime tab focus moves down to the nearest content row");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, 0, "bedtime focus stops at a horizontal edge");
    PtcUiRect master_switch = ptc_ui_bedtime_master_switch_rect();
    check_hit(hit_center(&model, master_switch), PTC_UI_HIT_BEDTIME_MASTER_SWITCH, 0,
              "bedtime master switch card is touchable");
    model.bedtime_section_focused = true;
    model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_true(model.bedtime_master_focused && !model.bedtime_section_focused,
               "left from first bedtime tab reaches master switch");
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_true(!model.bedtime_master_focused && model.bedtime_section_focused,
               "right from master switch returns to tabs");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    ptc_ui_move_bedtime_focus(&model, 0, 1);
    check_true(!model.bedtime_master_focused && model.selected_index == 0,
               "down from master switch enters bedtime content");

    model.overlay = PTC_UI_OVERLAY_BEDTIME_WINDOW;
    check_hit(hit_center(&model, ptc_ui_bedtime_overlay_field_rect(model.overlay, 0)),
              PTC_UI_HIT_BEDTIME_OVERLAY_FIELD, 0,
              "bedtime overlay rows are touchable for direct input");
}

static void test_forecast_day_decision_and_navigation(void)
{
    PtcUiModel model;
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    model.forecast_available = true;
    model.status_loaded = true;
    model.day_index = 2450; /* Arbitrary valid day index */
    model.status_updated_at = 1000;
    for (int i = 0; i < 7; ++i) {
        model.current_week[i].mode = PTC_RULE_MODE_LIMIT;
        model.current_week[i].minutes = 60 + i * 10;
        model.draft_week[i] = model.current_week[i];
        model.forecast[i].day_index = model.day_index + i;
        model.forecast[i].mode = PTC_RULE_MODE_LIMIT;
        model.forecast[i].minutes = 60 + i * 10;
        model.forecast[i].rule_source = "weekly";
    }

    /* 1. Hit testing for all 7 forecast rows */
    for (int i = 0; i < 7; ++i) {
        PtcUiRect row = ptc_ui_forecast_day_row_rect(i);
        check_true(row.x == 834 && row.y == 210 + i * 51 && row.w == 382 && row.h == 44,
            "forecast restores the reference commit spacing and row height");
        check_true(row.y + row.h < 608, "forecast rows leave space for the restored bottom hint");
        check_hit(hit_center(&model, row), PTC_UI_HIT_FORECAST_DAY, i,
                  "forecast row hit test matches index");
    }
    check_hit(hit_center(&model, ptc_ui_parent_footer_rules_rect()), PTC_UI_HIT_HOME_RULES, 0,
              "plan root rules are in the footer");

    /* 2. D-pad navigation between cards and forecast rows */
    model.selected_index = 3;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 7, "move right from card 3 to nearest forecast row");

    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 8, "move down within forecast rows");

    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 3, "move left from upper forecast row back to card 3");

    model.selected_index = 4;
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 10, "move right from card 4 to nearest forecast row");

    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 4, "move left from lower forecast row back to card 4");

    /* 3. Decision building for today and future days */
    PtcUiTodayDecision decision_today;
    ptc_ui_build_day_decision(&model, PTC_UI_PLAN_SAVED, model.day_index, 1000, &decision_today);
    check_true(decision_today.effective.rule.minutes > 0, "today decision resolves a positive quota");

    PtcUiTodayDecision decision_future;
    ptc_ui_build_day_decision(&model, PTC_UI_PLAN_SAVED, model.day_index + 2, 1000, &decision_future);
    check_true(decision_future.today_override.state == PTC_UI_DECISION_NOT_CONFIGURED,
               "future day has today_override as not configured");
    check_true(strstr(decision_future.today_override.reason, "仅限当天生效") != NULL,
               "future day today_override reason explains today-only scope");

    /* 4. Overlay cancel button hit test */
    model.overlay = PTC_UI_OVERLAY_DAY_DECISION;
    PtcUiRect cancel_btn = ptc_ui_cancel_rect(model.overlay);
    check_true(cancel_btn.w > 0 && cancel_btn.h > 0, "day decision cancel button has non-zero size");
    check_hit(hit_center(&model, cancel_btn), PTC_UI_HIT_OVERLAY_CANCEL, 0,
               "day decision cancel button hit test");

    PtcUiRect refresh_btn = ptc_ui_day_decision_refresh_rect();
    check_true(refresh_btn.w > 0 && refresh_btn.h > 0, "day decision refresh button has non-zero size");
    check_hit(hit_center(&model, refresh_btn), PTC_UI_HIT_DAY_DECISION_REFRESH, 0,
              "day decision refresh button hit test");

    PtcUiRect prev_btn = ptc_ui_day_decision_prev_rect();
    check_true(prev_btn.w > 0 && prev_btn.h > 0, "day decision prev button has non-zero size");
    check_hit(hit_center(&model, prev_btn), PTC_UI_HIT_DAY_DECISION_PREV, 0,
              "day decision prev button hit test");

    PtcUiRect next_btn = ptc_ui_day_decision_next_rect();
    check_true(next_btn.w > 0 && next_btn.h > 0, "day decision next button has non-zero size");
    check_hit(hit_center(&model, next_btn), PTC_UI_HIT_DAY_DECISION_NEXT, 0,
              "day decision next button hit test");
}

static void test_today_quick_add_preview(void)
{
    PtcUiModel model = {0};
    model.status_loaded = model.played_minutes_available = model.forecast_available = model.usage_present = true;
    model.status_updated_at = model.usage_captured_at = 1000;
    model.day_index = model.forecast[0].day_index = 2380;
    model.forecast[0].mode = PTC_RULE_MODE_LIMIT;
    model.forecast[0].minutes = 120;
    model.played_minutes = 69;
    model.usage_ns = UINT64_C(69) * 60000000000;
    model.eye_care_policy = (PtcEyeCarePolicy){true, 20, 5};
    const int expected[] = {66, 81, 111};
    check_true(ptc_ui_today_quick_add_preview(&model, 0, 1000) == -1 &&
               ptc_ui_today_quick_add_preview(&model, 1, 1000) == 52 &&
               ptc_ui_today_quick_add_preview(&model, 120, 1000) == 171 &&
               ptc_ui_today_quick_add_preview(&model, 121, 1000) == -1, "A01 custom boundaries");
    for (int option = 0; option < 3; ++option)
        check_int(ptc_ui_today_quick_add_preview(&model, ptc_ui_quick_add_option_minutes(option), 1000),
                  expected[option], "A01 each preset uses the original C01 snapshot");
    model.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
    model.draft_minutes = 15;
    model.forecast[0].minutes = 1435;
    model.played_minutes = 60;
    model.usage_ns = UINT64_C(3600000000000);
    check_int(ptc_ui_preview_effective_add_minutes(&model), 5, "A02 effective minutes capped at 1440");
    check_int(ptc_ui_today_quick_add_preview(&model, 15, 1000), 1380, "A02 capped balance");
    check_int(ptc_ui_today_quick_add_preview(&model, 15, 1121), -1, "A02 stale estimate needs refresh");
    model.played_minutes_available = false;
    check_int(ptc_ui_today_quick_add_preview(&model, 15, 1000), -1, "A02 missing usage needs refresh");
    model.played_minutes_available = true;
    model.unrestricted_today = 1;
    check_true(ptc_ui_today_action_unavailable_reason(&model, 1, 1000) != NULL, "A02 unlimited unavailable");
    model.unrestricted_today = 0;
    model.school_status.current.active = true;
    check_true(!strcmp(ptc_ui_today_action_unavailable_reason(&model, 1, 1000), ptc_ui_text(PTC_UI_T_SCHOOL_ACTIVE)),
               "A02 school reason");
    model.school_status.current.active = false;
    model.dock_restriction_active = true;
    check_true(!strcmp(ptc_ui_today_action_unavailable_reason(&model, 1, 1000), ptc_ui_text(PTC_UI_T_DOCK_CONNECT)),
               "A02 TV reason");
}

static void test_quota_recheck_decisions(void)
{
    PtcUiModel model = {0};
    PtcUiQuotaRecheckSnapshot before;
    bool hold = false;
    model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.remaining_available = true;
    model.played_minutes_available = true;
    model.remaining_minutes = 60;
    model.played_minutes = 30;
    model.draft_minutes = 120;
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    ptc_ui_quota_recheck_snapshot(&model, &before);
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_SUBMIT,
              "unchanged positive estimate can submit after automatic recheck");
    check_true(!hold, "positive estimate needs no hold");
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, true, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN,
              "manual refresh always asks for renewed confirmation");
    model.remaining_minutes = 50;
    model.played_minutes = 40;
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN,
              "positive estimate changed while open requires renewed confirmation");
    ptc_ui_quota_recheck_snapshot(&model, &before);
    model.remaining_minutes = 0;
    model.played_minutes = 120;
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_CONFIRM_AGAIN,
              "estimate reaching zero blocks automatic submit");
    check_true(hold, "zero estimate changes the risk to a hold");
    model.confirm_hold_required = true;
    ptc_ui_quota_recheck_snapshot(&model, &before);
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_SUBMIT,
              "unchanged zero estimate can submit only after the new hold");
    check_int(ptc_ui_quota_recheck_decide(&before, &model, false, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_BLOCK,
              "refresh failure never authorizes a write");
    snprintf(model.result_status, sizeof(model.result_status), "error");
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1001, &hold),
              PTC_UI_QUOTA_RECHECK_BLOCK,
              "error result never authorizes a write even with old status data");
    snprintf(model.result_status, sizeof(model.result_status), "ok");
    check_int(ptc_ui_quota_recheck_decide(&before, &model, true, false, 1121, &hold),
              PTC_UI_QUOTA_RECHECK_BLOCK,
              "expired recheck result cannot authorize a write");
}

static void test_language_and_short_weekly_limits(void)
{
    PtcUiLanguagePreference preference = PTC_UI_LANGUAGE_SYSTEM;
    char formatted[128];
    uint16_t minutes = 0;
    PtcUiModel model;
    PtcUiRect opt0, opt1, opt2, opt3;
    check_true(ptc_ui_language_parse_preference("zh-Hant", &preference) &&
        preference == PTC_UI_LANGUAGE_TRADITIONAL, "traditional preference parses");
    check_true(ptc_ui_language_parse_preference("en", &preference) &&
        preference == PTC_UI_LANGUAGE_ENGLISH, "english preference parses");
    check_true(!ptc_ui_language_parse_preference("invalid", &preference),
        "invalid language preference rejected");
    check_true(strcmp(ptc_ui_language_preference_name(PTC_UI_LANGUAGE_ENGLISH), "en") == 0,
        "english preference name is en");
    check_true(strcmp(ptc_ui_language_preference_label(PTC_UI_LANGUAGE_ENGLISH), "English") == 0,
        "english preference label is English");

    /* Resolution matrix */
    check_int(ptc_ui_language_resolve(PTC_UI_LANGUAGE_SYSTEM,
        PTC_UI_SYSTEM_LANGUAGE_TRADITIONAL), PTC_UI_LANGUAGE_TRADITIONAL,
        "system preference follows traditional Switch language");
    check_int(ptc_ui_language_resolve(PTC_UI_LANGUAGE_SYSTEM,
        PTC_UI_SYSTEM_LANGUAGE_ENGLISH), PTC_UI_LANGUAGE_ENGLISH,
        "system preference follows english Switch language");
    check_int(ptc_ui_language_resolve(PTC_UI_LANGUAGE_SYSTEM,
        PTC_UI_SYSTEM_LANGUAGE_UNKNOWN), PTC_UI_LANGUAGE_SIMPLIFIED,
        "system preference defaults to simplified when unknown");
    check_int(ptc_ui_language_resolve(PTC_UI_LANGUAGE_SIMPLIFIED,
        PTC_UI_SYSTEM_LANGUAGE_TRADITIONAL), PTC_UI_LANGUAGE_SIMPLIFIED,
        "manual simplified language overrides Switch language");
    check_int(ptc_ui_language_resolve(PTC_UI_LANGUAGE_ENGLISH,
        PTC_UI_SYSTEM_LANGUAGE_SIMPLIFIED), PTC_UI_LANGUAGE_ENGLISH,
        "manual english language overrides Switch language");

    /* Static labels resolve by key in each language. */
    {
        char key[256];
        static const char *const keys[] = {
#define PTC_UI_TEXT_KEY(id) #id,
#include "../../companion/ui_text_keys.inc"
#undef PTC_UI_TEXT_KEY
        };
        for (int language = PTC_UI_LANGUAGE_SIMPLIFIED; language <= PTC_UI_LANGUAGE_ENGLISH; ++language) {
            ptc_ui_language_set_resolved((PtcUiLanguagePreference)language);
            for (unsigned id = 0; id < PTC_UI_TEXT_COUNT; ++id) {
                snprintf(key, sizeof(key), "%s", keys[id]);
                check_true(strcmp(ptc_ui_text_resolve(key), ptc_ui_text((PtcUiTextId)id)) == 0, "all text references resolve after language change");
                check_true(strcmp(ptc_ui_text_resolve(key), ptc_ui_text((PtcUiTextId)id)) == 0, "warm text reference resolves current language");
            }
        }
        snprintf(key, sizeof(key), "%s", "PTC_UI_T_UNKNOWN_KEY");
        check_true(strcmp(ptc_ui_text_resolve(key), "[missing text]") == 0, "reused mutable key buffer cannot hit stale ID");
    }
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_TRADITIONAL);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_EXPORT_CONFIGURATION_FILES_FOR_USE_ON_MOBILE),
        "匯出供手機或電腦使用的設定檔") == 0, "traditional terminology uses reviewed catalog text");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_TIME_PLANS),
        "时间计划") == 0, "simplified text stays unchanged");
    check_true(strcmp(ptc_ui_language_preference_sublabel(PTC_UI_LANGUAGE_ENGLISH),
        "始终使用英语") == 0, "english option explanation follows the interface language");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_PLAYWISE),
        "PlayWise") == 0, "english overlay title");
    check_true(strcmp(ptc_ui_text(PTC_UI_T_FOLLOW_SYSTEM),
        "Follow System") == 0, "english follow system option");
    check_true(strcmp(ptc_ui_text(PTC_UI_T_GRANT_SUCCESSFUL),
        "Grant Successful") == 0, "english grant successful text");
    check_true(strcmp(ptc_ui_text(PTC_UI_T_PLAYWISE_PIN),
        "PlayWise PIN") == 0, "english PlayWise PIN terminology");
    check_true(strcmp(ptc_ui_text_resolve(PTC_UI_TEXT_REFERENCE(PTC_UI_T_PLAYWISE_PIN)),
        "PlayWise PIN") == 0, "file-scope keyed descriptors resolve at render time");
    PtcUiTextArg date_args[] = {
        PTC_UI_TEXT_NUMBER("month", 10), PTC_UI_TEXT_NUMBER("day", 3),
        PTC_UI_TEXT_STRING("weekday", ptc_ui_weekday_label(6))
    };
    check_true(ptc_ui_text_format(PTC_UI_T_STATUS_DATE_NAMED, formatted,
        sizeof(formatted), date_args, 3) && strcmp(formatted, "10/3 Sat") == 0,
        "english status date formats named parts");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_TRADITIONAL);
    date_args[2] = PTC_UI_TEXT_STRING("weekday", ptc_ui_weekday_label(6));
    check_true(ptc_ui_text_format(PTC_UI_T_STATUS_DATE_NAMED, formatted,
        sizeof(formatted), date_args, 3) && strcmp(formatted, "10月3日 週六") == 0,
        "traditional status date formats named parts after language change");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);

    /* Keyed decisions and templates must be rebuilt in the currently selected locale. */
    memset(&model, 0, sizeof(model));
    model.day_index = 2380;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    model.played_minutes_available = true;
    model.played_minutes = 20;
    model.remaining_available = true;
    model.remaining_minutes = 40;
    int numeric_remaining = -1;
    check_true(ptc_ui_home_remaining_minutes(&model, 1000, &numeric_remaining) &&
               numeric_remaining == 40, "home remaining exposes numeric minutes without parsing text");
    model.bedtime_active = true;
    check_true(!ptc_ui_home_remaining_minutes(&model, 1000, &numeric_remaining),
               "bedtime restriction keeps a localized status instead of a number");
    model.bedtime_active = false;
    snprintf(model.rule_source, sizeof(model.rule_source), "weekly");
    for (int day = 0; day < 7; ++day) {
        model.current_week[day] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 60};
        model.draft_week[day] = model.current_week[day];
    }
    model.draft_week[ptc_weekday_from_day_index(model.day_index)].minutes = 90;
    PtcUiTodayDecision decision;
    char message[192], detail[192];
    ptc_ui_build_day_decision(&model, PTC_UI_PLAN_SAVED, model.day_index + 1, 1000, &decision);
    check_true(strstr(decision.today_override.reason, "Applies only today") != NULL &&
               strstr(decision.final_reason, "Final rule") != NULL,
        "english decision reasons use keyed translations");
    ptc_ui_format_weekly_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "Weekly plan saved") != NULL &&
               strstr(detail, "Quota 90 min") != NULL,
        "english weekly save feedback uses named parameters");
    check_true(!ptc_ui_text_format(PTC_UI_T_REASON_FINAL, formatted, sizeof(formatted), NULL, 0),
        "keyed formatter rejects a missing named parameter");
    PtcUiTextArg cooldown_args[] = {PTC_UI_TEXT_NUMBER("seconds", 30)};
    check_true(ptc_ui_text_format(PTC_UI_T_PIN_COOLDOWN, formatted, sizeof(formatted), cooldown_args, 1) &&
               strcmp(formatted, "Parent PIN locked; wait 30 seconds") == 0,
        "english parent PIN cooldown formats its countdown");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_TRADITIONAL);
    check_true(ptc_ui_text_format(PTC_UI_T_PIN_COOLDOWN, formatted, sizeof(formatted), cooldown_args, 1) &&
               strcmp(formatted, "家長密碼暫時鎖定，請等待 30 秒") == 0,
        "traditional parent password cooldown formats its countdown");
    ptc_ui_build_day_decision(&model, PTC_UI_PLAN_SAVED, model.day_index + 1, 1000, &decision);
    check_true(strstr(decision.today_override.reason, "僅限當天生效") != NULL &&
               strstr(decision.final_reason, "最終採用") != NULL,
        "decision reasons are rebuilt in traditional Chinese after language change");
    ptc_ui_format_weekly_save_result(&model, message, sizeof(message), detail, sizeof(detail));
    check_true(strstr(message, "週計畫已儲存") != NULL &&
               strstr(detail, "額度 90 分鐘") != NULL,
        "traditional weekly save feedback uses named parameters");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);

    /* Formatted helpers */
    ptc_ui_format_minutes(1, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "1 min") == 0, "english 1 min");
    ptc_ui_format_minutes(30, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "30 min") == 0, "english 30 min");
    ptc_ui_format_actual_added(15, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "Actual time added: 15 min") == 0, "english actual added");
    ptc_ui_format_time_ago(25, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "25 seconds ago") == 0, "english 25 seconds ago");

    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    ptc_ui_format_minutes(30, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "30 分钟") == 0, "simplified 30 minutes");
    ptc_ui_format_actual_added(15, formatted, sizeof(formatted));
    check_true(strcmp(formatted, "本次增加 15 分钟") == 0, "simplified actual added");

    /* Language overlay: Scheme B 4-column vertical cards side-by-side */
    opt0 = ptc_ui_language_option_rect(0);
    opt1 = ptc_ui_language_option_rect(1);
    opt2 = ptc_ui_language_option_rect(2);
    opt3 = ptc_ui_language_option_rect(3);
    check_true(opt0.w == 281 && opt0.h == 456, "option 0 size");
    check_true(opt1.w == 281 && opt1.h == 456, "option 1 size");
    check_true(opt2.w == 281 && opt2.h == 456, "option 2 size");
    check_true(opt3.w == 281 && opt3.h == 456, "option 3 size");
    check_true(opt0.y == opt1.y && opt1.y == opt2.y && opt2.y == opt3.y,
        "language cards share one horizontal row");
    check_true(opt0.x < opt1.x && opt1.x < opt2.x && opt2.x < opt3.x,
        "language cards order left to right");
    check_true(!rects_overlap(opt0, opt1), "opt0 and opt1 do not overlap");
    check_true(!rects_overlap(opt1, opt2), "opt1 and opt2 do not overlap");
    check_true(!rects_overlap(opt2, opt3), "opt2 and opt3 do not overlap");
    check_true(opt0.y >= 176 && opt3.y + opt3.h <= 651,
        "language cards stay inside the secondary-page stage");
    check_true(opt3.y + opt3.h <= ptc_ui_settings_page_back_rect().y,
        "language cards do not reach the footer bar");

    memset(&model, 0, sizeof(model));
    model.overlay = PTC_UI_OVERLAY_LANGUAGE;
    check_hit(hit_center(&model, opt0), PTC_UI_HIT_LANGUAGE_OPTION, 0, "hit language opt 0");
    check_hit(hit_center(&model, opt1), PTC_UI_HIT_LANGUAGE_OPTION, 1, "hit language opt 1");
    check_hit(hit_center(&model, opt2), PTC_UI_HIT_LANGUAGE_OPTION, 2, "hit language opt 2");
    check_hit(hit_center(&model, opt3), PTC_UI_HIT_LANGUAGE_OPTION, 3, "hit language opt 3");
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_OVERLAY_CANCEL, 0,
        "language top back button cancels overlay");

    /* Version & Updates unified single page + Repo QR modal controls */
    memset(&model, 0, sizeof(model));
    model.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
    {
        PtcUiRect repo_btn = ptc_ui_update_repo_qr_button_rect();
        PtcUiRect modal = ptc_ui_update_repo_qr_dialog_rect();
        PtcUiRect repo0 = ptc_ui_update_repo_qr_source_rect(0);
        PtcUiRect repo1 = ptc_ui_update_repo_qr_source_rect(1);
        PtcUiRect close_btn = ptc_ui_update_repo_qr_close_rect();
        PtcUiRect refresh_btn = ptc_ui_update_check_footer_rect();
        check_true(repo_btn.w > 0 && !rects_overlap(repo_btn, ptc_ui_advanced_back_rect()),
                   "repo QR button sits cleanly at top-right without overlapping back button");
        check_true(repo0.w > 0 && repo1.w > 0 && !rects_overlap(repo0, repo1),
                   "repo QR modal source tabs do not overlap");
        check_true(repo0.x >= modal.x && repo1.x + repo1.w <= modal.x + modal.w &&
                   close_btn.y >= modal.y && close_btn.y + close_btn.h <= modal.y + modal.h,
                   "repo QR modal controls fit inside dialog");
        check_true(!rects_overlap(refresh_btn, ptc_ui_settings_page_back_rect()) &&
                   !rects_overlap(refresh_btn, ptc_ui_settings_page_primary_rect()),
                   "footer Y check button does not overlap back or primary buttons");
        check_hit(hit_center(&model, repo_btn), PTC_UI_HIT_UPDATE_REPO_QR_OPEN, 0,
                  "hit top-right project repo QR button");
        check_hit(hit_center(&model, refresh_btn), PTC_UI_HIT_UPDATE_CHECK_REFRESH, 0,
                  "hit footer Y check updates");
        check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_UPDATE_ACTION, 12,
                  "unified update top back button cancels overlay");
        model.update_repo_qr_open = true;
        check_hit(hit_center(&model, repo0), PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE, 0,
                  "hit repo QR modal GitHub source");
        check_hit(hit_center(&model, repo1), PTC_UI_HIT_SOFTWARE_INFO_REPO_SOURCE, 1,
                  "hit repo QR modal Gitee source");
        check_hit(hit_center(&model, close_btn), PTC_UI_HIT_UPDATE_REPO_QR_CLOSE, 0,
                  "hit repo QR modal close button");
        model.update_repo_qr_open = false;
    }

    check_int(ptc_ui_clamp_persisted_rule_minutes(1), 1, "one minute survives reload");
    check_int(ptc_ui_clamp_persisted_rule_minutes(14), 14, "fourteen minutes survive reload");
    check_int(ptc_ui_clamp_persisted_rule_minutes(15), 15, "fifteen minutes survive reload");
    check_true(!ptc_ui_parse_minutes("0", 1, 1440, &minutes) &&
        !ptc_ui_parse_minutes("1441", 1, 1440, &minutes),
        "weekly editor rejects zero and values over one day");
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.grant_hub_mode = 0;
    check_hit(hit_center(&model, ptc_ui_grant_hub_mode_rect(0)), PTC_UI_HIT_GRANT_HUB_MODE, 0,
        "Grant Hub mode 0 (phone pairing) is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_hub_mode_rect(1)), PTC_UI_HIT_GRANT_HUB_MODE, 1,
        "Grant Hub mode 1 (offline file pairing) is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_hub_mode_rect(2)), PTC_UI_HIT_GRANT_HUB_MODE, 2,
        "Grant Hub mode 2 (local voucher) is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_type_tab_rect(0)), PTC_UI_HIT_GRANT_TYPE_TAB, 0,
        "Grant type tab 0 (one-time) is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_type_tab_rect(1)), PTC_UI_HIT_GRANT_TYPE_TAB, 1,
        "Grant type tab 1 (recurring passcodes) is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_type_shoulder_key_rect(0)), PTC_UI_HIT_GRANT_TYPE_TAB, 0,
        "Grant type shoulder cap ZL is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_type_shoulder_key_rect(1)), PTC_UI_HIT_GRANT_TYPE_TAB, 1,
        "Grant type shoulder cap ZR is touchable");
    check_true(!rects_overlap(ptc_ui_grant_type_shoulder_key_rect(0), ptc_ui_grant_type_tab_rect(0)) &&
        !rects_overlap(ptc_ui_grant_type_shoulder_key_rect(1), ptc_ui_grant_type_tab_rect(1)),
        "Grant type shoulder caps do not overlap tabs");
    model.grant_hub_mode = 2;
    for (int d = 0; d < 3; ++d) {
        check_hit(hit_center(&model, ptc_ui_grant_local_date_rect(d)), PTC_UI_HIT_GRANT_LOCAL_DATE, d,
            "Grant local date chip is touchable");
    }
    model.grant_hub_mode = 3;
    model.passcodes.count = 2;
    check_hit(hit_center(&model, ptc_ui_passcode_action_rect(0)), PTC_UI_HIT_PASSCODE_ACTION, 0,
        "Grant Hub passcode history button is touchable");
    check_hit(hit_center(&model, ptc_ui_passcode_action_rect(1)), PTC_UI_HIT_PASSCODE_ACTION, 1,
        "Grant Hub passcode reveal toggle is touchable");
    check_hit(hit_center(&model, ptc_ui_passcode_action_rect(2)), PTC_UI_HIT_PASSCODE_ACTION, 2,
        "Grant Hub passcode new button is touchable");
    check_hit(hit_center(&model, ptc_ui_passcode_row_rect(0)), PTC_UI_HIT_PASSCODE_ROW, 0,
        "Grant Hub passcode row 0 is touchable");
    check_hit(hit_center(&model, ptc_ui_passcode_row_rect(1)), PTC_UI_HIT_PASSCODE_ROW, 1,
        "Grant Hub passcode row 1 is touchable");
    model.selected_index = 12;
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 23, "recurring tab moves left to one-time tab");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 12, "one-time tab moves right to recurring tab");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 15, "recurring tab moves down to card 0");
    model.selected_index = 14;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 16, "passcode new button moves down to card 1");
    model.selected_index = 13;
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 27, "passcode reveal moves left to history button");
    model.grant_hub_mode = 0;
    model.selected_index = 0;
    model.overlay = PTC_UI_OVERLAY_NUMPAD;
    model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
    model.numpad_code_stick_mode = false;
    check_hit(hit_center(&model, ptc_ui_numpad_mode_toggle_rect(0)), PTC_UI_HIT_NUMPAD_MODE_TOGGLE, 0,
        "offline code mask toggle is touchable");
    check_hit(hit_center(&model, ptc_ui_numpad_mode_toggle_rect(1)), PTC_UI_HIT_NUMPAD_MODE_TOGGLE, 1,
        "offline code blind stick toggle is touchable");
    model.overlay = PTC_UI_OVERLAY_NONE;
    check_true(strcmp(ptc_ui_code_failure_guidance(209), "") != 0 &&
               strcmp(ptc_ui_code_failure_guidance(210), "") != 0 &&
               strcmp(ptc_ui_code_failure_guidance(211), "") != 0 &&
               strcmp(ptc_ui_code_failure_guidance(215), "") != 0 &&
               strcmp(ptc_ui_code_failure_guidance(216), "") != 0,
        "passcode error codes map to localized guidance");
    {
        PtcActivityHistoryRecord rec;
        memset(&rec, 0, sizeof(rec));
        snprintf(rec.action, sizeof(rec.action), "passcode_redeem");
        rec.minutes = 20;
        check_true(ptc_ui_activity_matches_filter(&rec, 2),
            "activity filter grant(2) includes passcode_redeem");
    }
    check_hit(hit_center(&model, ptc_ui_grant_aux_rect(0)), PTC_UI_HIT_GRANT_AUX, 0,
        "Grant auxiliary history card is touchable");
    check_hit(hit_center(&model, ptc_ui_grant_aux_rect(1)), PTC_UI_HIT_GRANT_AUX, 1,
        "Grant auxiliary settings card is touchable");
    check_hit(hit_center(&model, ptc_ui_qr_reveal_rect()), PTC_UI_HIT_QR_REVEAL, 0,
        "QR pairing mode exposes reveal/hide toggle button");
    {
        model.qr_code[0] = 21;
        check_true(ptc_ui_pairing_qr_visible(&model), "populated QR marker is visible");
        check_hit(hit_center(&model, ptc_ui_qr_code_rect()), PTC_UI_HIT_QR_REVEAL, 0,
            "QR canvas supports tap-to-hide when revealed");
        model.grant_hub_mode = 1;
        check_hit(hit_center(&model, ptc_ui_qr_export_rect()), PTC_UI_HIT_QR_EXPORT, 0,
            "Offline file mode provides touch export button");
        check_hit(hit_center(&model, ptc_ui_grant_offline_source_rect(0)), PTC_UI_HIT_GRANT_OFFLINE_SOURCE, 0,
            "Offline file mode GitHub source segment is touchable");
        check_hit(hit_center(&model, ptc_ui_grant_offline_source_rect(1)), PTC_UI_HIT_GRANT_OFFLINE_SOURCE, 1,
            "Offline file mode Gitee source segment is touchable");
        check_true(!rects_overlap(ptc_ui_qr_export_rect(), ptc_ui_grant_offline_qr_card_rect()),
            "Offline file export button and offline HTML QR card do not overlap");
        {
            PtcUiLanguagePreference saved_lang = ptc_ui_language_get_resolved();
            model.grant_offline_html_source = 0;
            ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
            check_int(ptc_ui_grant_offline_html_source(&model), 1,
                "Chinese UI defaults offline HTML QR download to Gitee");
            check_true(strcmp(ptc_ui_grant_offline_html_url(&model),
                       "https://gitee.com/selfuppen/nx-playwise/releases/download/v" PLAYWISE_VERSION "/playwise-offline.html") == 0,
                "Gitee QR targets the same-version standalone HTML attachment");
            ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_TRADITIONAL);
            check_int(ptc_ui_grant_offline_html_source(&model), 1,
                "Traditional Chinese UI defaults offline HTML QR download to Gitee");
            ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);
            check_int(ptc_ui_grant_offline_html_source(&model), 0,
                "English UI defaults offline HTML QR download to GitHub");
            check_true(strcmp(ptc_ui_grant_offline_html_url(&model),
                       "https://selfuppen.github.io/NX-PlayWise/download-offline.html") == 0,
                "GitHub QR opens the offline HTML download page");
            model.grant_offline_html_source = 2;
            check_int(ptc_ui_grant_offline_html_source(&model), 1,
                "manual Gitee override beats English default");
            model.grant_offline_html_source = 1;
            ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
            check_int(ptc_ui_grant_offline_html_source(&model), 0,
                "manual GitHub override beats Chinese default");
            model.grant_offline_html_source = 0;
            ptc_ui_language_set_resolved(saved_lang);
        }
        ptc_ui_clear_pairing_qr(&model);
        check_true(!ptc_ui_pairing_qr_visible(&model), "clear_pairing_qr scrubs pairing QR buffer");
        model.grant_hub_mode = 0;
    }
    {
        PtcUiRect left = ptc_ui_qr_panel_rect(0);
        PtcUiRect right = ptc_ui_qr_panel_rect(1);
        PtcUiRect code = ptc_ui_qr_code_rect();
        PtcUiRect address = ptc_ui_qr_address_rect();
        PtcUiRect warning = ptc_ui_qr_warning_rect();
        PtcUiRect aux0 = ptc_ui_grant_aux_rect(0);
        PtcUiRect aux1 = ptc_ui_grant_aux_rect(1);
        check_true(!rects_overlap(left, right), "Grant Hub mode list and right workbench do not overlap");
        check_true(!rects_overlap(ptc_ui_grant_type_tab_rect(0), ptc_ui_grant_type_tab_rect(1)) &&
            !rects_overlap(ptc_ui_grant_type_tab_rect(0), left) &&
            !rects_overlap(ptc_ui_grant_hub_mode_rect(2), aux0) && !rects_overlap(aux0, aux1),
            "Grant Hub type tabs, modes and auxiliary cards do not overlap");
        check_true(code.x >= right.x && code.y >= right.y && code.x + code.w <= right.x + right.w &&
            code.y + code.h <= right.y + right.h, "QR canvas stays inside the right workbench");
        check_true(!rects_overlap(code, address) && !rects_overlap(address, warning) &&
            !rects_overlap(code, warning),
            "QR canvas, address and warning blocks do not overlap");
        check_true(warning.y + warning.h <= right.y + right.h, "QR warning stays inside the right workbench");
    }
    /* Batch 5: Grant Hub Mode 2 quick presets & Today Quota Editor quick presets */
    model.grant_hub_mode = 2;
    check_int(ptc_ui_grant_hub_active_mode(&model), 2, "mode 2 activates local voucher workbench");
    for (int i = 0; i < 5; ++i) {
        check_hit(hit_center(&model, ptc_ui_grant_preset_rect(i)), PTC_UI_HIT_GRANT_PRESET, i,
            "Grant Hub local voucher preset chip is touchable");
        check_true(ptc_ui_grant_preset_minutes(i) > 0, "Grant Hub preset minutes are positive");
    }
    /* Scheme A Passcode Editor geometry & hit-test checks */
    {
        PtcUiModel pe;
        memset(&pe, 0, sizeof(pe));
        pe.overlay = PTC_UI_OVERLAY_PASSCODE_EDITOR;
        pe.passcode_draft.id = 7u;
        pe.passcode_draft.period_kind = PTC_PASSCODE_PERIOD_INTERVAL;
        pe.passcode_validity_preset = 4;
        for (int m = 0; m < 4; ++m) {
            check_hit(hit_center(&pe, ptc_ui_passcode_editor_minute_chip_rect(m)),
                PTC_UI_HIT_PASSCODE_EDITOR_MINUTE, m, "Passcode editor minute chip is touchable");
        }
        check_hit(hit_center(&pe, ptc_ui_passcode_editor_delete_rect()),
            PTC_UI_HIT_PASSCODE_EDITOR_FIELD, 12, "Passcode editor delete button is touchable in edit mode");
        check_hit(hit_center(&pe, ptc_ui_confirm_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR)),
            PTC_UI_HIT_OVERLAY_CONFIRM, 0, "Passcode editor confirm button is touchable");
        check_hit(hit_center(&pe, ptc_ui_cancel_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR)),
            PTC_UI_HIT_OVERLAY_CANCEL, 0, "Passcode editor cancel button is touchable");
        check_true(!rects_overlap(ptc_ui_passcode_editor_field_rect(9), ptc_ui_passcode_editor_field_rect(10)),
            "Passcode editor max uses and interval fields do not overlap");
        check_true(!rects_overlap(ptc_ui_passcode_editor_field_rect(4), ptc_ui_passcode_editor_field_rect(7)) &&
            !rects_overlap(ptc_ui_passcode_editor_field_rect(4), ptc_ui_passcode_editor_field_rect(5)),
            "Passcode editor custom date and enable toggle do not overlap");
        check_true(!rects_overlap(ptc_ui_passcode_editor_delete_rect(), ptc_ui_confirm_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR)) &&
            !rects_overlap(ptc_ui_cancel_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR), ptc_ui_confirm_rect(PTC_UI_OVERLAY_PASSCODE_EDITOR)),
            "Passcode editor action buttons do not overlap");
        pe.passcode_draft.id = 0u;
        check_true(hit_center(&pe, ptc_ui_passcode_editor_delete_rect()).kind != PTC_UI_HIT_PASSCODE_EDITOR_FIELD,
            "Passcode editor delete button is hidden when creating new code");
    }
    /* Bedtime sub-tab shoulder caps non-overlap */
    {
        check_true(!rects_overlap(ptc_ui_bedtime_sub_shoulder_key_rect(0), ptc_ui_bedtime_section_rect(0)) &&
            !rects_overlap(ptc_ui_bedtime_sub_shoulder_key_rect(1), ptc_ui_bedtime_section_rect(2)) &&
            !rects_overlap(ptc_ui_bedtime_section_rect(0), ptc_ui_bedtime_section_rect(1)) &&
            !rects_overlap(ptc_ui_bedtime_section_rect(1), ptc_ui_bedtime_section_rect(2)),
            "Bedtime sub-tabs and ZL/ZR shoulder caps do not overlap");
    }
    memset(&model, 0, sizeof(model));
    model.overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    model.numpad_purpose = PTC_UI_NUMPAD_MINUTES;
    model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
    model.numpad_minimum = 0;
    model.numpad_maximum = 1440;
    for (int i = 0; i < 5; ++i) {
        check_hit(hit_center(&model, ptc_ui_today_quota_preset_rect(i)), PTC_UI_HIT_TODAY_QUOTA_PRESET, i,
            "Today quota preset chip is touchable");
        check_true(ptc_ui_today_quota_preset_minutes(i) >= 30, "Today quota preset minutes are valid");
    }
    ptc_ui_duration_set_minutes(&model, 90);
    check_true(strcmp(model.duration_hours_text, "1") == 0 && strcmp(model.duration_minutes_text, "30") == 0,
        "duration set minutes splits hours and minutes cleanly");
}

static void check_calendar_action(const PtcUiModel *model, PtcUiCalendarAction action,
                                  bool enabled, int64_t now, const char *label)
{
    PtcUiRect rect = ptc_ui_calendar_manager_nav_rect(model->calendar_manager_tab, action);
    check_hit(ptc_ui_hit_test_at(model, rect.x + rect.w / 2, rect.y + rect.h / 2, now),
        enabled ? PTC_UI_HIT_CALENDAR_MANAGER_NAV : PTC_UI_HIT_NONE, enabled ? (int)action : 0, label);
}

static void test_calendar_manager_surface(void)
{
    PtcUiModel model;
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
    check_hit(hit_center(&model, ptc_ui_holiday_manage_rect()),
        PTC_UI_HIT_CALENDAR_MANAGER, 0, "calendar manager is touchable on holiday page");
    check_true(ptc_ui_open_calendar_manager(&model), "holiday calendar manager opens");
    model.calendar_builtin = true;
    model.holiday_calendar_year = 2026;
    model.holiday_calendar_has_next_year = true;
    for (int tab = 0; tab < 3; ++tab) {
        model.calendar_manager_tab = tab;
        for (int i = 0; i < 3; ++i)
            check_hit(hit_center(&model, ptc_ui_calendar_manager_tab_rect(i)),
                PTC_UI_HIT_CALENDAR_MANAGER_TAB, i, "calendar tab touch target");
        check_hit(hit_center(&model, ptc_ui_calendar_manager_shoulder_rect(-1)),
            PTC_UI_HIT_CALENDAR_MANAGER_TAB, (tab + 2) % 3, "L touch changes tab");
        check_hit(hit_center(&model, ptc_ui_calendar_manager_shoulder_rect(1)),
            PTC_UI_HIT_CALENDAR_MANAGER_TAB, (tab + 1) % 3, "R touch changes tab");
    }
    model.calendar_manager_tab = 0;
    check_hit(hit_center(&model, ptc_ui_calendar_manager_back_rect()),
        PTC_UI_HIT_CALENDAR_MANAGER_NAV, PTC_UI_CALENDAR_BACK, "navigation back touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_YEAR, false, 1000, "first year cannot step back");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_YEAR, true, 1000, "next year is touchable");
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_PAGE, false, 1000, "first schedule page has no previous");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_PAGE, true, 1000, "next schedule page is touchable");
    model.holiday_calendar_page = 1;
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_PAGE, true, 1000, "last page can step back");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_PAGE, false, 1000, "schedule paging stops at year boundary");
    model.holiday_calendar_year = 2027;
    model.holiday_calendar_has_previous_year = true;
    model.holiday_calendar_has_next_year = false;
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_YEAR, true, 1000, "previous year is touchable");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_YEAR, false, 1000, "last year cannot step forward");

    model.calendar_manager_tab = 1;
    model.calendar_manager_count = 9;
    model.status_loaded = true;
    model.status_updated_at = 1000;
    for (int row = 0; row < PTC_UI_CALENDAR_REGION_PAGE_SIZE; ++row)
        check_hit(hit_center(&model, ptc_ui_calendar_manager_row_rect(row)),
            PTC_UI_HIT_CALENDAR_MANAGER_ROW, row, "each of six region rows has a touch target");
    check_true(ptc_ui_calendar_select_index(&model, 7), "select second-page region");
    check_int(model.calendar_manager_page, 1, "region list uses six entries per page");
    check_int(ptc_ui_calendar_row_index(&model, 1), 7, "row hit uses the displayed page");
    check_hit(hit_center(&model, ptc_ui_calendar_manager_row_rect(3)), PTC_UI_HIT_NONE, 0,
        "unpopulated row has no touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_PAGE, true, 1000, "previous region page is touchable");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_PAGE, false, 1000, "last region page has no next page");
    check_calendar_action(&model, PTC_UI_CALENDAR_APPLY, false, 1000, "invalid selection cannot apply");
    snprintf(model.calendar_pending_option_id, sizeof(model.calendar_pending_option_id), "example");
    check_calendar_action(&model, PTC_UI_CALENDAR_APPLY, true, 1120, "apply accepts status aged 120 seconds");
    check_calendar_action(&model, PTC_UI_CALENDAR_APPLY, false, 1121, "apply rejects stale status");
    model.disable_flag_present = true;
    check_calendar_action(&model, PTC_UI_CALENDAR_APPLY, false, 1000, "emergency stop blocks apply");
    model.disable_flag_present = false;
    model.waiting = true;
    check_calendar_action(&model, PTC_UI_CALENDAR_APPLY, false, 1000, "apply waits for pending requests");
    check_calendar_action(&model, PTC_UI_CALENDAR_REFRESH, false, 1000, "refresh is disabled while waiting");
    check_calendar_action(&model, PTC_UI_CALENDAR_BACK, true, 1000, "footer back works while waiting");
    check_true(ptc_ui_cancel_overlay(&model), "calendar manager can close while refreshing");
    check_int(model.overlay, PTC_UI_OVERLAY_NONE, "calendar back restores holiday editor");
    model.waiting = false;
    for (int page = PTC_UI_PLAN_PAGE_WEEKLY; page <= PTC_UI_PLAN_PAGE_EYE_CARE; ++page) {
        model.plan_page = (PtcUiPlanPage)page;
        check_hit(hit_center(&model, ptc_ui_parent_subpage_footer_rect(0)),
            PTC_UI_HIT_PARENT_BACK, 0, "every plan editor has the rendered back target");
        check_hit(hit_center(&model, ptc_ui_parent_subpage_footer_rect(1)),
            PTC_UI_HIT_PARENT_REFRESH, 0, "every plan editor has the rendered refresh target");
    }
    PtcUiRect skip = ptc_ui_eye_care_page_skip_rect();
    PtcUiRect rules = ptc_ui_eye_care_page_rules_rect();
    PtcUiRect discard = ptc_ui_eye_care_page_discard_rect();
    PtcUiRect save = ptc_ui_eye_care_page_save_rect();
    PtcUiRect refresh = ptc_ui_parent_subpage_footer_rect(1);
    check_true(skip.x >= refresh.x + refresh.w && skip.y + skip.h <= 651,
        "eye care skip lives in the right status card above the footer");
    check_true(!rects_overlap(discard, save) && discard.y + discard.h <= 651 && save.y + save.h <= 651,
        "eye care discard and save sit side by side above the footer");
    check_hit(hit_center(&model, rules), PTC_UI_HIT_EYE_CARE_PAGE_RULES, 0,
        "eye care rules button is touchable");
    check_hit(hit_center(&model, discard), PTC_UI_HIT_EYE_CARE_PAGE_DISCARD, 0,
        "eye care discard button is touchable");
    check_hit(hit_center(&model, save), PTC_UI_HIT_EYE_CARE_PAGE_SAVE, 0,
        "eye care save button is touchable");
    model.eye_care_policy.enabled = true;
    snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "resting");
    check_hit(hit_center(&model, skip), PTC_UI_HIT_EYE_CARE_PAGE_SKIP, 0,
        "resting eye care skip keeps its own touch target");
    model.overlay = PTC_UI_OVERLAY_EYE_CARE_RULES;
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
        "eye care rules modal provides touch back");
    model.overlay = PTC_UI_OVERLAY_NONE;
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_REGION_CALENDAR_MANAGER), "地区日历管理") == 0,
        "simplified region calendar label");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_TRADITIONAL);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_REGION_CALENDAR_MANAGER), "地區日曆管理") == 0,
        "traditional region calendar label");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_ENGLISH);
    check_true(strcmp(ptc_ui_text(PTC_UI_T_REGION_CALENDAR_MANAGER), "Region calendars") == 0,
        "english region calendar label");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
}

static void test_calendar_update_tab(void)
{
    PtcUiModel model = {0};
    model.view = PTC_UI_PARENT;
    model.overlay = PTC_UI_OVERLAY_CALENDAR_MANAGER;
    model.calendar_manager_tab = 2;

    check_calendar_action(&model, PTC_UI_CALENDAR_CHECK, true, 1000, "manual check touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_STARTUP, true, 1000, "startup switch touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_FORMAT, true, 1000, "format help touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_SCAN, true, 1000, "rescan touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_REFRESH, true, 1000, "footer refresh touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_IMPORT, false, 1000, "empty list cannot import");
    check_hit(hit_center(&model, ptc_ui_calendar_import_row_rect(0)), PTC_UI_HIT_NONE, 0,
        "empty list does not present invisible hit targets");

    ptc_ui_calendar_move_sources_focus(&model, 0, 1);
    check_int(model.calendar_sources_focus, PTC_UI_CALENDAR_FOCUS_STARTUP, "down focuses startup switch");
    ptc_ui_calendar_move_sources_focus(&model, 1, 0);
    check_int(model.calendar_sources_focus, PTC_UI_CALENDAR_FOCUS_SCAN, "empty right panel focuses rescan");
    ptc_ui_calendar_move_sources_focus(&model, 0, -1);
    check_int(model.calendar_sources_focus, PTC_UI_CALENDAR_FOCUS_FORMAT, "up reaches format button");

    model.calendar_manager_count = 10;
    check_true(ptc_ui_calendar_select_index(&model, 4), "select first item on the second import page");
    check_int(model.calendar_manager_page, 1, "import uses four entries per page");
    for (int row = 0; row < PTC_UI_CALENDAR_IMPORT_PAGE_SIZE; ++row) {
        check_int(ptc_ui_calendar_row_index(&model, row), 4 + row, "hit indices use four entries per page");
        check_hit(hit_center(&model, ptc_ui_calendar_import_row_rect(row)),
            PTC_UI_HIT_CALENDAR_MANAGER_ROW, row, "each of four file rows is touchable");
    }
    check_calendar_action(&model, PTC_UI_CALENDAR_PREV_PAGE, true, 1000, "previous import page touch target");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_PAGE, true, 1000, "next import page touch target");
    check_true(ptc_ui_calendar_select_index(&model, 8), "list navigation crosses the page boundary");
    check_int(model.calendar_manager_page, 2, "third import page");
    check_int(ptc_ui_calendar_row_index(&model, 2), -1, "partial page exposes only existing rows");
    check_calendar_action(&model, PTC_UI_CALENDAR_NEXT_PAGE, false, 1000, "last import page has no next page");
    snprintf(model.calendar_pending_file, sizeof(model.calendar_pending_file), "region.json");
    check_calendar_action(&model, PTC_UI_CALENDAR_IMPORT, true, 1000, "validated import touch target");
    model.update_busy = true;
    check_calendar_action(&model, PTC_UI_CALENDAR_CHECK, false, 1000, "manual check shares update lock");
    check_calendar_action(&model, PTC_UI_CALENDAR_STARTUP, true, 1000, "startup preference is independent of updater");
    check_calendar_action(&model, PTC_UI_CALENDAR_REFRESH, true, 1000, "Y refresh is independent of updater");
    model.update_busy = false;
    model.calendar_check_unavailable = true;
    check_calendar_action(&model, PTC_UI_CALENDAR_CHECK, false, 1000, "offline profile disables online check");
    check_calendar_action(&model, PTC_UI_CALENDAR_STARTUP, false, 1000, "offline profile disables startup check");
    check_calendar_action(&model, PTC_UI_CALENDAR_SCAN, true, 1000, "offline profile can scan SD files");
    model.waiting = true;
    check_calendar_action(&model, PTC_UI_CALENDAR_SCAN, false, 1000, "scan waits for pending requests");
    check_calendar_action(&model, PTC_UI_CALENDAR_IMPORT, false, 1000, "import waits for pending requests");
    model.overlay = PTC_UI_OVERLAY_CALENDAR_FORMAT;
    check_hit(hit_center(&model, ptc_ui_cancel_rect(model.overlay)),
        PTC_UI_HIT_OVERLAY_CANCEL, 0, "format help provides touch back");
    check_hit(hit_center(&model, ptc_ui_calendar_manager_tab_rect(0)),
        PTC_UI_HIT_NONE, 0, "format help blocks underlying tab touches");
    check_true(ptc_ui_cancel_overlay(&model), "format help can close while refreshing");
    check_int(model.overlay, PTC_UI_OVERLAY_CALENDAR_MANAGER, "format back restores calendar manager");
    check_int(model.calendar_manager_selected, 8, "format back preserves selected file");
    check_int(model.calendar_manager_page, 2, "format back preserves file page");
}

static void test_calendar_rule_editor_entries(void)
{
    PtcUiModel model = {0};
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
    model.bedtime_section = PTC_UI_BEDTIME_CALENDAR;
    model.bedtime_dirty = model.school_dirty = true;
    model.draft_bedtime_policy.calendar_enabled = true;
    model.draft_school_policy.pause_on_holidays = true;
    PtcBedtimePolicy bedtime = model.draft_bedtime_policy;
    PtcSchoolPolicy school = model.draft_school_policy;

    for (int field = 1; field <= 2; ++field) {
        model.selected_index = field;
        ptc_ui_move_bedtime_focus(&model, 0, 1);
        check_int(model.selected_index, PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD, "down from bedtime rule reaches calendars");
    }
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 3, "right from calendars reaches discard");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD, "left from discard returns to calendars");
    ptc_ui_move_bedtime_focus(&model, 0, -1);
    check_int(model.selected_index, 2, "up from calendars returns to a rule");

    for (int i = 0; i < 2; ++i) {
        bool school_page = i == 1;
        int field = school_page ? PTC_UI_SCHOOL_CALENDAR : PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD;
        PtcUiBedtimeSection section = school_page ? PTC_UI_BEDTIME_SCHOOL : PTC_UI_BEDTIME_CALENDAR;
        model.bedtime_section = section;
        if (school_page) {
            model.selected_index = PTC_UI_SCHOOL_HOLIDAYS;
            check_int(ptc_ui_school_focus_target(&model, 0, -1), field, "up from school holiday switch reaches calendars");
        }
        model.selected_index = field;
        check_hit(hit_center(&model, ptc_ui_bedtime_field_rect(section, field)),
            PTC_UI_HIT_BEDTIME_FIELD, field, "calendar entry has its own touch target");
        model.waiting = true;
        check_true(!ptc_ui_open_calendar_manager(&model), "editor entry waits for pending requests");
        model.waiting = false;
        model.disable_flag_present = true;
        check_true(ptc_ui_open_calendar_manager(&model), "editor entry opens in read-only mode");
        check_true(ptc_ui_cancel_overlay(&model), "calendar manager returns to its editor");
        check_int(model.bedtime_section, section, "return preserves editor section");
        check_int(model.selected_index, field, "return preserves focus");
        check_true(model.bedtime_dirty && model.school_dirty &&
            memcmp(&model.draft_bedtime_policy, &bedtime, sizeof(bedtime)) == 0 &&
            memcmp(&model.draft_school_policy, &school, sizeof(school)) == 0, "calendar round trip preserves both drafts");
    }
}

static void test_calendar_nearest_page(void)
{
    PtcUiModel model;
    PtcImportedCalendarYear data;
    uint16_t jan1;
    int distance;
    memset(&model, 0, sizeof(model));
    model.calendar_builtin = true;
    ptc_day_index_from_date(2026, 10, 4, &model.day_index);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, &distance), 1,
        "October opens the page containing the current National Day holiday");
    check_int(distance, 0, "current holiday has zero distance");
    ptc_day_index_from_date(2026, 5, 9, &model.day_index);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, &distance), 0,
        "makeup workday selects its holiday arrangement row");
    check_int(distance, 0, "builtin makeup day counts as a current arrangement");
    ptc_day_index_from_date(2027, 1, 1, &model.day_index);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 0,
        "new year opens the first page of the new calendar");
    model.holiday_calendar_year = 2026;
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 1,
        "explicit prior year retains its final arrangement page");
    model.calendar_builtin = false;
    memset(&data, 0, sizeof(data));
    data.year = 2028;
    model.holiday_calendar_data = &data;
    ptc_day_index_from_date(2028, 1, 1, &jan1);
    data.group_count = 5;
    for (int i = 0; i < 5; ++i) {
        data.groups[i].first_day_index = (uint16_t)(jan1 + i * 20);
        data.groups[i].last_day_index = (uint16_t)(jan1 + i * 20 + 2);
    }
    model.day_index = (uint16_t)(jan1 + 81);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 1,
        "imported current holiday selects its displayed page");
    data.days[10] = PTC_CALENDAR_DAY_MAKEUP_WORKDAY;
    model.day_index = (uint16_t)(jan1 + 10);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 1,
        "imported workdays follow holiday groups in the displayed row order");
    data.days[10] = PTC_CALENDAR_DAY_ORDINARY;
    model.day_index = (uint16_t)(jan1 + 71);
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 1,
        "equal date distances prefer the upcoming holiday");
    memset(&data, 0, sizeof(data));
    data.year = 2028;
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 0,
        "empty imported calendar opens its empty first page");
    model.holiday_calendar_data = NULL;
    check_int(ptc_ui_holiday_calendar_nearest_page(&model, NULL), 0,
        "unreadable calendar has a safe first page");
    check_int(ptc_ui_today_card_rect(6).w, ptc_ui_today_card_rect(4).w,
        "today eye care skip has the same width as its neighboring actions");
}

static void test_dock_editor_preview(void)
{
    PtcUiModel m = {0}, saved;
    PtcDockPolicy draft = {false, true, 94};
    PtcUiDockPreview p;
    m.status_loaded = m.dock_available = m.undocked_usage_available = true;
    m.status_updated_at = 1000;
    m.undocked_used_minutes = 30;
    m.dock_policy = (PtcDockPolicy){true, true, 0};
    saved = m;
    ptc_ui_project_dock_policy(&m, &m.dock_policy, 1000, &p);
    check_true(p.state == PTC_UI_DOCK_PREVIEW_REQUIRED && p.remaining_known && p.remaining_minutes == 0,
        "current TV-only policy remains distinct from emergency preview");
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_true(p.state == PTC_UI_DOCK_PREVIEW_ALLOWED && p.usage_known && p.remaining_minutes == 64,
        "94-minute draft with 30-minute use previews 64 remaining");
    draft.undocked_daily_minutes = 30;
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_true(p.state == PTC_UI_DOCK_PREVIEW_REQUIRED && p.remaining_minutes == 0,
        "draft at consumed allowance requires TV");
    draft.undocked_daily_minutes = 5;
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_true(p.state == PTC_UI_DOCK_PREVIEW_REQUIRED && p.remaining_minutes == 0,
        "below-consumed draft clamps to zero");
    check_true(memcmp(&m, &saved, sizeof(m)) == 0, "preview never changes live policy, draft or usage");
    m.undocked_usage_available = false;
    draft.undocked_daily_minutes = 94;
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_true(p.state == PTC_UI_DOCK_PREVIEW_USAGE_UNKNOWN && !p.usage_known && !p.remaining_known,
        "unknown usage cannot promise allowance or report zero");
    m.dock_waived_today = true;
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_int(p.state, PTC_UI_DOCK_PREVIEW_WAIVED, "today waiver takes priority over edited allowance");
    m.dock_waived_today = false;
    draft.undocked_limit_enabled = false;
    ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
    check_int(p.state, PTC_UI_DOCK_PREVIEW_OFF, "disabled policy has no non-TV restriction");
    for (int scenario = 0; scenario < 4; ++scenario) {
        m = saved;
        if (scenario == 0) m.status_updated_at = 879;
        if (scenario == 1) m.status_updated_at = 1001;
        if (scenario == 2) m.quota_refresh_failed = true;
        if (scenario == 3) m.waiting = true;
        ptc_ui_project_dock_policy(&m, &draft, 1000, &p);
        check_true(p.state == PTC_UI_DOCK_PREVIEW_UNKNOWN && !p.usage_known && !p.remaining_known,
            "stale, future, failed or pending status cannot predict allowance");
    }
}

static void test_dock_ui(void)
{
    PtcUiModel model = {0};
    char text[256];
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.status_loaded = model.dock_available = model.undocked_usage_available = true;
    model.status_updated_at = 1000;
    model.dock_policy.undocked_limit_enabled = true;
    model.dock_policy.undocked_daily_minutes = 30;
    model.draft_dock_policy = model.dock_policy;
    model.undocked_used_minutes = 10;
    model.undocked_remaining_minutes = 20;
    snprintf(model.operation_mode, sizeof(model.operation_mode), "undocked");
    PtcUiRect card = ptc_ui_plan_card_rect(5);
    check_hit(ptc_ui_hit_test_at(&model, card.x + 5, card.y + 5, 1000), PTC_UI_HIT_PARENT_CARD, 5, "dock plan card touch");
    model.selected_index = 4;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 5, "controller reaches dock plan");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 6, "controller reaches buffer after dock");
    model.plan_page = PTC_UI_PLAN_PAGE_DOCK;
    for (int i = 0; i < 6; ++i) {
        PtcUiRect field = ptc_ui_dock_field_rect(i);
        check_hit(ptc_ui_hit_test_at(&model, field.x + 5, field.y + 5, 1000), PTC_UI_HIT_DOCK_FIELD, i, "dock field touch");
    }
    {
        PtcUiRect row0 = ptc_ui_dock_field_rect(0);
        PtcUiRect row1 = ptc_ui_dock_field_rect(1);
        PtcUiRect row2 = ptc_ui_dock_field_rect(2);
        PtcUiRect rules_pill = ptc_ui_dock_field_rect(5);
        PtcUiRect waive = ptc_ui_dock_field_rect(4);
        PtcUiRect discard = ptc_ui_dock_field_rect(9);
        PtcUiRect save = ptc_ui_dock_field_rect(3);
        check_true(!rects_overlap(row0, row1) && !rects_overlap(row1, row2),
            "dock mode rows do not overlap");
        check_true(row2.y + row2.h <= 651, "dock mode rows stay inside the stage");
        check_true(rules_pill.x >= 814 && rules_pill.y + rules_pill.h <= 651,
            "dock rules pill sits in the right exception card");
        check_true(!rects_overlap(waive, rules_pill) && waive.x >= 814 && waive.y + waive.h <= 651,
            "dock waive lives inside the right exception card");
        check_true(!rects_overlap(discard, save) && discard.y + discard.h <= 651 && save.y + save.h <= 651,
            "dock discard and save live in the right column above the footer");
        check_hit(hit_center(&model, waive), PTC_UI_HIT_DOCK_FIELD, 4, "dock waive hits dock field");
        check_hit(hit_center(&model, discard), PTC_UI_HIT_DOCK_FIELD, 9, "dock discard hits dock field");
        check_hit(hit_center(&model, save), PTC_UI_HIT_DOCK_FIELD, 3, "dock save hits dock field");
        for (int p = 0; p < 4; ++p)
            check_hit(hit_center(&model, ptc_ui_dock_preset_rect(p)), PTC_UI_HIT_DOCK_PRESET, p, "dock preset hits");
        check_hit(hit_center(&model, ptc_ui_dock_step_rect(0)), PTC_UI_HIT_DOCK_STEP, 0, "dock dec step hits");
        check_hit(hit_center(&model, ptc_ui_dock_step_rect(1)), PTC_UI_HIT_DOCK_STEP, 1, "dock inc step hits");
        check_hit(hit_center(&model, ptc_ui_dock_value_rect()), PTC_UI_HIT_DOCK_VALUE, 0, "dock value pill hits");
    }
    model.overlay = PTC_UI_OVERLAY_DOCK_RULES;
    PtcUiRect dock_rules_cancel = ptc_ui_cancel_rect(model.overlay);
    check_true(dock_rules_cancel.w > 0 && dock_rules_cancel.h > 0, "dock rules overlay provides cancel button");
    check_hit(hit_center(&model, dock_rules_cancel), PTC_UI_HIT_OVERLAY_CANCEL, 0, "dock rules overlay cancel is touchable");
    model.overlay = PTC_UI_OVERLAY_NONE;
    check_true(!ptc_ui_dock_save_requires_hold(&model, 1000), "safe quota does not require hold");
    model.draft_dock_policy.force_docked = true;
    check_true(ptc_ui_dock_dirty(&model) && ptc_ui_dock_save_requires_hold(&model, 1000), "force requires hold while handheld");
    snprintf(model.operation_mode, sizeof(model.operation_mode), "docked");
    check_true(!ptc_ui_dock_save_requires_hold(&model, 1000), "TV mode can save without immediate hold");
    check_true(ptc_ui_dock_save_requires_hold(&model, 1201), "stale dock status requires conservative hold");
    model.dock_waived_today = true;
    check_true(!ptc_ui_dock_save_requires_hold(&model, 1000), "today waiver survives editing rules");
    model.dock_waived_today = false;
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        ptc_ui_format_dock_usage(&model, 1000, text, sizeof(text));
        check_true(strstr(text, "10") && strstr(text, "20"), "three language dock use projection");
        ptc_ui_format_dock_usage(&model, 1201, text, sizeof(text));
        check_true(strcmp(text, ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM)) == 0, "stale dock usage hidden");
        model.draft_dock_policy.force_docked = false;
        model.draft_dock_policy.undocked_daily_minutes = 1410;
        ptc_ui_format_dock_preview(&model, 1000, text, sizeof(text));
        check_true(strstr(text, "1400") != NULL, "draft preview subtracts recorded non-TV usage");
        model.draft_dock_policy.undocked_daily_minutes = 5;
        ptc_ui_format_dock_preview(&model, 1000, text, sizeof(text));
        check_true(strstr(text, "0") != NULL, "exhausted draft preview clamps to zero");
        model.undocked_usage_available = false;
        ptc_ui_format_dock_preview(&model, 1000, text, sizeof(text));
        check_true(strcmp(text, ptc_ui_text(PTC_UI_T_DOCK_PREVIEW_UNKNOWN)) == 0, "unknown usage never projects a false zero");
        model.undocked_usage_available = true;
        ptc_ui_format_dock_preview(&model, 1201, text, sizeof(text));
        check_true(strcmp(text, ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM)) == 0, "stale draft preview is unknown");
    }
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    model.dock_dirty = true;
    model.draft_dock_policy.undocked_daily_minutes = 15;
    check_true(ptc_ui_apply_result_json(&model,
        "{\"version\":1,\"request_id\":\"dock-ui\",\"type\":\"status\",\"status\":\"ok\",\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,\"remaining_available\":true,\"remaining_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0,\"dock\":{\"available\":true,\"force_docked\":false,\"undocked_limit_enabled\":true,\"undocked_daily_minutes\":40}},\"completed_at\":1000}"), "dock refresh parses");
    check_int(model.draft_dock_policy.undocked_daily_minutes, 15, "status refresh retains draft");
    check_true(ptc_ui_apply_result_json(&model,
        "{\"version\":1,\"request_id\":\"old\",\"type\":\"status\",\"status\":\"ok\",\"state\":{\"day_index\":2380,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,\"remaining_available\":true,\"remaining_minutes\":20,\"play_timer_enabled\":1,\"restricted_now\":0},\"completed_at\":1000}"), "old result parses");
    check_true(!model.dock_available, "missing dock state stays unavailable");
}

static void test_config_backup_layout(void)
{
    PtcUiModel notifications = {0};
    notifications.view = PTC_UI_PARENT; notifications.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
    for(int index=0; index<PTC_UI_NOTIFICATION_OPTION_COUNT; ++index) {
        PtcUiRect row=ptc_ui_notification_option_rect(index);
        check_hit(hit_center(&notifications,row),PTC_UI_HIT_NOTIFICATION_OPTION,index,"notification row maps pad and touch to same choice");
        check_true(!rects_overlap(row,ptc_ui_confirm_rect(notifications.overlay)) &&
            !rects_overlap(row,ptc_ui_cancel_rect(notifications.overlay)),"notification switch rows separated from footer");
        for (int other = 0; other < index; ++other)
            check_true(!rects_overlap(row, ptc_ui_notification_option_rect(other)), "notification controls do not overlap");
    }
    check_true(ptc_ui_notification_option_rect(-1).w == 0 &&
        ptc_ui_notification_option_rect(PTC_UI_NOTIFICATION_OPTION_COUNT).w == 0 &&
        ptc_ui_confirm_rect(notifications.overlay).w == 0, "no sound row or duplicate confirmation target");
    check_hit(hit_center(&notifications, ptc_ui_cancel_rect(notifications.overlay)),
        PTC_UI_HIT_OVERLAY_CANCEL, 0, "notification footer back target is independent");
    check_hit(hit_center(&notifications, ptc_ui_advanced_back_rect()),
        PTC_UI_HIT_OVERLAY_CANCEL, 0, "notification top back target cancels overlay");
    PtcUiRect preview = ptc_ui_notification_preview_rect();
    PtcUiRect preview_b = ptc_ui_notification_preview_screen_rect(1);
    check_true(preview.w * 9 == preview.h * 16 && preview_b.w * 9 == preview_b.h * 16,
        "both side-by-side notification screens keep exact 16:9 aspect ratio");
    check_true(!rects_overlap(preview, preview_b), "side-by-side notification screens do not overlap");
    check_hit(hit_center(&notifications, preview), PTC_UI_HIT_NONE, 0,
        "illustrated system buttons do not trigger real actions");
    check_hit(hit_center(&notifications, preview_b), PTC_UI_HIT_NONE, 0,
        "second illustrated screen does not trigger real actions");
    for (int i = 0; i < 2; ++i) {
        PtcUiRect tab = ptc_ui_notification_preview_tab_rect(i);
        PtcUiRect card = ptc_ui_notification_preview_card_rect(i);
        PtcUiRect scr = ptc_ui_notification_preview_screen_rect(i);
        check_hit(hit_center(&notifications, tab), PTC_UI_HIT_NOTIFICATION_PREVIEW, i,
            "preview card header has an independent touch target");
        check_true(!rects_overlap(tab, scr) && !rects_overlap(tab, ptc_ui_cancel_rect(notifications.overlay)),
            "preview tabs do not cover the screen or footer");
        check_true(ptc_ui_rect_contains(card, scr.x, scr.y) &&
            ptc_ui_rect_contains(card, scr.x + scr.w - 1, scr.y + scr.h - 1),
            "each simulated screen stays inside its comparison card");
        for (int j = 0; j < PTC_UI_NOTIFICATION_OPTION_COUNT; ++j)
            check_true(!rects_overlap(tab, ptc_ui_notification_option_rect(j)),
                "preview tabs do not change notification controls");
    }
    PtcUiRect preview_group = ptc_ui_notification_preview_group_rect();
    PtcUiRect verification = ptc_ui_notification_verification_rect();
    check_true(!rects_overlap(ptc_ui_notification_preview_card_rect(0), ptc_ui_notification_preview_card_rect(1)),
        "side-by-side notification comparison cards do not overlap");
    check_true(!rects_overlap(verification, preview_group) &&
        !rects_overlap(verification, ptc_ui_cancel_rect(notifications.overlay)),
        "verification workflow is distinct from preview and back action");
    for (int i = PTC_UI_NOTIFICATION_PROBE; i < PTC_UI_NOTIFICATION_OPTION_COUNT; ++i) {
        PtcUiRect action = ptc_ui_notification_option_rect(i);
        check_true(ptc_ui_rect_contains(verification, action.x, action.y) &&
            ptc_ui_rect_contains(verification, action.x + action.w - 1, action.y + action.h - 1),
            "both validation steps belong to the same workflow group");
    }
    for (int i = 0; i < 3; ++i) {
        PtcUiRect info = ptc_ui_notification_info_rect(i);
        check_hit(hit_center(&notifications, info), PTC_UI_HIT_NONE, 0,
            "linked descriptions and receipt box remain read-only");
        for (int j = 0; j < PTC_UI_NOTIFICATION_OPTION_COUNT; ++j)
            check_true(!rects_overlap(info, ptc_ui_notification_option_rect(j)),
                "descriptions and receipt stay separate from interactive controls");
        for (int j = 0; j < i; ++j)
            check_true(!rects_overlap(info, ptc_ui_notification_info_rect(j)), "information boxes do not overlap");
    }
    check_true(ptc_ui_notification_info_rect(-1).w == 0 && ptc_ui_notification_info_rect(3).w == 0,
        "invalid notification information card has no geometry");
    for (int i = 0; i < 11; ++i) {
        int group = i < 4 ? 0 : i < 9 ? 1 : 2;
        PtcUiRect section = ptc_ui_config_backup_group_rect(group);
        PtcUiRect field = ptc_ui_config_backup_field_rect(i);
        check_true(field.y >= section.y + 38 && field.y + field.h <= section.y + section.h,
            "backup checkbox stays below its section heading and inside card");
        check_true(!rects_overlap(section, ptc_ui_config_backup_field_rect(14)),
            "restore action is separate from selection sections");
    }
    check_int(PTC_CONFIG_BACKUP_GROUPS, 13, "config backup has 13 groups");
    check_int(PTC_CONFIG_BACKUP_ALL, 8191, "config backup all mask covers 13 groups");
    PtcUiRect pc_sec = ptc_ui_config_backup_group_rect(2);
    PtcUiRect pc_rect = ptc_ui_config_backup_field_rect(21);
    check_true(pc_rect.y >= pc_sec.y + 38 && pc_rect.y + pc_rect.h <= pc_sec.y + pc_sec.h &&
        pc_rect.x >= pc_sec.x && pc_rect.x + pc_rect.w <= pc_sec.x + pc_sec.w,
        "passcodes backup checkbox stays inside security section card");
    PtcUiModel model = {0}; model.view = PTC_UI_PARENT; model.overlay = PTC_UI_OVERLAY_CONFIG_BACKUP;
    model.config_backup_ready = model.config_today_available = model.config_pin_available = true;
    model.config_school_available = model.config_passcodes_available = true;
    model.config_backup_tab = 1;
    for (int i = 0; i < 2; ++i) {
        PtcUiRect key = ptc_ui_config_backup_shoulder_rect(i);
        check_hit(hit_center(&model, key), PTC_UI_HIT_CONFIG_BACKUP_FIELD, 16 + i, "tab 1 backup shoulder key is touchable");
        check_true(!rects_overlap(key, ptc_ui_config_backup_field_rect(16)), "backup shoulder does not overlap tab 0");
        check_true(!rects_overlap(key, ptc_ui_config_backup_field_rect(17)), "backup shoulder does not overlap tab 1");
    }
    int tab1_indices[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 19, 20, 21};
    int n_tab1 = sizeof(tab1_indices) / sizeof(tab1_indices[0]);
    for (int idx = 0; idx < n_tab1; ++idx) {
        int i = tab1_indices[idx];
        PtcUiRect rect = ptc_ui_config_backup_field_rect(i);
        check_hit(hit_center(&model, rect), PTC_UI_HIT_CONFIG_BACKUP_FIELD, i, "tab 1 backup control is touchable");
        for (int jdx = idx + 1; jdx < n_tab1; ++jdx) {
            int j = tab1_indices[jdx];
            check_true(!rects_overlap(rect, ptc_ui_config_backup_field_rect(j)), "tab 1 backup controls do not overlap");
        }
    }
    model.config_backup_tab = 0;
    check_true(!rects_overlap(ptc_ui_config_backup_group_rect(3), ptc_ui_config_backup_field_rect(18)),
        "installation restore button stays outside the snapshot status card");
    int tab0_indices[] = {13, 15, 16, 17, 18};
    int n_tab0 = sizeof(tab0_indices) / sizeof(tab0_indices[0]);
    for (int idx = 0; idx < n_tab0; ++idx) {
        int i = tab0_indices[idx];
        PtcUiRect rect = ptc_ui_config_backup_field_rect(i);
        check_hit(hit_center(&model, rect), PTC_UI_HIT_CONFIG_BACKUP_FIELD, i, "tab 0 backup control is touchable");
        for (int jdx = idx + 1; jdx < n_tab0; ++jdx) {
            int j = tab0_indices[jdx];
            check_true(!rects_overlap(rect, ptc_ui_config_backup_field_rect(j)), "tab 0 backup controls do not overlap");
        }
    }
    model.overlay = PTC_UI_OVERLAY_NONE; model.parent_page = PTC_UI_PARENT_SETTINGS;
    check_hit(hit_center(&model, ptc_ui_settings_card_rect(5)), PTC_UI_HIT_PARENT_CARD, 5, "sixth settings card has matching hit area");
    check_hit(hit_center(&model, ptc_ui_settings_language_rect()), PTC_UI_HIT_PARENT_CARD, 6, "settings UI language bar has matching hit area");
    for (int i = 0; i < 6; ++i) {
        check_true(!rects_overlap(ptc_ui_settings_card_rect(i), ptc_ui_settings_language_rect()),
                   "settings UI language bar does not overlap action cards");
    }
    check_true(!rects_overlap(ptc_ui_settings_language_rect(), ptc_ui_parent_footer_rect(0)),
               "settings UI language bar stays above footer");
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    check_hit(hit_center(&model, ptc_ui_support_card_rect(3)), PTC_UI_HIT_PARENT_CARD, 3, "support backup card has matching hit area");
}

static void test_today_settings_links(void)
{
    PtcUiModel model;
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_TODAY;
    check_hit(hit_center(&model, ptc_ui_header_language_rect()), PTC_UI_HIT_LANGUAGE_SWITCH, 0, "parent today header language switcher");
    const PtcUiPlanPage pages[] = {PTC_UI_PLAN_PAGE_EYE_CARE, PTC_UI_PLAN_PAGE_BEDTIME, PTC_UI_PLAN_PAGE_DOCK};
    for (int i = 8; i <= 10; ++i) {
        PtcUiRect card = ptc_ui_today_status_rect(i);
        check_hit(hit_center(&model, card), PTC_UI_HIT_PARENT_CARD, i, "today status touch opens the matching settings");
        check_int(ptc_ui_today_operation(i), PTC_UI_OPERATION_NONE, "status shortcut never maps to control write");
        model.selected_index = i;
        check_true(ptc_ui_open_today_settings(&model, i), "today status opens settings");
        check_int(model.plan_page, pages[i - 8], "status routes to corresponding policy");
        check_true(ptc_ui_return_today_settings(&model), "settings back restores today origin");
        check_int(model.selected_index, i, "back restores original status focus");
        check_true(!ptc_ui_return_today_settings(&model), "return context consumed once");
    }
    model.selected_index = 0;
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 8, "left from quota reaches the adjacent guardian settings");
    model.selected_index = 2;
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 0, "left from unlimited quota returns to set allowance");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 8, "left from allowance enters status column");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 8, "eye care stays focused above the status column");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 9, "down traverses bedtime status");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 10, "down traverses TV status");
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_true(model.parent_footer_focused, "status column reaches footer");
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 10, "footer returns to last status");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 5, "right returns to adjacent operations");
    model.dock_dirty = true;
    model.draft_dock_policy.undocked_daily_minutes = 1410;
    check_true(ptc_ui_open_today_settings(&model, 10), "open dirty TV settings");
    check_int(model.draft_dock_policy.undocked_daily_minutes, 1410, "jump preserves unsaved draft");
    ptc_ui_return_today_settings(&model);
    model.waiting = true;
    check_true(!ptc_ui_open_today_settings(&model, 8), "waiting prevents navigation");
    model.waiting = false;
    model.parent_support_only = true;
    check_true(!ptc_ui_open_today_settings(&model, 8), "support-only session cannot open policy shortcut");
    model.parent_support_only = false;
    model.view = PTC_UI_CHILD;
    check_true(!ptc_ui_open_today_settings(&model, 8), "child cannot open parent settings shortcut");
}

static PtcUiModel today_projection_model(void)
{
    PtcUiModel m;
    memset(&m, 0, sizeof(m));
    m.view = PTC_UI_PARENT; m.parent_page = PTC_UI_PARENT_TODAY;
    m.status_loaded = m.forecast_available = m.played_minutes_available = true;
    m.status_updated_at = 1000; m.day_index = 2380;
    snprintf(m.result_status, sizeof(m.result_status), "ok");
    snprintf(m.setup_phase, sizeof(m.setup_phase), "active");
    m.forecast[0] = (PtcResultForecastDay){.day_index = 2380, .mode = PTC_RULE_MODE_LIMIT, .minutes = 120};
    m.played_minutes = 69;
    for (int i = 0; i < 7; ++i) m.current_week[i] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
    m.dock_available = m.undocked_usage_available = true;
    snprintf(m.operation_mode, sizeof(m.operation_mode), "undocked");
    m.dock_policy = (PtcDockPolicy){false, true, 30};
    m.undocked_remaining_minutes = 18; m.undocked_used_minutes = 12;
    m.eye_care_policy = (PtcEyeCarePolicy){true, 40, 10};
    snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "playing");
    m.eye_care_used_minutes = 25;
    return m;
}

static void test_overview_layout_and_state(void)
{
    PtcUiModel m = today_projection_model();
    PtcUiOverview overview;
    ptc_ui_project_overview(&m, 1000, m.day_index, 16 * 3600, &overview);
    check_true(overview.available && overview.total_known && overview.total_remaining == 51,
               "overview separates daily balance from the continuous projection");
    char duration[64];
    snprintf(duration, sizeof(duration), ptc_ui_text(PTC_UI_T_U_MIN), 15u);
    check_true(strcmp(overview.value, duration) == 0, "overview stops continuous play at the first eye break");
    m.eye_care_break_id = 7;
    snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "resting");
    m.eye_care_rest_remaining_seconds = 300;
    ptc_ui_project_overview(&m, 1030, m.day_index, 16 * 3600 + 30, &overview);
    check_true(overview.blocked && overview.total_remaining == 51 && strcmp(overview.value, "04:30") == 0,
               "rest keeps the daily balance and independently projects the countdown");
    m.daily_restriction_active = m.dock_restriction_active = m.bedtime_active = true;
    ptc_ui_project_overview(&m, 1030, m.day_index, 16 * 3600 + 30, &overview);
    check_true(overview.reasons == (PTC_UI_STOP_DAILY | PTC_UI_STOP_DOCK | PTC_UI_STOP_BEDTIME | PTC_UI_STOP_EYE),
               "overview retains all concurrent limits");
    ptc_ui_project_overview(&m, 1121, m.day_index, 16 * 3600, &overview);
    check_true(!overview.fresh && !overview.available && !overview.total_known && !overview.reasons,
               "expired overview never exposes an old balance or permission");
    PtcUiRect hero = ptc_ui_child_hero_rect();
    PtcUiRect balance = ptc_ui_child_balance_rect(), previous = {0};
    check_true(balance.x == hero.x && balance.y >= hero.y &&
               balance.y + balance.h == hero.y + hero.h && balance.w == 316,
               "balance block is integrated into the bottom of the left hero column");
    for (int i = 0; i < 3; ++i) {
        PtcUiRect pill = ptc_ui_child_guard_rect(i);
        check_true(pill.x >= balance.x + balance.w && pill.x + pill.w <= hero.x + hero.w &&
                   pill.h == 24 && pill.y + pill.h == hero.y + hero.h - 12,
                   "inline guard pills stay inside the right projection footer strip");
        if (i) check_true(pill.x - (previous.x + previous.w) == 8 && pill.y == previous.y,
                          "inline guard pills share one row and an 8px horizontal gap");
        previous = pill;
    }
    m.view = PTC_UI_CHILD; m.waiting = false;
    m.dock_restriction_active = false;
    m.daily_restriction_active = m.bedtime_active = false;
    child_claim_fixture(&m);
    static const PtcUiHitKind actions[] = {
        PTC_UI_HIT_CHILD_SUBMIT_CODE, PTC_UI_HIT_CHILD_BUFFER, PTC_UI_HIT_HOME_DETAILS, PTC_UI_HIT_CHILD_PARENT
    };
    for (int restricted = 0; restricted <= 1; ++restricted) {
        m.daily_restriction_active = m.bedtime_active = restricted != 0;
        for (int i = 0; i < 4; ++i) {
            check_hit(child_hit(&m, ptc_ui_child_action_rect(i)), actions[i], 0,
                      "child action stays in the same slot before and during a restriction");
        }
    }
    m.bedtime_active = m.daily_restriction_active = false;
    strcpy(m.eye_care_phase, "playing");
    m.school_status.current.active = true;
    ptc_ui_project_overview(&m, child_noon(), m.day_index, 7 * 3600, &overview);
    check_int(overview.reasons, PTC_UI_STOP_SCHOOL, "C05 school only");
    m.bedtime_active = true;
    m.bedtime_start_day_index = m.day_index - 1;
    ptc_ui_project_overview(&m, child_noon(), m.day_index, 7 * 3600, &overview);
    check_int(overview.reasons, PTC_UI_STOP_BEDTIME | PTC_UI_STOP_SCHOOL, "C05 overnight overlaps school");
    m.school_status.current.active = false;
    ptc_ui_project_overview(&m, child_noon(), m.day_index, 7 * 3600, &overview);
    check_int(overview.reasons, PTC_UI_STOP_BEDTIME, "C05 school ending keeps bedtime");
    m.bedtime_active = false;
    m.played_minutes = 120;
    strcpy(m.eye_care_phase, "resting");
    ptc_ui_project_overview(&m, child_noon(), m.day_index, 7 * 3600, &overview);
    check_int(overview.reasons, PTC_UI_STOP_EYE | PTC_UI_STOP_DAILY, "C05 eye and daily");
    strcpy(m.eye_care_phase, "playing");
    ptc_ui_project_overview(&m, child_noon(), m.day_index, 7 * 3600, &overview);
    check_int(overview.reasons, PTC_UI_STOP_DAILY, "C05 eye ending keeps daily");
    m.waiting = true;
    check_hit(hit_center(&m, ptc_ui_child_action_rect(3)), PTC_UI_HIT_NONE, 0, "pending request blocks parent activation");
}

static void test_home_details_status(void)
{
    PtcUiModel m = today_projection_model();
    PtcUiHomeDetailsStatus s;
    const int second = 16 * 3600;
    m.usage_present = true; m.usage_captured_at = 1000;
    m.bedtime_status_available = m.dock_status_available = true;
    m.eye_care_policy.enabled = m.bedtime_policy.enabled = false;
    m.dock_policy.undocked_limit_enabled = false;
    m.forecast[0].mode = PTC_RULE_MODE_UNLIMITED; m.forecast[0].minutes = 0;
    m.daily_buffer_minutes = 0; m.daily_buffer_available = false;
    PtcUiModel original = m;
    for (int language = PTC_UI_LANGUAGE_SIMPLIFIED; language <= PTC_UI_LANGUAGE_ENGLISH; ++language) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)language);
        ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
        check_true(s.fresh && s.usage_available && strstr(s.usage, "69"), "details show fresh direct usage in each language");
        check_true(strcmp(s.quota, ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED)) == 0 && s.usage_progress_percent == 100,
            "unlimited wire zero is never displayed as a zero-minute allowance");
        check_true(s.eye_state == PTC_POLICY_OFF && s.eye_badge == PTC_UI_T_DISABLED_2 &&
            strcmp(s.eye, ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_OFF)) == 0,
            "disabled eye care does not invent a future rest countdown");
        check_true(s.policies.bedtime.state == PTC_POLICY_OFF && s.policies.dock.state == PTC_POLICY_OFF,
            "disabled policies do not show enabled or handheld restriction badges");
        check_true(strcmp(s.buffer, ptc_ui_text(PTC_UI_T_AUTONOMY_STATUS_OFF)) == 0,
            "disabled buffer never offers zero claimable minutes");
        ptc_ui_project_home_details_status(&m, 1120, m.day_index, second, &s);
        check_true(s.usage_available, "details retain the inclusive 120-second boundary");
        ptc_ui_project_home_details_status(&m, 1121, m.day_index, second, &s);
        check_true(!s.fresh && !s.usage_available && !strstr(s.usage, "69") && s.usage_progress_percent == 0,
            "expired details hide old usage and its progress");
        check_true(s.eye_state == PTC_POLICY_UNKNOWN && s.policies.bedtime.state == PTC_POLICY_UNKNOWN &&
            s.policies.dock.state == PTC_POLICY_UNKNOWN, "expired disabled policies require a fresh confirmation");
        ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
        check_true(s.usage_available && s.policies.bedtime.state == PTC_POLICY_OFF,
            "fresh confirmation restores current usage and policy labels");
    }
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    check_true(memcmp(&m, &original, sizeof(m)) == 0, "details projection never modifies saved or current state");
    m.played_minutes = 0;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(s.usage_available && strstr(s.usage, "0"), "known zero usage remains a real observation");
    m.played_minutes_available = false;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(!s.usage_available && !strstr(s.usage, "0"), "missing usage is not known zero");
    m = original; m.home_details_refresh_failed = true;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(!s.fresh && !strstr(s.usage, "69"), "failed refresh suppresses even a young cached counter");
    check_int(s.policies.dock.state, PTC_POLICY_UNKNOWN, "failed refresh cannot revive cached TV state");
    m = original; m.waiting = true;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(!s.fresh && !s.usage_available, "pending refresh does not relabel cached data as current");
    check_int(s.policies.dock.state, PTC_POLICY_UNKNOWN, "pending refresh cannot revive cached TV state");
    m = original;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index + 1, second, &s);
    check_true(!s.fresh && !s.usage_available, "previous-day details cannot become fresh by reopening");
    ptc_ui_project_home_details_status(&m, 999, m.day_index, second, &s);
    check_true(!s.fresh, "clock rollback keeps details unknown");
    m.usage_captured_at = 1001;
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(!s.fresh, "future usage capture is not an observation of the current moment");
    m = original; m.eye_care_policy.enabled = true;
    snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "resting");
    m.eye_care_break_id = 9; m.eye_care_rest_remaining_seconds = 60;
    for (int language = PTC_UI_LANGUAGE_SIMPLIFIED; language <= PTC_UI_LANGUAGE_ENGLISH; ++language) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)language);
        m.eye_care_rest_remaining_seconds = 600;
        ptc_ui_project_home_details_status(&m, 1121, m.day_index, second, &s);
        check_true(!s.fresh && strstr(s.eye, "7:59") && !s.usage_available,
            "stale details retain the real rest countdown but not fresh usage");
        m.home_details_refresh_failed = true;
        ptc_ui_project_home_details_status(&m, 1121, m.day_index, second, &s);
        check_true(strstr(s.eye, "7:59") != NULL, "failed refresh keeps rest countdown");
        m.waiting = true;
        ptc_ui_project_home_details_status(&m, 1121, m.day_index, second, &s);
        check_true(strstr(s.eye, "7:59") != NULL, "pending refresh keeps rest countdown");
        ptc_ui_project_home_details_status(&m, 1600, m.day_index, second, &s);
        check_true(strcmp(s.eye, ptc_ui_text(PTC_UI_T_EYE_CARE_CYCLE_REFRESH)) == 0,
            "expired stale countdown waits for backend confirmation");
        ptc_ui_project_home_details_status(&m, 1121, m.day_index + 1, second, &s);
        check_true(!strstr(s.eye, "7:59"), "cross-day details reject cached countdown");
        ptc_ui_project_home_details_status(&m, 999, m.day_index, second, &s);
        check_true(!strstr(s.eye, "7:59"), "clock rollback rejects cached countdown");
        m.waiting = m.home_details_refresh_failed = false;
    }
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
    m.eye_care_rest_remaining_seconds = 60;
    m.dock_policy.undocked_limit_enabled = true;
    snprintf(m.operation_mode, sizeof(m.operation_mode), "docked");
    ptc_ui_project_home_details_status(&m, 1000, m.day_index, second, &s);
    check_true(s.eye_state == PTC_POLICY_WAITING && s.eye_badge == PTC_UI_T_EYE_CARE_BADGE_RESTING,
        "real resting phase uses its countdown and warning badge");
    check_true(s.policies.mode == PTC_UI_T_DOCK_TV_BADGE && s.policies.dock.state == PTC_POLICY_AVAILABLE,
        "TV mode and known remaining quota come from the backend snapshot");
    ptc_ui_project_home_details_status(&m, 1060, m.day_index, second, &s);
    check_true(s.eye_state == PTC_POLICY_UNKNOWN, "rest deadline does not imply an automatic release");
}

static void test_child_projection_boundaries(void)
{
    PtcUiModel m = today_projection_model();
    child_claim_fixture(&m);
    const int start = (8 * 60 + 16) * 60;
    int64_t now = child_noon();
    PtcUiTodayProjection p;
    PtcUiOverview overview;
    PtcUiHomeDetailsStatus status;
    m.dock_policy.undocked_limit_enabled = false;
    m.eye_care_policy = (PtcEyeCarePolicy){true, 20, 5};
    m.eye_care_used_minutes = 0;
    ptc_ui_project_today(&m, now, m.day_index, start, &p);
    check_true(p.total_remaining == 51 && p.continuous_seconds == 1200 && p.segment_count == 5,
        "C01 08:16 separates continuous time from daily balance");
    const int ends[] = {516, 521, 541, 546, 557};
    for (int i = 0; i < 5; ++i) {
        check_true(p.segments[i].end_second == ends[i] * 60 && p.segments[i].resting == (i % 2 != 0),
            "C01 alternating 08:36, 08:41, 09:01, 09:06, 09:17 boundaries");
    }
    m.eye_care_policy.enabled = false;
    ptc_ui_project_today(&m, now, m.day_index, start, &p);
    check_true(p.continuous_seconds == 51 * 60 && p.stop_second == 547 * 60 && p.segment_count == 1,
        "C02 no eye care ends at 09:07");
    m.eye_care_policy.enabled = true;
    m.eye_care_used_minutes = 17;
    ptc_ui_project_today(&m, now, m.day_index, start, &p);
    check_true(p.continuous_seconds == 180 && p.total_remaining == 51, "C02 17 minutes used in this cycle");
    m.eye_care_used_minutes = 0;
    m.eye_care_break_id = 7;
    strcpy(m.eye_care_phase, "resting");
    m.eye_care_rest_remaining_seconds = 252;
    ptc_ui_project_today(&m, now, m.day_index, start, &p);
    ptc_ui_project_overview(&m, now, m.day_index, start, &overview);
    check_true(p.segments[0].resting && p.segments[0].end_second == start + 252 &&
        !strcmp(overview.value, "04:12") && overview.total_remaining == 51, "C03 start with remaining break");
    ptc_ui_project_home_details_status(&m, now + 121, m.day_index, start + 121, &status);
    check_true(!status.fresh && strstr(status.eye, "2:11"), "C03 known countdown survives stale balance");
    m.eye_care_rest_remaining_seconds = 1;
    ptc_ui_mark_status_updated(&m, now + 251);
    ptc_ui_project_today(&m, now + 252, m.day_index, start + 252, &p);
    ptc_ui_project_overview(&m, now + 252, m.day_index, start + 252, &overview);
    check_true(!p.simulation_available && overview.blocked && !strcmp(overview.value, ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED)),
        "C03 zero waits for a new status");
    strcpy(m.eye_care_phase, "playing");
    ptc_ui_mark_status_updated(&m, now + 253);
    ptc_ui_project_overview(&m, now + 253, m.day_index, start + 253, &overview);
    check_true(overview.available && !overview.blocked, "C03 confirmed playing resumes");

    PtcResultState state;
    char json[32768];
    ptc_result_state_default(&state, m.day_index);
    state.played_minutes_available = true;
    state.played_minutes = 69;
    state.limited_today = 1;
    state.rule_source = "today_override";
    state.forecast[0] = (PtcResultForecastDay){.day_index=m.day_index, .mode=PTC_RULE_MODE_LIMIT,
        .minutes=180, .rule_source="today_override"};
    state.eye_care_enabled = state.dock_available = true;
    state.eye_care_play_minutes = 20;
    state.eye_care_rest_minutes = 5;
    state.eye_care_phase = "playing";
    state.operation_mode = "undocked";
    check_int(ptc_result_ok_json(json, sizeof(json), "child-plus60", "add_today_minutes", "release", false,
        &state, now + 254), 0, "C07 build +60 receipt");
    check_true(ptc_ui_apply_result_json(&m, json), "C07 apply +60 receipt");
    ptc_ui_mark_status_updated(&m, now + 254);
    ptc_ui_project_today(&m, now + 254, m.day_index, start, &p);
    ptc_ui_project_overview(&m, now + 254, m.day_index, start, &overview);
    check_true(m.forecast[0].minutes == 180 && overview.total_remaining == 111 && p.continuous_seconds == 1200 &&
        ptc_ui_child_forecast_source(&m, 0, now + 254) == PTC_UI_CHILD_FORECAST_CONFIRMED,
        "C07 confirmed forecast and continuous use follow the same receipt");
    m.eye_care_policy = (PtcEyeCarePolicy){true, 1, 1};
    m.forecast[0].minutes = 1440;
    m.played_minutes = 0;
    ptc_ui_project_today(&m, now + 254, m.day_index, 0, &p);
    check_true(p.segment_count == 1440 && p.stop_second == 86400 && p.total_at_stop == 720 &&
        p.stop_reasons == PTC_UI_STOP_DAY_END, "C07 full dense day reaches 24:00");
    m.forecast[0].minutes = 0;
    ptc_ui_project_home_details_status(&m, now + 254, m.day_index, start, &status);
    ptc_ui_project_today(&m, now + 254, m.day_index, start, &p);
    check_true(p.total_known && !p.total_unlimited && p.active_reasons == PTC_UI_STOP_DAILY &&
        strstr(status.quota, "0") && !status.usage_progress_percent, "C07 explicit zero is finite");
}

static void test_today_projection(void)
{
    PtcUiModel m = today_projection_model();
    PtcUiTodayProjection p;
    const int start = 16 * 3600;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(p.simulation_available && p.total_known && p.undocked_known, "projection has reliable balances");
    check_int(p.total_remaining, 51, "total balance is independent of timer remaining");
    check_int(p.continuous_seconds, 15 * 60, "continuous time stops at first break");
    check_int(p.segment_count, 3, "example has play rest play");
    check_int(p.segments[0].end_second, start + 15 * 60, "example breaks at 16:15");
    check_true(p.segments[1].resting, "middle segment is rest");
    check_int(p.segments[1].end_second, start + 25 * 60, "example resumes at 16:25");
    check_int(p.stop_second, start + 28 * 60, "example stops at 16:28");
    check_int(p.stop_reasons, PTC_UI_STOP_DOCK, "example stops only for non-TV");
    check_int(p.total_at_stop, 33, "rest does not consume either balance");
    m.bedtime_policy.enabled = true;
    m.bedtime_policy.week[ptc_weekday_from_day_index(m.day_index)] = (PtcBedtimeWindow){true, 988, 420};
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.stop_reasons, PTC_UI_STOP_BEDTIME | PTC_UI_STOP_DOCK, "C04 docking cannot lift bedtime");
    m.bedtime_policy.enabled = false;
    m.eye_care_dirty = m.bedtime_dirty = m.dock_dirty = true;
    m.draft_eye_care_policy = (PtcEyeCarePolicy){true, 1, 1};
    m.draft_dock_policy.force_docked = true;
    m.draft_bedtime_policy.enabled = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.stop_second, start + 28 * 60, "projection ignores unsaved health drafts");
    check_int(m.undocked_used_minutes, 12, "projection never mutates recorded usage");
    m = today_projection_model(); snprintf(m.operation_mode, sizeof(m.operation_mode), "docked");
    m.undocked_usage_available = false;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.stop_reasons, PTC_UI_STOP_DAILY, "TV ignores unavailable non-TV balance");
    check_int(p.stop_second, start + 61 * 60, "TV consumes only total and observes break");
    m = today_projection_model(); m.eye_care_policy.enabled = false;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.continuous_seconds, 18 * 60, "no break when eye care is off");
    m.unrestricted_today = 1; m.forecast[0].mode = PTC_RULE_MODE_UNLIMITED; m.eye_care_policy.enabled = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(p.total_unlimited && p.total_at_stop == -1, "unlimited remains unlimited");
    check_int(p.stop_reasons, PTC_UI_STOP_DOCK, "unlimited does not waive non-TV limit");
    m = today_projection_model(); m.dock_waived_today = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.stop_reasons, PTC_UI_STOP_DAILY, "TV waiver removes only mode restriction");
    m = today_projection_model(); m.played_minutes = 102;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.stop_reasons, PTC_UI_STOP_DAILY | PTC_UI_STOP_DOCK, "simultaneous limits are both retained");
    m = today_projection_model(); m.eye_care_policy.play_minutes = 1; m.eye_care_policy.rest_minutes = 1;
    m.eye_care_used_minutes = 0;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.segment_count, 35, "multiple cycles continue until mode budget exhausted");
    m = today_projection_model(); m.eye_care_policy.enabled = false; m.dock_policy.undocked_limit_enabled = false;
    m.unrestricted_today = 1; m.forecast[0].mode = PTC_RULE_MODE_UNLIMITED;
    ptc_ui_project_today(&m, 1000, m.day_index, 86340, &p);
    check_int(p.stop_reasons, PTC_UI_STOP_DAY_END, "preview never invents next-day balance");
    m = today_projection_model(); m.unrestricted_today = 1; m.temporary_unlocked = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.total_unlimited && p.total_remaining == 51 && !p.simulation_available,
        "temporary system unlock does not change backend allowance");
    m = today_projection_model(); m.bedtime_policy.enabled = true;
    uint8_t day = ptc_weekday_from_day_index(m.day_index);
    m.bedtime_policy.week[day] = (PtcBedtimeWindow){true, 16 * 60 + 20, 7 * 60};
    m.bedtime_policy.week[(day + 6) % 7] = (PtcBedtimeWindow){true, 22 * 60, 8 * 60};
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.sleep_count, 2, "today includes previous night's interval");
    check_int(p.sleep[0].end_second, 8 * 3600, "morning uses previous day end not tonight's end");
    check_int(p.sleep[1].start_second, start + 20 * 60, "tonight uses today's own rule");
    check_int(p.stop_second, start + 20 * 60, "bedtime interrupts a projected rest");
    check_int(p.total_at_stop, 36, "interrupted rest consumes no quota");
    check_int(p.stop_reasons, PTC_UI_STOP_BEDTIME, "bedtime terminates simulation");
    m.bedtime_skipped_window_available = true;
    m.bedtime_skipped_window_instance_id = ptc_bedtime_window_instance_id(m.day_index, 16 * 60 + 20);
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(p.sleep[1].skipped, "skipped bedtime is visible on schedule");
    check_int(p.stop_reasons, PTC_UI_STOP_DOCK, "skip does not waive other limits");
    m = today_projection_model(); snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "resting");
    m.eye_care_rest_remaining_seconds = 630; m.eye_care_break_id = 7;
    m.remaining_minutes = 0; m.blocked_today = m.restricted_now = 1;
    ptc_ui_project_today(&m, 1030, m.day_index, start, &p);
    check_int(p.total_remaining, 51, "temporary blocked timer is not daily exhaustion");
    check_int(p.continuous_seconds, 0, "resting has no immediate continuous use");
    check_int(p.segments[0].end_second, start + 600, "initial rest uses fresh deadline countdown");
    check_int(p.total_at_stop, 33, "existing rest resumes with preserved budgets");
    m.daily_restriction_active = m.bedtime_active = m.dock_restriction_active = true;
    ptc_ui_project_today(&m, 1030, m.day_index, start, &p);
    check_int(p.active_reasons, 15, "all four backend restriction reasons are displayed");
    check_int(p.segment_count, 0, "other active limits stop immediately");
    m = today_projection_model(); m.dock_policy.force_docked = m.dock_restriction_active = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.undocked_remaining, 0, "TV-only has zero non-TV balance");
    check_int(p.total_remaining, 51, "TV-only does not change total balance");
    m = today_projection_model();
    ptc_ui_project_today(&m, 1121, m.day_index, start, &p);
    check_true(!p.fresh && !p.total_known && !p.simulation_available, "stale status is never zero or projected");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_STALE, "stale estimate explains its age");
    ptc_ui_project_today(&m, 1000, m.day_index + 1, start, &p);
    check_true(!p.fresh, "cross-day cached state is not today's status");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_DATE, "estimate explains date mismatch");
    m.home_details_refresh_failed = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "failed refresh suppresses cached estimates");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_REFRESH, "estimate explains failed refresh");
    m = today_projection_model(); m.undocked_usage_available = false;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available && !p.undocked_known, "unknown non-TV usage is not zero");
    m = today_projection_model(); snprintf(m.operation_mode, sizeof(m.operation_mode), "unknown");
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "unknown mode is not TV");
    m = today_projection_model(); snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "unknown");
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "unknown eye-care phase suppresses simulation");
    m = today_projection_model(); m.recovery_active = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "recovery suppresses simulation");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_RECOVERY, "estimate explains recovery");
    check_int(p.conditions[0], PTC_UI_CONDITION_UNKNOWN, "recovering quota does not claim a pass");
    m.recovery_active = false; m.apply_pending_confirmation = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "pending readback suppresses simulation");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_READBACK, "estimate explains pending readback");

    m = today_projection_model();
    m.temporary_unlocked_available = true;
    m.temporary_unlocked = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_true(!p.simulation_available, "temporary unlock suppresses simulation");
    check_int(p.pending_reason, PTC_UI_ESTIMATE_TEMPORARY_UNLOCK, "estimate explains temporary unlock");
    PtcUiOverview overview;
    ptc_ui_project_overview(&m, 1000, m.day_index, start, &overview);
    check_true(!overview.available && !overview.blocked && overview.state == PTC_POLICY_PENDING,
               "temporary unlock overview uses pending attention tone instead of blocked or available");
    check_true(strcmp(overview.title, ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_TITLE)) == 0 &&
               strcmp(overview.value, ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_VALUE)) == 0 &&
               strcmp(overview.hint, ptc_ui_text(PTC_UI_T_OVERVIEW_TEMP_UNLOCK_HINT)) == 0,
               "temporary unlock overview guides user instead of showing pending confirmation");
    m.disable_flag_present = true;
    ptc_ui_project_today(&m, 1000, m.day_index, start, &p);
    check_int(p.pending_reason, PTC_UI_ESTIMATE_RUNTIME, "disable flag keeps runtime pending priority");
    ptc_ui_project_overview(&m, 1000, m.day_index, start, &overview);
    check_true(strcmp(overview.title, ptc_ui_text(PTC_UI_T_CONTROL_IS_DISABLED)) == 0,
               "disable flag takes priority over temporary unlock in overview");

    /* Crossing an unrefreshed school.next start while resting keeps cursor monotonic. */
    m = today_projection_model();
    snprintf(m.eye_care_phase, sizeof(m.eye_care_phase), "resting");
    m.eye_care_rest_remaining_seconds = 600;
    m.eye_care_break_id = 7;
    m.school_policy.enabled = true;
    m.school_status.available = m.school_status.enabled = true;
    m.school_status.next = (PtcScheduleWindow){true, m.day_index, 14 * 60, 15 * 60,
        (UINT64_C(1) << 38) | ((uint64_t)m.day_index << 22) | ((uint64_t)(14 * 60) << 11) | (15 * 60),
        PTC_BEDTIME_SOURCE_WEEKLY};
    ptc_ui_project_today(&m, 1000, m.day_index, 14 * 3600 + 60, &p);
    check_true(!p.simulation_available && p.pending_reason == PTC_UI_ESTIMATE_REFRESH &&
        p.stop_second >= 14 * 3600 + 60,
        "crossing stale school.next boundary suppresses backward cursor and requests refresh");

    /* Active skipped school period marks schedule condition as WAIVED. */
    m = today_projection_model();
    m.school_policy.enabled = true;
    m.school_status.available = m.school_status.enabled = true;
    m.school_status.skipped = (PtcScheduleWindow){true, m.day_index, 14 * 60, 15 * 60,
        (UINT64_C(1) << 38) | ((uint64_t)m.day_index << 22) | ((uint64_t)(14 * 60) << 11) | (15 * 60),
        PTC_BEDTIME_SOURCE_WEEKLY};
    ptc_ui_project_today(&m, 1000, m.day_index, 14 * 3600 + 60, &p);
    check_int(p.conditions[1], PTC_UI_CONDITION_WAIVED, "skipped active school window shows waived");
}

static void test_today_details_navigation(void)
{
    PtcUiModel m = today_projection_model();
    m.selected_index = 9;
    check_true(ptc_ui_open_home_details(&m), "open planning view");
    ptc_ui_home_details_activate(&m, 0);
    check_int(m.home_details_page, 1, "decision is a nested page");
    check_int(m.home_details_focus, 2, "decision page defaults focus to back button");
    ptc_ui_home_details_scroll(&m, 1000);
    check_int(m.home_details_scroll, 0, "decision page fits without scrolling");
    check_hit(ptc_ui_hit_test(&m, 500, 100), PTC_UI_HIT_NONE, 0, "header does not activate offscreen body controls");
    ptc_ui_home_details_move(&m, 1);
    check_int(m.home_details_focus, 0, "down wraps to rules guide button");
    ptc_ui_home_details_move(&m, 1);
    check_int(m.home_details_focus, 1, "down navigates to refresh button");
    ptc_ui_home_details_move(&m, 1);
    check_int(m.home_details_focus, 2, "down navigates back to return button");
    ptc_ui_home_details_back(&m);
    check_int(m.overlay, PTC_UI_OVERLAY_HOME_DETAILS, "nested back stays in details");
    check_int(m.home_details_page, 0, "nested back returns to page 0");
    check_int(m.home_details_focus, 0, "nested back restores decision entry focus");
    ptc_ui_home_details_back(&m);
    check_int(m.selected_index, 9, "closing details preserves parent origin");
    m.view = PTC_UI_CHILD;
    m.child_actions_focused = true;
    m.child_action_focus = 2;
    check_true(ptc_ui_open_home_details(&m), "child opens same read-only detail");
    for (int i = 0; i < 3; ++i) {
        check_control_edges(&m, ptc_ui_home_details_action_rect(&m, i), PTC_UI_HIT_HOME_DETAILS_ACTION, i);
        check_int(m.home_details_focus, i, "I01 one details action owns focus");
        ptc_ui_home_details_move(&m, 1);
    }
    check_control_gap(&m, ptc_ui_home_details_action_rect(&m, 2), ptc_ui_home_details_action_rect(&m, 1));
    check_hit(hit_center(&m, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "I01 details shield the buffer");
    ptc_ui_home_details_activate(&m, 0);
    check_int(m.home_details_page, 1, "child enters decision page");
    ptc_ui_home_details_activate(&m, 0);
    check_hit(hit_center(&m, ptc_ui_child_buffer_rect()), PTC_UI_HIT_NONE, 0, "I01 rules dialog shields the buffer");
    ptc_ui_home_details_back(&m);
    m.waiting = true;
    check_hit(hit_center(&m, ptc_ui_home_details_action_rect(&m, 1)), PTC_UI_HIT_NONE, 0, "waiting disables touch refresh");
    m.waiting = false;
    ptc_ui_home_details_back(&m); ptc_ui_home_details_back(&m);
    check_int(m.view, PTC_UI_CHILD, "child back preserves child home");
    check_true(m.child_actions_focused && m.child_action_focus == 2 && !m.header_language_focused &&
        !m.child_forecast_focus, "I01 closing details restores only its originating action");

    /* Direct entry into rules page returns directly to parent page */
    m.view = PTC_UI_PARENT;
    m.parent_page = PTC_UI_PARENT_TODAY;
    m.selected_index = 11;
    check_true(ptc_ui_open_home_details_page(&m, 1), "direct open rules page");
    check_int(m.overlay, PTC_UI_OVERLAY_HOME_DETAILS, "direct rules open sets overlay");
    check_int(m.home_details_page, 1, "direct rules open is page 1");
    check_int(m.home_details_entry_page, 1, "records entry page as 1");
    ptc_ui_home_details_activate(&m, 0);
    check_true(m.rules_dialog_open, "rules explanation opens above the decision page");
    check_hit(hit_center(&m, ptc_ui_rules_dialog_close_rect()), PTC_UI_HIT_HOME_DETAILS_ACTION, 2,
        "explanation close cannot submit the underlying refresh action");
    check_hit(hit_center(&m, ptc_ui_rules_dialog_rect()), PTC_UI_HIT_NONE, 0,
        "explanation content does not activate underlying controls");
    m.waiting = true;
    ptc_ui_home_details_back(&m);
    check_true(!m.rules_dialog_open && m.overlay == PTC_UI_OVERLAY_HOME_DETAILS && m.home_details_page == 1,
        "dismiss explanation while waiting without leaving its decision page");
    check_true(m.waiting, "read-only explanation preserves the pending request");
    m.waiting = false;
    ptc_ui_home_details_back(&m);
    check_int(m.overlay, PTC_UI_OVERLAY_NONE, "direct rules back closes overlay immediately to parent page");
    check_int(m.selected_index, 11, "parent origin preserved");
}

#include "test_policy_status.inc"

static void test_direct_usage_freshness(void)
{
    PtcUiModel model;
    PtcResultState state;
    char json[6144];
    memset(&model, 0, sizeof(model));
    ptc_result_state_default(&state, 2380);
    state.usage_supported = state.usage_available = true;
    state.usage_ns = UINT64_C(4191000000000);
    state.usage_captured_at = 1000;
    state.played_minutes_available = true;
    state.played_minutes = 60; /* The typed usage object, not this estimate, wins. */
    state.forecast[0].minutes = 60;
    ptc_result_ok_json(json, sizeof(json), "direct-ui", "status", "release", true, &state, 1005);
    check_true(ptc_ui_apply_result_json(&model, json), "direct usage result accepted by NRO");
    check_int(model.played_minutes, 69, "typed direct consumption overrides compatibility estimate");
    model.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
    model.draft_minutes = 15;
    check_int(ptc_ui_preview_remaining_minutes(&model), 15, "quick preview uses ceiling after overrun");
    check_int(ptc_ui_preview_effective_add_minutes(&model), 15, "quick preview keeps full award after overrun");
    model.forecast[0].minutes = 1435;
    check_int(ptc_ui_preview_effective_add_minutes(&model), 5, "partial cap does not promise the fifteen-minute face value");
    model.forecast[0].minutes = 1440;
    check_int(ptc_ui_preview_remaining_minutes(&model), 1370, "quick preview respects cap and fractional usage");
    check_int(ptc_ui_preview_effective_add_minutes(&model), 0, "cap preview never invents an effective award");
    model.forecast[0].minutes = 60;
    ptc_ui_mark_status_updated(&model, 1120);
    check_true(ptc_ui_status_is_fresh(&model, 1120), "direct observation includes 120-second boundary");
    check_true(!ptc_ui_status_is_fresh(&model, 1121), "receipt time cannot refresh direct observation");
    ptc_ui_mark_status_updated(&model, 999);
    check_true(!ptc_ui_status_is_fresh(&model, 999), "future direct capture is unknown");
    PtcCompanionResultSummary summary;
    check_true(ptc_companion_result_summary_parse(json, &summary) && summary.daily_rule_available &&
        summary.daily_rule_minutes == 60, "forecast determines actual business quota");
    ptc_companion_result_summary_expire_usage(&summary, 1120);
    check_true(summary.played_minutes_available, "Overlay retains fresh direct observation");
    ptc_companion_result_summary_expire_usage(&summary, 1121);
    check_true(!summary.played_minutes_available && summary.played_minutes == -1 && summary.usage_captured_at == 1000,
        "Overlay expires without resetting capture time");
    check_true(ptc_companion_result_summary_parse(json, &summary) && summary.completed_at == 1005,
        "typed projection retains backend completion time for clockless Overlay");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 115);
    check_true(summary.played_minutes_available && summary.played_minutes == 69 && summary.usage_captured_at == 1000,
        "clockless request interval plus original capture age retains exactly 120 seconds");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 116);
    check_true(!summary.played_minutes_available && summary.usage_captured_at == 1000,
        "clockless fallback must include response transit and must not renew the capture");
    check_true(ptc_companion_result_summary_parse(json, &summary), "reset fresh clockless fixture");
    summary.completed_at = 999;
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 0);
    check_true(!summary.played_minutes_available, "capture later than backend reply is unknown");
    check_true(ptc_companion_result_summary_parse(json, &summary), "reset missing reply clock fixture");
    summary.completed_at = 0;
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 0);
    check_true(!summary.played_minutes_available, "missing backend completion cannot promote a fresh counter");
    check_true(ptc_companion_result_summary_parse(json, &summary), "reset missing monotonic origin fixture");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, UINT64_MAX);
    check_true(!summary.played_minutes_available && summary.daily_rule_minutes == 60 && summary.usage_captured_at == 1000,
        "persisted replies without a current request origin expire consumption only");
    check_true(ptc_companion_result_summary_parse(json, &summary), "reset already stale reply fixture");
    summary.completed_at = 1121;
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 0);
    check_true(!summary.played_minutes_available, "already stale backend capture expires at receipt");
    /* Real r4 reply: the client's positive 772s uptime is not a Unix clock. */
    state.usage_captured_at = 1791991936;
    ptc_result_ok_json(json, sizeof(json), "772000-0039", "status", "release", true, &state, 1791991938);
    check_true(ptc_companion_result_summary_parse(json, &summary), "positive uptime regression reply parses");
    ptc_companion_result_summary_expire_usage(&summary, 772);
    check_true(!summary.played_minutes_available, "a positive uninitialized client clock reproduces immediate expiry");
    check_true(ptc_companion_result_summary_parse(json, &summary), "reset real reply before monotonic projection");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 1);
    check_true(summary.played_minutes_available && summary.usage_captured_at == 1791991936,
        "monotonic projection retains real fresh usage across the next frame");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 118);
    check_true(summary.played_minutes_available, "real reply's two-second capture age keeps the exact 120-second boundary");
    ptc_companion_result_summary_expire_usage_elapsed(&summary, 119);
    check_true(!summary.played_minutes_available && summary.usage_captured_at == 1791991936 && summary.daily_rule_minutes == 60,
        "real reply expires only consumption after 120 seconds without renewing capture or changing quota");
    state.usage_available = false;
    ptc_result_ok_json(json, sizeof(json), "direct-unknown", "set_today_limit", "release", false, &state, 1121);
    check_true(ptc_ui_apply_result_json(&model, json) && !model.played_minutes_available,
        "management reply with explicit unknown clears previous direct use");
    check_int(ptc_ui_preview_remaining_minutes(&model), -1, "unknown direct use cannot borrow remaining for a grant preview");
    state.usage_available = true;
    state.usage_ns = UINT64_MAX;
    ptc_result_ok_json(json, sizeof(json), "bad-usage", "status", "release", true, &state, 1122);
    check_true(ptc_companion_result_summary_parse(json, &summary) && !summary.played_minutes_available,
        "invalid signed wire range cannot fall back to old estimate");
}

static void test_data_freshness_and_software_update(void)
{
    const char *now_text[] = {"刚刚刷新", "剛剛重新整理", "Just refreshed"};
    const char *minute_text[] = {"1 分钟前刷新", "1 分鐘前重新整理", "Refreshed 1m ago"};
    const char *age_text[] = {"2 分钟前刷新", "2 分鐘前重新整理", "Refreshed 2m ago"};
    const char *app_text[] = {"软件有新版本", "軟體有新版本", "New app version"};
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        PtcUiModel model = {0};
        PtcUiTimeProjection status;
        int index = lang - PTC_UI_LANGUAGE_SIMPLIFIED;
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        model.view = PTC_UI_CHILD;
        model.status_loaded = true;
        model.status_updated_at = 1000;
        model.update_status = 3;
        strcpy(model.update_version, "2.0.0");
        ptc_ui_project_time_status(&model, 1000, &status);
        check_true(strcmp(status.freshness_text, now_text[index]) == 0,
            "fresh data uses natural refresh wording rather than software update wording");
        check_true(strcmp(ptc_ui_text(PTC_UI_T_UPDATE_BADGE), app_text[index]) == 0,
            "software hint explicitly identifies the app in all languages");
        ptc_ui_project_time_status(&model, 1059, &status);
        check_true(strcmp(status.freshness_text, now_text[index]) == 0,
            "sub-minute freshness avoids a noisy seconds counter");
        ptc_ui_project_time_status(&model, 1060, &status);
        check_true(strcmp(status.freshness_text, minute_text[index]) == 0,
            "one minute switches to a natural minute-based refresh label");
        ptc_ui_project_time_status(&model, 1120, &status);
        check_true(strcmp(status.freshness_text, age_text[index]) == 0 && ptc_ui_update_badge_visible(&model),
            "data age and an available app update remain independent");
        ptc_ui_project_time_status(&model, 1121, &status);
        check_true(strcmp(status.freshness_text, age_text[index]) != 0 && ptc_ui_update_badge_visible(&model),
            "available software never hides stale data");
        strcpy(model.result_status, "error");
        ptc_ui_project_time_status(&model, 1001, &status);
        check_true(strcmp(status.freshness_text, ptc_ui_text(PTC_UI_T_REFRESH_FAILED)) == 0,
            "available software never hides a failed data refresh");
        PtcUiRect bar = ptc_ui_time_status_bar_for_model(&model);
        check_hit(ptc_ui_hit_test_at(&model, bar.x + bar.w - 24, bar.y + 16, 1001), PTC_UI_HIT_NONE, 0,
            "read-only data age cannot trigger software update navigation");
    }
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
}

static void test_child_forecast_focus(void)
{
    PtcUiModel model = {0};
    model.view = PTC_UI_CHILD;
    model.status_loaded = model.forecast_available = true;
    int64_t now = child_noon();
    model.status_updated_at = now;
    model.day_index = 2380;
    model.forecast[0].day_index = 2380;
    model.forecast[3].day_index = 2383;
    PtcUiRect card = ptc_ui_child_forecast_day_rect(3, 1);
    check_hit(ptc_ui_hit_test_at(&model, card.x + 10, card.y + 10, now),
        PTC_UI_HIT_CHILD_FORECAST, 3, "child forecast shares display and touch geometry");
    check_control_edges(&model, card, PTC_UI_HIT_CHILD_FORECAST, 3);
    check_control_gap(&model, ptc_ui_child_forecast_day_rect(2, 1), card);
    ptc_ui_move_child_forecast_focus(&model, 1, now);
    check_int(model.child_forecast_focus, 1, "down enters on the first available date");
    ptc_ui_move_child_forecast_focus(&model, 1, now);
    check_int(model.child_forecast_focus, 4, "directional focus skips missing dates");
    model.weekly_baseline_available = true;
    ptc_ui_move_child_forecast_focus(&model, -1, now);
    check_int(model.child_forecast_focus, 3, "directional focus includes a saved weekly baseline");
    check_int(ptc_ui_child_forecast_source(&model, 2, now), PTC_UI_CHILD_FORECAST_WEEKLY,
        "missing future dates keep the weekly-source label");
    check_hit(ptc_ui_hit_test_at(&model, card.x + 10, card.y + 10, now + 121),
        PTC_UI_HIT_NONE, 0, "stale forecasts have no touch target");
    ptc_ui_move_child_forecast_focus(&model, 1, now + 121);
    check_int(model.child_forecast_focus, 0, "stale forecasts release navigation focus");
    check_true(ptc_ui_move_child_focus(&model, 0, -1, now) && model.header_language_focused,
               "up on child home focuses header language switcher");
    check_true(!ptc_ui_move_child_focus(&model, 1, 0, now) && model.header_language_focused,
               "horizontal input keeps focus on header language switcher");
    check_true(ptc_ui_move_child_focus(&model, 0, 1, now) && !model.header_language_focused,
               "down from header language switcher returns to default child home state");
    check_true(ptc_ui_move_child_focus(&model, 0, 1, now) && model.child_forecast_focus == 1,
               "down from default child home enters forecast row");
    check_true(ptc_ui_move_child_focus(&model, 0, -1, now) && model.child_forecast_focus == 0,
               "up from forecast row returns to default child home state");
    check_true(ptc_ui_move_child_focus(&model, 0, -1, now) && model.header_language_focused,
               "second up reaches header language switcher from forecast");
    check_true(ptc_ui_move_child_focus(&model, -1, 1, now) && !model.header_language_focused,
               "diagonal down-left leaves header language switcher");
    check_true(ptc_ui_move_child_focus(&model, 1, 1, now) && model.child_forecast_focus == 1 &&
               !model.child_actions_focused,
               "diagonal down-right from default enters forecast before jumping to actions");
    check_true(ptc_ui_move_child_focus(&model, 0, 1, now) && model.child_actions_focused &&
               model.child_action_focus == 0,
               "down from forecast enters child action bar");
    check_true(ptc_ui_move_child_focus(&model, -1, -1, now) && !model.child_actions_focused &&
               model.child_forecast_focus == 1,
               "diagonal up-left at leftmost action pill still moves back up to forecast");
    ptc_ui_move_child_focus(&model, 0, 1, now);
    for (int i = 0; i < 4; ++i) {
        check_true(model.child_actions_focused && model.child_action_focus == i &&
            !model.child_forecast_focus && !model.header_language_focused, "I01 one child action owns focus");
        ptc_ui_move_child_focus(&model, 1, 0, now);
    }
    check_true(ptc_ui_move_child_focus(&model, -1, -1, now) && model.child_forecast_focus == 1 &&
        !model.child_actions_focused, "I01 diagonal up from parent returns to forecast");
}

static void test_online_update_layout(void)
{
    PtcUiModel model = {0}; model.view = PTC_UI_PARENT; model.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
    const int ui_slots[4] = {0, 2, 3, 4};
    for (int idx = 0; idx < 4; ++idx) {
        int i = ui_slots[idx];
        PtcUiRect rect = ptc_ui_update_action_rect(i);
        check_hit(hit_center(&model, rect), PTC_UI_HIT_UPDATE_ACTION, i, "update action shares touch geometry");
        check_true(rect.x >= 0 && rect.y >= 0 && rect.x + rect.w <= 1280 && rect.y + rect.h <= 712, "update action fits app viewport");
        check_true(!rects_overlap(rect, ptc_ui_settings_page_back_rect()), "update action does not overlap footer back");
        check_true(!rects_overlap(rect, ptc_ui_update_check_footer_rect()), "update action does not overlap footer refresh");
        check_true(!rects_overlap(rect, ptc_ui_update_notes_rect()), "update action does not overlap notes button");
        for (int k = idx + 1; k < 4; ++k) check_true(!rects_overlap(rect, ptc_ui_update_action_rect(ui_slots[k])), "update actions do not overlap");
    }
    /* Situational primary CTA routes touch hits to the active state's action. */
    {
        const struct { int status; int expected_action; } cta_cases[] = {
            {3, 1}, {10, 7}, {16, 5}, {14, 6}
        };
        for (size_t c = 0; c < sizeof(cta_cases) / sizeof(cta_cases[0]); ++c) {
            model.update_status = cta_cases[c].status;
            check_hit(hit_center(&model, ptc_ui_update_primary_rect()), PTC_UI_HIT_UPDATE_ACTION,
                      cta_cases[c].expected_action, "situational primary CTA maps touch hit to state action");
        }
        model.update_status = 0;
    }
    /* Refresh attention helper: fresh suppresses highlight; stale/failed trigger it; waiting suppresses it. */
    {
        PtcUiModel r = {0};
        r.status_loaded = true; r.status_updated_at = 1000; snprintf(r.result_status, sizeof(r.result_status), "ok");
        check_true(!ptc_ui_status_needs_refresh(&r, 1060), "fresh status does not need refresh highlight");
        check_true(!ptc_ui_status_refresh_failed(&r), "fresh status is not failed");
        check_true(ptc_ui_status_needs_refresh(&r, 1125), "stale status triggers refresh highlight");
        r.waiting = true;
        check_true(!ptc_ui_status_needs_refresh(&r, 1125), "waiting suppresses refresh highlight");
        r.waiting = false; r.status_updated_at = 1120; r.home_details_refresh_failed = true;
        check_true(ptc_ui_status_needs_refresh(&r, 1125) && ptc_ui_status_refresh_failed(&r),
            "home details refresh failure triggers danger refresh highlight");
        r.home_details_refresh_failed = false; r.quota_refresh_failed = true;
        check_true(ptc_ui_status_needs_refresh(&r, 1125) && ptc_ui_status_refresh_failed(&r),
            "quota refresh failure triggers danger refresh highlight");
    }
    model.overlay = PTC_UI_OVERLAY_UPDATE_BACKUPS;
    for (int i = 0; i < 4; ++i) {
        check_hit(hit_center(&model, ptc_ui_update_backup_rect(i)), PTC_UI_HIT_UPDATE_ACTION, i, "backup selection shares touch geometry");
        check_true(!rects_overlap(ptc_ui_update_backup_rect(i), ptc_ui_update_backup_action_rect(0)),
                   "backup list cards do not overlap restore button");
        check_true(!rects_overlap(ptc_ui_update_backup_rect(i), ptc_ui_update_backup_action_rect(1)),
                   "backup list cards do not overlap clean button");
    }
    check_hit(hit_center(&model, ptc_ui_update_backup_action_rect(0)), PTC_UI_HIT_UPDATE_ACTION, 13, "backup detail restore button is touch accessible");
    check_hit(hit_center(&model, ptc_ui_update_backup_action_rect(1)), PTC_UI_HIT_UPDATE_ACTION, 11, "backup detail cleanup button is touch accessible");
    check_true(!rects_overlap(ptc_ui_update_backup_action_rect(0), ptc_ui_update_backup_action_rect(1)),
               "backup detail restore and clean buttons do not overlap");
    check_hit(hit_center(&model, ptc_ui_advanced_back_rect()), PTC_UI_HIT_UPDATE_ACTION, 12, "backup top back button is touch accessible");
    check_hit(hit_center(&model, ptc_ui_settings_page_footer_rect(1)), PTC_UI_HIT_UPDATE_ACTION, 11, "backup cleanup is touch accessible");
    check_hit(hit_center(&model, ptc_ui_settings_page_footer_rect(2)), PTC_UI_HIT_UPDATE_ACTION, 9, "backup previous page is touch accessible");
    check_hit(hit_center(&model, ptc_ui_settings_page_primary_rect()), PTC_UI_HIT_UPDATE_ACTION, 10, "backup next page is touch accessible");
    model.overlay = PTC_UI_OVERLAY_SUPPORT_EVENT;
    check_hit(hit_center(&model, ptc_ui_confirm_rect(model.overlay)), PTC_UI_HIT_OVERLAY_CONFIRM, 0, "support event detail close button is touch accessible");
    model.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
    model.home_details_page = 1;
    model.rules_dialog_open = false;
    check_hit(hit_center(&model, ptc_ui_rules_independent_tip_rect(&model)), PTC_UI_HIT_HOME_DETAILS_ACTION, 0, "rules guard principles button is touch accessible");
    model.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
    model.update_hub_tab = 0;
    check_hit(hit_center(&model, ptc_ui_update_notes_rect()), PTC_UI_HIT_UPDATE_ACTION, 8, "long notes have a touch reading entry");
    check_hit(hit_center(&model, ptc_ui_settings_page_back_rect()), PTC_UI_HIT_UPDATE_ACTION, 12, "update back is touch accessible");
    {
        PtcUiRect t0 = ptc_ui_update_track_rect(0), t1 = ptc_ui_update_track_rect(1);
        check_true(t0.w > 0 && t1.w > 0 && !rects_overlap(t0, t1), "release track segments do not overlap");
        check_hit(hit_center(&model, t0), PTC_UI_HIT_UPDATE_TRACK_OPTION, 0, "stable track segment is touch accessible");
        check_hit(hit_center(&model, t1), PTC_UI_HIT_UPDATE_TRACK_OPTION, 1, "beta track segment is touch accessible");
        check_hit(hit_center(&model, ptc_ui_update_primary_rect()), PTC_UI_HIT_UPDATE_ACTION, 0, "primary CTA defaults to check updates");
    }
    model.update_notes_open = true;
    check_hit(hit_center(&model, ptc_ui_update_action_rect(1)), PTC_UI_HIT_NONE, 0, "notes reading cannot fall through to installation");
    check_hit(hit_center(&model, ptc_ui_settings_page_primary_rect()), PTC_UI_HIT_UPDATE_ACTION, 10, "notes next page is touch accessible");
    model.update_notes_open = false;
    check_true(!ptc_ui_update_action_enabled(&model, 7), "exit and reopen action is disabled when idle");
    model.update_status = 10; /* PTC_UPDATE_AWAITING_REOPEN */
    check_true(ptc_ui_update_action_enabled(&model, 7) && ptc_ui_update_primary_action(&model) == 7,
               "exit and reopen action becomes primary CTA only when awaiting reopen");
    model.update_status = 3;
    check_true(ptc_ui_update_action_enabled(&model, 1), "available update permits parent download");
    model.parent_support_only = true;
    check_true(!ptc_ui_update_action_enabled(&model, 1) && !ptc_ui_update_action_enabled(&model, 2), "read-only support cannot install or change preferences");
    check_true(ptc_ui_update_action_enabled(&model, 0), "read-only support may check metadata");
    model.parent_support_only = false; model.update_busy = true; model.update_status = 6;
    check_true(ptc_ui_update_action_enabled(&model, 6) && !ptc_ui_update_action_enabled(&model, 1) &&
               !ptc_ui_online_update_blocks_input(&model), "download permits cancellation only without input lock");
    model.update_status = 9;
    check_true(!ptc_ui_update_action_enabled(&model, 6) && ptc_ui_online_update_blocks_input(&model) &&
               ptc_ui_busy_modal_blocks_input(&model), "installation locks all input and cannot be canceled halfway");
    check_hit(hit_center(&model, ptc_ui_settings_page_back_rect()), PTC_UI_HIT_NONE, 0, "locked install modal blocks touch hits");
    model.update_status = 19; /* PTC_UPDATE_RECOVERING */
    check_true(ptc_ui_online_update_blocks_input(&model) && ptc_ui_busy_modal_blocks_input(&model),
               "recovery rollback locks all input");
    model.update_busy = false; model.update_status = 3;
    check_true(ptc_ui_update_can_resume_backup(&model), "normal parent can resume the original backup transaction");
    model.parent_support_only = true;
    check_true(!ptc_ui_update_can_resume_backup(&model), "read-only support cannot resume into installation");
    model.parent_support_only = false; model.view = PTC_UI_CHILD;
    check_true(!ptc_ui_update_can_resume_backup(&model), "reopening on child page does not resume installation");
    for (int i = 0; i < 8; ++i) check_true(!ptc_ui_update_action_enabled(&model, i), "child has no update actions");
    model.overlay = PTC_UI_OVERLAY_NONE; model.update_notes_open = false;
    strcpy(model.update_version, "2.0.0");
    check_true(ptc_ui_update_badge_visible(&model), "verified available version has a quiet child header entry");
    for (int dense = 0; dense < 2; ++dense) for (int demo = 0; demo < 2; ++demo) {
        model.eye_care_policy.enabled = model.draft_eye_care_policy.enabled = dense != 0;
        model.bedtime_policy.enabled = dense != 0; model.demo_secret_enabled = demo != 0;
        PtcUiRect bar = ptc_ui_time_status_bar_for_model(&model), badge = ptc_ui_update_badge_rect(&model);
        check_true(!rects_overlap(badge, bar) && badge.x + badge.w < bar.x && badge.y >= 80 && badge.y + badge.h <= 104,
            "software update stays under the app heading and outside the data status card");
        check_true(!rects_overlap(badge, ptc_ui_header_language_rect()), "update badge leaves language controls unobstructed");
        check_hit(hit_center(&model, badge), PTC_UI_HIT_UPDATE_BADGE, 0, "update badge shares measured touch anchor");
    }
    model.waiting = true; check_true(!ptc_ui_update_badge_visible(&model), "update badge cannot navigate away from pending work");
    model.waiting = false; model.weekly_dirty = true; check_true(!ptc_ui_update_badge_visible(&model), "update badge preserves unsaved rule edits");
    model.weekly_dirty = false;
    for (int state = 0; state <= 19; ++state) {
        model.update_status = state;
        check_true(ptc_ui_update_badge_visible(&model) == (state == 3), "offline, failed, excluded and equal versions never advertise an update");
    }
    model.update_status = 3;
    strcpy(model.update_version, "2.1.0");
    check_true(strcmp(ptc_ui_settings_status_label(&model), ptc_ui_text(PTC_UI_T_UPDATE_NEW_VERSION_BADGE)) == 0,
        "available update provides visible badge for support tab");
    model.disable_flag_present = true;
    check_true(strcmp(ptc_ui_settings_status_label(&model), ptc_ui_text(PTC_UI_T_NEEDS_TO_BE_PROCESSED)) == 0,
        "system fault takes precedence over software update badge");
    model.disable_flag_present = false;
    model.update_status = 2;
    check_true(ptc_ui_settings_status_label(&model) == NULL,
        "current software status clears support badge");

    /* Background checking & exit-draining header hint visibility */
    {
        PtcUiModel chk = {0};
        chk.view = PTC_UI_CHILD;
        chk.overlay = PTC_UI_OVERLAY_NONE;
        chk.update_status = PTC_UPDATE_IDLE;
        check_true(!ptc_ui_update_checking_hint_visible(&chk),
            "idle status does not show background checking hint");
        chk.update_status = PTC_UPDATE_CHECKING;
        check_true(ptc_ui_update_checking_hint_visible(&chk),
            "startup update check shows non-blocking hint in child view");
        chk.update_status = PTC_UPDATE_CURRENT;
        chk.calendar_update_status = PTC_UPDATE_CHECKING;
        check_true(ptc_ui_update_checking_hint_visible(&chk),
            "startup calendar check also shows non-blocking hint");
        chk.view = PTC_UI_PARENT;
        chk.update_busy = true;
        check_true(ptc_ui_update_action_enabled(&chk, 6),
            "calendar check can be canceled when update_busy is set");
        chk.update_busy = false;
        chk.view = PTC_UI_CHILD;
        chk.calendar_update_status = PTC_UPDATE_IDLE;
        chk.update_status = PTC_UPDATE_AVAILABLE;
        strcpy(chk.update_version, "2.1.0");
        check_true(ptc_ui_update_badge_visible(&chk) && !ptc_ui_update_checking_hint_visible(&chk),
            "available update badge takes precedence over checking hint");
        chk.update_status = PTC_UPDATE_CHECKING;
        chk.overlay = PTC_UI_OVERLAY_PIN;
        check_true(!ptc_ui_update_checking_hint_visible(&chk),
            "checking hint hides when an overlay is open");
        chk.overlay = PTC_UI_OVERLAY_NONE;
        chk.recovery_active = true;
        check_true(!ptc_ui_update_checking_hint_visible(&chk),
            "checking hint hides during active recovery");
        chk.recovery_active = false;
        chk.hot_reload_status = PTC_UI_HOT_RELOAD_RUNNING;
        check_true(!ptc_ui_update_checking_hint_visible(&chk),
            "checking hint hides while hot reload is running");
        chk.hot_reload_status = PTC_UI_HOT_RELOAD_CURRENT;
        chk.update_status = PTC_UPDATE_IDLE;
        chk.update_exit_pending = true;
        check_true(ptc_ui_update_checking_hint_visible(&chk),
            "exit draining keeps exit hint visible in header");
    }
}

static void test_upgrade_flow_and_grace_state(void)
{
    PtcUiModel model = {0};
    PtcUiNoticeProjection notice;
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.status_loaded = true;
    model.status_updated_at = 1800000000;
    model.day_index = 2500;
    model.setup_wizard_completed = true;
    model.update_status = 3;
    strcpy(model.update_version, "2.2.0");

    snprintf(model.setup_phase, sizeof(model.setup_phase), "released");
    model.setup_activate_after = 1800000005;
    check_true(ptc_ui_setup_activating_grace(&model),
               "released phase with activate_after is classified as activation grace");
    check_int(ptc_ui_safety_action_available(&model, 0), PTC_UI_ACTION_DISABLED,
              "support enable action is disabled during released activation grace");
    check_int(ptc_ui_safety_action_available(&model, 2), PTC_UI_ACTION_DISABLED,
              "emergency disable action is disabled during released activation grace");
    check_int(ptc_ui_support_recommended_action(&model), -1,
              "released activation grace does not recommend duplicate re-enable");
    check_true(strcmp(ptc_ui_support_problem(&model), ptc_ui_text(PTC_UI_T_SETUP_GRACE_ACTIVATING_PROBLEM)) == 0,
               "released activation grace reports activating problem copy");
    ptc_ui_project_notice(&model, &notice);
    check_true(notice.visible && notice.level == PTC_UI_NOTICE_WARNING &&
               strcmp(notice.summary, ptc_ui_text(PTC_UI_T_SETUP_GRACE_ACTIVATING_SUMMARY)) == 0,
               "released activation grace projects warning notice summary");
    check_true(!ptc_ui_update_badge_visible(&model),
               "update badge is hidden during released activation grace");

    {
        PtcUiModel res_model = {0};
        res_model.setup_wizard_completed = true;
        const char *released_json =
            "{\"version\":1,\"request_id\":\"req-rel\",\"type\":\"complete_setup\",\"status\":\"ok\","
            "\"state\":{\"day_index\":2500,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
            "\"remaining_available\":true,\"remaining_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},"
            "\"setup\":{\"phase\":\"released\",\"activate_after\":1800000005},\"completed_at\":1800000000}";
        check_true(ptc_ui_apply_result_json(&res_model, released_json), "released complete_setup result parses");
        check_true(strcmp(res_model.message, ptc_ui_text(PTC_UI_T_SETUP_GRACE_ACTIVATING_SUMMARY)) == 0,
                   "released complete_setup shows grace activating copy instead of inactive error");

        const char *active_json =
            "{\"version\":1,\"request_id\":\"req-act\",\"type\":\"complete_setup\",\"status\":\"ok\","
            "\"state\":{\"day_index\":2500,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
            "\"remaining_available\":true,\"remaining_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},"
            "\"setup\":{\"phase\":\"active\",\"activate_after\":0},\"completed_at\":1800000006}";
        check_true(ptc_ui_apply_result_json(&res_model, active_json), "active complete_setup result parses");
        check_true(strcmp(res_model.message, ptc_ui_text(PTC_UI_T_RECONFIRM_COMPLETED_MSG)) == 0,
                   "completed-wizard activation uses reconfirm completion copy");
    }

    model.setup_phase[0] = '\0';
    model.setup_activate_after = 0;
    model.hot_reload_status = PTC_UI_HOT_RELOAD_RUNNING;
    check_true(ptc_ui_upgrade_flow_blocks_input(&model),
               "running hot reload blocks global input even before modal opens");
    check_hit(hit_center(&model, ptc_ui_support_card_rect(0)), PTC_UI_HIT_NONE, 0,
              "running hot reload suppresses background touch hit-testing");
    model.hot_reload_status = PTC_UI_HOT_RELOAD_UNKNOWN;

    const PtcUiUpgradeFlowStage busy_stages[] = {
        PTC_UI_UPGRADE_FLOW_HOT_RELOAD,
        PTC_UI_UPGRADE_FLOW_REFRESHING,
        PTC_UI_UPGRADE_FLOW_ACTIVATING,
        PTC_UI_UPGRADE_FLOW_GRACE_WAIT
    };
    for (size_t i = 0; i < sizeof(busy_stages) / sizeof(busy_stages[0]); ++i) {
        ptc_ui_upgrade_flow_open(&model, busy_stages[i], true, true, "busy");
        check_true(model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
                   ptc_ui_upgrade_flow_busy(&model) &&
                   ptc_ui_upgrade_flow_blocks_input(&model),
                   "busy upgrade flow stages lock modal and block global input");
        check_true(!ptc_ui_update_badge_visible(&model),
                   "busy upgrade flow hides software update badge");
        ptc_ui_cancel_overlay(&model);
        check_true(model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
                   model.upgrade_flow_stage == busy_stages[i],
                   "cancel overlay cannot dismiss busy upgrade flow modal");
        check_hit(hit_center(&model, ptc_ui_confirm_rect(PTC_UI_OVERLAY_UPGRADE_FLOW)), PTC_UI_HIT_NONE, 0,
                  "busy upgrade flow rejects confirm touch hit");
        check_hit(hit_center(&model, ptc_ui_cancel_rect(PTC_UI_OVERLAY_UPGRADE_FLOW)), PTC_UI_HIT_NONE, 0,
                  "busy upgrade flow rejects cancel touch hit");
        check_hit(hit_center(&model, ptc_ui_upgrade_flow_close_rect()), PTC_UI_HIT_NONE, 0,
                  "busy upgrade flow rejects close touch hit");
    }

    ptc_ui_upgrade_flow_open(&model, PTC_UI_UPGRADE_FLOW_RECONFIRM_READY, true, true, "ready");
    check_true(!ptc_ui_upgrade_flow_busy(&model) && !ptc_ui_upgrade_flow_blocks_input(&model),
               "reconfirm-ready stage unlocks explicit modal choices");
    check_hit(hit_center(&model, ptc_ui_confirm_rect(PTC_UI_OVERLAY_UPGRADE_FLOW)), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
              "reconfirm-ready primary button maps to overlay confirm");
    check_hit(hit_center(&model, ptc_ui_cancel_rect(PTC_UI_OVERLAY_UPGRADE_FLOW)), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "reconfirm-ready secondary button maps to overlay cancel");
    ptc_ui_cancel_overlay(&model);
    check_true(model.overlay == PTC_UI_OVERLAY_NONE && model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_NONE,
               "cancel overlay closes non-busy reconfirm-ready modal cleanly");

    ptc_ui_upgrade_flow_open(&model, PTC_UI_UPGRADE_FLOW_DONE, true, true, "done");
    check_true(!ptc_ui_upgrade_flow_busy(&model) && !ptc_ui_upgrade_flow_blocks_input(&model),
               "completed upgrade flow unlocks modal dismissal");
    check_hit(hit_center(&model, ptc_ui_upgrade_flow_close_rect()), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "completed upgrade flow close button maps to overlay cancel");
    ptc_ui_upgrade_flow_close(&model);
    check_true(model.overlay == PTC_UI_OVERLAY_NONE && model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_NONE,
               "closing completed upgrade flow resets stage");

    ptc_ui_upgrade_flow_open(&model, PTC_UI_UPGRADE_FLOW_FAILED, true, true, "failed");
    check_true(!ptc_ui_upgrade_flow_busy(&model) && !ptc_ui_upgrade_flow_blocks_input(&model),
               "failed upgrade flow unlocks modal dismissal");
    check_hit(hit_center(&model, ptc_ui_upgrade_flow_close_rect()), PTC_UI_HIT_OVERLAY_CANCEL, 0,
              "failed upgrade flow close button maps to overlay cancel");
    ptc_ui_upgrade_flow_close(&model);
}

static void check_stage5_target(const PtcUiModel *model, PtcUiRect rect,
                                PtcUiHitKind kind, int index, const char *label)
{
    check_hit(hit_center(model, rect), kind, index, label);
    check_hit(ptc_ui_hit_test(model, rect.x, rect.y), kind, index, label);
    check_hit(ptc_ui_hit_test(model, rect.x + rect.w - 1, rect.y + rect.h - 1), kind, index, label);
}

static void test_stage5_modal_geometry(void)
{
    PtcUiModel model = {.view = PTC_UI_CHILD};
    PtcUiRect header_language = ptc_ui_header_language_rect();
    ptc_ui_pin_open(&model, NULL, NULL);
    for (int i = 0; i < 10; ++i) {
        PtcUiRect key = ptc_ui_pin_key_rect(i);
        check_stage5_target(&model, key, PTC_UI_HIT_PIN_KEY, i, "S01 PIN key center and edges");
        check_hit(ptc_ui_hit_test(&model, key.x + key.w + 2, key.y + key.h / 2),
                  PTC_UI_HIT_NONE, 0, "I01 PIN key gap");
    }
    PtcUiRect pin_confirm = ptc_ui_pin_confirm_rect();
    /* The PIN loop checks this exact rectangle before generic dialog hit-testing. */
    check_true(ptc_ui_rect_contains(pin_confirm, pin_confirm.x + pin_confirm.w / 2, pin_confirm.y + pin_confirm.h / 2) &&
               ptc_ui_rect_contains(pin_confirm, pin_confirm.x, pin_confirm.y) &&
               ptc_ui_rect_contains(pin_confirm, pin_confirm.x + pin_confirm.w - 1, pin_confirm.y + pin_confirm.h - 1) &&
               !ptc_ui_rect_contains(pin_confirm, pin_confirm.x + pin_confirm.w, pin_confirm.y),
               "S01 confirm rectangle includes the visible edges");
    check_stage5_target(&model, ptc_ui_pin_cancel_rect(), PTC_UI_HIT_PIN_CANCEL, 0, "S01 PIN cancel");
    check_stage5_target(&model, ptc_ui_pin_keyboard_rect(), PTC_UI_HIT_PIN_KEYBOARD, 0, "S01 system keyboard");
    check_hit(hit_center(&model, header_language), PTC_UI_HIT_NONE, 0, "I01 PIN intercepts background");
    ptc_ui_pin_finish(&model);

    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_OFFLINE_CODE, PTC_UI_OVERLAY_NONE, "", "", 8, 0, 0, 0);
    for (int i = 0; i < 12; ++i) {
        PtcUiRect key = ptc_ui_numpad_key_rect(i);
        check_stage5_target(&model, key, PTC_UI_HIT_NUMPAD_KEY, i, "S02 redeem key center and edges");
        check_hit(ptc_ui_hit_test(&model, key.x + key.w + 2, key.y + key.h / 2),
                  PTC_UI_HIT_NONE, 0, "I01 redeem key gap");
    }
    PtcUiRect fourth = ptc_ui_code_slot_rect(3), fifth = ptc_ui_code_slot_rect(4);
    PtcUiRect third = ptc_ui_code_slot_rect(2);
    check_true(fifth.x - fourth.x - fourth.w > fourth.x - third.x - third.w,
               "S02 the two four-digit groups have a wider gap");
    check_hit(hit_center(&model, header_language), PTC_UI_HIT_NONE, 0, "I01 redeem intercepts background");
    check_true(ptc_ui_cancel_overlay(&model) && model.view == PTC_UI_CHILD, "S02 input cancellation stays in child view");

    for (int i = -1; i < PTC_UI_PARENT_PAGE_COUNT; ++i) {
        model.view = i < 0 ? PTC_UI_CHILD : PTC_UI_PARENT;
        if (i >= 0) model.parent_page = (PtcUiParentPage)i;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        check_stage5_target(&model, header_language, PTC_UI_HIT_LANGUAGE_SWITCH, 0,
                            "S04 language switch on all six top-level pages");
        model.overlay = PTC_UI_OVERLAY_LANGUAGE;
        check_hit(hit_center(&model, header_language), PTC_UI_HIT_NONE, 0, "I01 language dialog intercepts its origin");
        for (int option = 0; option < 4; ++option)
            check_stage5_target(&model, ptc_ui_language_option_rect(option), PTC_UI_HIT_LANGUAGE_OPTION, option,
                                "S04 language option center and edges");
        check_true(ptc_ui_cancel_overlay(&model), "S04 language dialog closes");
        if (i >= 0) check_int(model.parent_page, i, "I01 language returns to its page");
    }

    model.parent_page = PTC_UI_PARENT_SETTINGS;
    model.selected_index = 7;
    model.overlay = PTC_UI_OVERLAY_LAN_REMOTE;
    for (int i = 0; i < PTC_UI_LAN_REMOTE_ACTION_COUNT; ++i)
        check_stage5_target(&model, ptc_ui_lan_remote_action_rect(i), PTC_UI_HIT_LAN_REMOTE_ACTION, i,
                            "S04 LAN action center and edges");
    check_hit(hit_center(&model, ptc_ui_settings_language_rect()), PTC_UI_HIT_NONE, 0, "I01 LAN intercepts settings");
    check_true(ptc_ui_cancel_overlay(&model) && model.selected_index == 7, "I01 LAN restores shortcut focus");

    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    model.operation = PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT;
    model.confirm_hold_required = true;
    check_stage5_target(&model, ptc_ui_confirm_rect(model.overlay), PTC_UI_HIT_OVERLAY_CONFIRM, 0,
                        "S05 recovery hold target center and edges");
    check_hit(hit_center(&model, header_language), PTC_UI_HIT_NONE, 0, "I01 recovery intercepts header");
    PtcUiConfirmHoldState hold = {0};
    check_true(!ptc_ui_confirm_hold_update(&hold, true, 100, 1000) &&
               !ptc_ui_confirm_hold_update(&hold, true, 850, 1000) &&
               ptc_ui_confirm_hold_progress(&hold, 850, 1000) == 750,
               "S05 partial hold records progress without confirmation");
    check_true(!ptc_ui_confirm_hold_update(&hold, false, 851, 1000) &&
               ptc_ui_confirm_hold_progress(&hold, 851, 1000) == 0 &&
               !ptc_ui_confirm_hold_update(&hold, true, 852, 1000) &&
               ptc_ui_confirm_hold_update(&hold, true, 1852, 1000) &&
               !ptc_ui_confirm_hold_update(&hold, true, 2000, 1000),
               "S05 release resets charge and the next full hold confirms once");
}

static void test_usage_history_and_dual_tab_state(void)
{
    PtcUiModel model;
    PtcUiHit hit;
    PtcUiRect r;
    const char *summary_archive =
        "{\"version\":1,\"day_index\":2379,\"captured_at\":1000,\"rule_source\":\"weekly\","
        "\"limited\":true,\"configured_minutes\":60,\"remaining_available\":true,\"remaining_minutes\":20,"
        "\"consumed_available\":true,\"consumed_minutes\":40,\"granted_minutes\":0}\n";
    const char *timeline_current =
        "{\"version\":1,\"day_index\":2380,\"total_s\":1860,\"unattributed_s\":60,"
        "\"captured_at\":2000,\"updated_at\":2000,\"slots\":[[32,900],[33,900]]}\n";
    memset(&model, 0, sizeof(model));
    check_true(ptc_ui_apply_usage_history_text(&model, 2380,
        summary_archive, NULL, NULL, timeline_current),
        "apply usage history merges summary and timeline");
    check_true(model.usage_history_available, "usage history marked available");
    check_true(model.usage_days[0].total_known && model.usage_days[0].timeline_available &&
        model.usage_days[0].total_minutes == 31 && model.usage_days[0].slot_seconds[32] == 900,
        "today uses timeline total and slots");
    check_true(model.usage_days[1].total_known && !model.usage_days[1].direct_source &&
        !model.usage_days[1].timeline_available && model.usage_days[1].total_minutes == 40,
        "yesterday falls back to legacy summary total");
    check_true(!model.usage_days[2].total_known, "missing day remains unknown");
    ptc_ui_step_usage_day(&model, 3);
    check_true(model.usage_history_selected_offset == 3, "step usage day forward");
    ptc_ui_step_usage_day(&model, 10);
    check_true(model.usage_history_selected_offset == 6, "step usage day clamps to 7-day range");
    ptc_ui_toggle_usage_range(&model);
    check_true(model.usage_history_range == 1, "toggle switches to 30-day range");
    ptc_ui_select_usage_day(&model, 29);
    check_true(model.usage_history_selected_offset == 29, "select day 29 allowed in 30-day range");
    ptc_ui_toggle_usage_range(&model);
    check_true(model.usage_history_selected_offset == 6, "toggling back to 7d clamps selection");

    /* 双页签与使用统计触摸命中校验 */
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SETTINGS;
    model.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
    model.activity_overlay_tab = 0;
    model.usage_history_range = 0;
    r = ptc_ui_activity_tab_rect(1);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_ACTIVITY_TAB && hit.index == 1, "hit test activity log tab");
    for (int i = 0; i < 2; ++i) {
        PtcUiRect key = ptc_ui_activity_shoulder_rect(i);
        check_hit(hit_center(&model, key), PTC_UI_HIT_ACTIVITY_TAB, i, "hit test activity tab shoulder key");
        check_true(!rects_overlap(key, ptc_ui_activity_tab_rect(0)), "activity shoulder does not overlap tab 0");
        check_true(!rects_overlap(key, ptc_ui_activity_tab_rect(1)), "activity shoulder does not overlap tab 1");
    }
    r = ptc_ui_usage_range_rect(1);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_RANGE && hit.index == 1, "hit test 30-day range toggle");
    r = ptc_ui_usage_day_bar_rect(0, 6);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_DAY && hit.index == 0, "hit test rightmost bar selects today");
    r = ptc_ui_usage_day_bar_rect(0, 0);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_DAY && hit.index == 6, "hit test leftmost bar selects oldest day");
    r = ptc_ui_activity_tab_rect(0);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_ACTIVITY_TAB && hit.index == 0, "hit test usage stats tab");
    r = ptc_ui_settings_page_back_rect();
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_OVERLAY_CANCEL, "hit test usage stats back button");
    r = ptc_ui_settings_page_footer_rect(1);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_HISTORY_PREV, "hit test usage stats prev day button");
    r = ptc_ui_settings_page_footer_rect(2);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_HISTORY_NEXT, "hit test usage stats next day button");
    r = ptc_ui_settings_page_primary_rect();
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_RANGE && hit.index == 1, "hit test primary range toggle switches to 30d");
    model.usage_history_range = 1;
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_RANGE && hit.index == 0, "hit test primary range toggle switches back to 7d");
    r = ptc_ui_usage_day_bar_rect(1, 0);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_DAY && hit.index == 29, "hit test 30d leftmost bar selects day 29");
    r = ptc_ui_usage_day_bar_rect(1, 29);
    hit = ptc_ui_hit_test(&model, r.x + r.w / 2, r.y + r.h / 2);
    check_true(hit.kind == PTC_UI_HIT_USAGE_DAY && hit.index == 0, "hit test 30d rightmost bar selects today");
}

static void test_cursor_and_history_detail_navigation(void)
{
    PtcUiModel model;
    PtcUiRect prev_r, next_r, close_r, dialog_r;
    int pos = 0, total = 0;

    /* 1. 使用统计 48 时段槽几何、命中、默认槽与钳制 */
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SETTINGS;
    model.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
    model.activity_overlay_tab = 0;
    model.usage_days[0].timeline_available = true;
    model.usage_days[0].slot_seconds[16] = 600;
    model.usage_days[0].slot_seconds[32] = 900;
    for (int s = 0; s < (int)PTC_USAGE_TIMELINE_SLOTS; ++s) {
        PtcUiRect sr = ptc_ui_usage_timeline_slot_rect(s);
        check_true(sr.w > 0 && sr.h > 0 && sr.x >= 0 && sr.y >= 0 &&
                   sr.x + sr.w <= 1280 && sr.y + sr.h <= 720,
                   "usage timeline slot stays within viewport");
        if (s > 0) {
            check_true(!rects_overlap(ptc_ui_usage_timeline_slot_rect(s - 1), sr),
                       "adjacent usage timeline slots do not overlap");
        }
        check_hit(hit_center(&model, sr), PTC_UI_HIT_USAGE_TIMELINE_SLOT, s,
                  "hit test usage timeline slot when available");
    }
    model.usage_days[1].timeline_available = false;
    check_int(ptc_ui_usage_timeline_default_slot(&model), 16,
              "default timeline slot picks first non-empty slot");
    ptc_ui_step_usage_timeline_slot(&model, -100);
    check_int(model.usage_timeline_selected_slot, 0, "timeline slot clamps at 0");
    ptc_ui_step_usage_timeline_slot(&model, 100);
    check_int(model.usage_timeline_selected_slot, 47, "timeline slot clamps at 47");
    ptc_ui_select_usage_day(&model, 1);
    check_int(model.usage_timeline_selected_slot, 0,
              "selecting day without timeline resets slot to 0");
    check_hit(hit_center(&model, ptc_ui_usage_timeline_slot_rect(16)), PTC_UI_HIT_NONE, 0,
              "timeline slot not hittable when day has no timeline");
    ptc_ui_select_usage_day(&model, 0);
    check_int(model.usage_timeline_selected_slot, 16,
              "selecting day with timeline resets slot to first active slot");

    /* 详情弹窗底栏三按钮几何不重叠且在视口内 */
    dialog_r = ptc_ui_history_detail_dialog_rect();
    prev_r = ptc_ui_history_detail_prev_rect();
    next_r = ptc_ui_history_detail_next_rect();
    close_r = ptc_ui_history_detail_close_rect();
    check_true(dialog_r.w > 0 && dialog_r.h > 0 &&
               prev_r.x >= 0 && prev_r.x + prev_r.w <= 1280 &&
               next_r.x >= 0 && next_r.x + next_r.w <= 1280 &&
               close_r.x >= 0 && close_r.x + close_r.w <= 1280 &&
               !rects_overlap(prev_r, next_r) &&
               !rects_overlap(prev_r, close_r) &&
               !rects_overlap(next_r, close_r),
               "history detail footer buttons are non-overlapping and inside viewport");

    /* 2. 活动日志行命中、详情弹窗防穿透、翻条与优先关闭 */
    model.activity_overlay_tab = 1;
    model.activity_history_available = true;
    model.activity_history_count = 10;
    model.activity_history_page = 0;
    model.activity_history_filter = 0;
    for (int i = 0; i < 10; ++i) {
        snprintf(model.activity_history[i].action, sizeof(model.activity_history[i].action), "today_add");
        model.activity_history[i].minutes = (uint16_t)(10 + i);
    }
    check_int(ptc_ui_activity_visible_count(&model), 8, "activity page 0 shows 8 rows");
    for (int row = 0; row < 8; ++row) {
        check_hit(hit_center(&model, ptc_ui_activity_row_rect(row)),
                  PTC_UI_HIT_ACTIVITY_ROW, row, "activity log row is hittable");
    }
    model.activity_detail_open = true;
    model.activity_detail_record_index = ptc_ui_activity_record_index_for_row(&model, 7);
    ptc_ui_activity_detail_position(&model, &pos, &total);
    check_true(pos == 8 && total == 10, "activity detail reports 8/10 position");
    check_hit(hit_center(&model, prev_r), PTC_UI_HIT_HISTORY_DETAIL_PREV, 0,
              "activity detail prev button hit");
    check_hit(hit_center(&model, next_r), PTC_UI_HIT_HISTORY_DETAIL_NEXT, 0,
              "activity detail next button hit");
    check_hit(hit_center(&model, close_r), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "activity detail close button hit");
    check_hit(ptc_ui_hit_test(&model, 10, 10), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "clicking outside activity detail closes modal");
    check_hit(hit_center(&model, ptc_ui_activity_row_rect(0)), PTC_UI_HIT_NONE, 0,
              "activity detail shields background list rows");
    check_hit(hit_center(&model, ptc_ui_settings_page_footer_rect(1)), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "clicking footer outside activity detail does not fall through to paging");
    check_true(ptc_ui_activity_step_detail(&model, 1), "activity detail steps across page boundary");
    check_int(model.activity_history_page, 1, "activity stepping to 9th item advances to page 1");
    check_int(model.activity_focus_index, 0, "activity stepping to 9th item focuses row 0");
    check_true(ptc_ui_cancel_overlay(&model) && !model.activity_detail_open &&
               model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY,
               "cancel closes activity detail first without closing overlay");

    /* 3. 加时码使用记录行命中、详情弹窗防穿透、翻条与优先关闭 */
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.overlay = PTC_UI_OVERLAY_REDEMPTION_HISTORY;
    model.redemption_history_available = true;
    model.redemption_history_count = 8;
    model.redemption_history_page = 0;
    check_int(ptc_ui_redemption_visible_count(&model), 6, "redemption page 0 shows 6 rows");
    for (int row = 0; row < 6; ++row) {
        check_hit(hit_center(&model, ptc_ui_redemption_row_rect(row)),
                  PTC_UI_HIT_REDEMPTION_ROW, row, "redemption history row is hittable");
    }
    model.redemption_detail_open = true;
    model.redemption_detail_record_index = ptc_ui_redemption_record_index_for_row(&model, 5);
    ptc_ui_redemption_detail_position(&model, &pos, &total);
    check_true(pos == 6 && total == 8, "redemption detail reports 6/8 position");
    check_hit(hit_center(&model, prev_r), PTC_UI_HIT_HISTORY_DETAIL_PREV, 0,
              "redemption detail prev button hit");
    check_hit(hit_center(&model, next_r), PTC_UI_HIT_HISTORY_DETAIL_NEXT, 0,
              "redemption detail next button hit");
    check_hit(hit_center(&model, close_r), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "redemption detail close button hit");
    check_hit(ptc_ui_hit_test(&model, 10, 10), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "clicking outside redemption detail closes modal");
    check_hit(hit_center(&model, ptc_ui_redemption_row_rect(0)), PTC_UI_HIT_NONE, 0,
              "redemption detail shields background list rows");
    check_hit(hit_center(&model, ptc_ui_redemption_history_next_rect()), PTC_UI_HIT_HISTORY_DETAIL_CLOSE, 0,
              "clicking footer outside redemption detail does not fall through to paging");
    check_true(ptc_ui_redemption_step_detail(&model, 1), "redemption detail steps across page boundary");
    check_int(model.redemption_history_page, 1, "redemption stepping to 7th item advances to page 1");
    check_int(model.redemption_focus_index, 0, "redemption stepping to 7th item focuses row 0");
    check_true(ptc_ui_cancel_overlay(&model) && !model.redemption_detail_open &&
               model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY,
               "cancel closes redemption detail first without closing overlay");

    /* 4. 就寝页右栏「今晚例外」按钮在 Weekly / Calendar / Scheduled 三节均可到达 */
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;

    model.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
    model.selected_index = 13;
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 19, "weekly right from 13 reaches right-column skip button");
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 20, "weekly right from 19 reaches restore button");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, 19, "weekly left from 20 returns to skip button");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, 8, "weekly left from 19 returns to nearest left-column control");
    check_true(ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_WEEKLY, model.selected_index).x < 830,
               "weekly left from 19 lands inside left column");
    model.selected_index = 19;
    ptc_ui_move_bedtime_focus(&model, 0, 1);
    check_int(model.selected_index, 9, "weekly down from 19 reaches discard footer button");

    model.bedtime_section = PTC_UI_BEDTIME_CALENDAR;
    model.selected_index = 2;
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 6, "calendar right from 2 reaches right-column skip button");
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 7, "calendar right from 6 reaches restore button");
    ptc_ui_move_bedtime_focus(&model, 0, 1);
    check_int(model.selected_index, 4, "calendar down from 7 reaches save button");

    model.bedtime_section = PTC_UI_BEDTIME_SCHEDULED;
    model.selected_index = 3;
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 6, "scheduled right from 3 reaches right-column skip button");
    ptc_ui_move_bedtime_focus(&model, 1, 0);
    check_int(model.selected_index, 7, "scheduled right from 6 reaches restore button");
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    ptc_ui_move_bedtime_focus(&model, -1, 0);
    check_int(model.selected_index, 3, "scheduled left from 6 returns to left card");

    /* 5. 离线加时主页 Mode 1 文件配对下载源开关导航（28=GitHub, 29=Gitee；中文默认选中 Gitee） */
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_GRANT;
    model.grant_hub_mode = 1;
    model.selected_index = 5;
    ptc_ui_move_parent_selection(&model, 0, -1);
    check_int(model.selected_index, 29, "grant mode 1 up from primary lands on active Gitee source");
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 28, "grant mode 1 left from Gitee reaches GitHub source");
    ptc_ui_move_parent_selection(&model, 1, 0);
    check_int(model.selected_index, 29, "grant mode 1 right from GitHub returns to Gitee");
    ptc_ui_move_parent_selection(&model, -1, 0);
    ptc_ui_move_parent_selection(&model, -1, 0);
    check_int(model.selected_index, 1, "grant mode 1 left from GitHub returns to mode tab 1");
    model.selected_index = 29;
    ptc_ui_move_parent_selection(&model, 0, 1);
    check_int(model.selected_index, 5, "grant mode 1 down from Gitee returns to primary button");

    /* 6. 日历管理与排障指引打开时的初始焦点 */
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_PARENT;
    check_true(ptc_ui_open_calendar_manager(&model), "open calendar manager succeeds");
    check_true(model.calendar_focus_zone == 1 && model.calendar_focus_index == 0,
               "calendar manager opens with content zone index 0 focused");
    memset(&model, 0, sizeof(model));
    ptc_ui_open_support_guide(&model);
    check_true(model.support_guide_focus_zone == 2 && model.support_guide_focus_index == 2,
               "support guide opens with footer return button focused");
}

int main(void)
{
    test_stage5_modal_geometry();
    test_direct_usage_freshness();
    test_policy_status();
    test_home_details_status();
    test_today_projection();
    test_child_projection_boundaries();
    test_overview_layout_and_state();
    test_today_details_navigation();
    test_today_settings_links();
    test_config_backup_layout();
    test_data_freshness_and_software_update();
    test_child_forecast_focus();
    test_online_update_layout();
    test_upgrade_flow_and_grace_state();
    test_dock_ui();
    test_dock_editor_preview();
    test_calendar_update_tab();
    test_calendar_nearest_page();
    test_calendar_manager_surface();
    test_calendar_rule_editor_entries();
    test_language_and_short_weekly_limits();
    test_quota_recheck_decisions();
    test_today_quick_add_preview();
    test_global_time_projection_and_direct_inputs();
    test_time_menu_modal_touch_guards();
    test_reworked_settings_and_block_targets();
    test_visual_action_boundaries();
    test_plan_polish();
    test_today_decision_and_plan_review();
    test_support_next_step();
    test_redemption_failure_next_steps();
    test_grant_flow_polish();
    test_home_redesign();
    test_theme_resolution();
    test_parent_status_summary();
    test_release_navigation();
    test_standalone_parent_release();
    test_shortcut_hold_and_setup_migration();
    test_setup_advisory_state();
    test_bedtime_save_restriction_projection();
    test_plan_blocking_save_gates();
    test_rule_result_guidance();
    test_numeric_input();
    test_pin_input();
    test_time_previews();
    test_candidate_navigation();
    test_common_control_geometry();
    test_plan_control_geometry();
    test_release_hit_targets();
    test_user_state_mapping();
    test_redemption_history_state();
    test_balanced_feature_state();
    test_typed_usage_history();
    test_usage_history_and_dual_tab_state();
    test_cursor_and_history_detail_navigation();
    test_forecast_day_decision_and_navigation();
    if (failures) return 1;
    puts("PTC release UI state tests passed");
    return 0;
}
