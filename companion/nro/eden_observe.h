#ifndef PTC_EDEN_OBSERVE_H
#define PTC_EDEN_OBSERVE_H

#ifdef PLAYWISE_EDEN
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "ui_model.h"
#include "ui_state.h"
#include "ui_layout.h"
#include "../../common/protocol/request_type.h"

static inline bool ptc_eden_plan_request_recordable(PtcRequestType type)
{
    return type == PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR ||
        type == PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR || type == PTC_REQUEST_SET_BEDTIME_POLICY ||
        type == PTC_REQUEST_SET_SCHOOL_POLICY || type == PTC_REQUEST_SKIP_SCHOOL || type == PTC_REQUEST_CLEAR_SCHOOL_SKIP;
}

typedef struct {
    uint64_t sequence;
    bool active;
} PtcEdenInputObservation;

void ptc_eden_trace_stage(unsigned stage, int detail);

static inline bool ptc_eden_format_input(char *out, size_t size,
    const PtcEdenInputObservation *input, uint64_t instance, uint64_t tick)
{
    if (!out || !size) return false;
    out[0] = '\0';
    if (!input) return false;
    int n = snprintf(out, size,
        "{\"schema_version\":1,\"input_stream_version\":1,\"input_sampling_version\":2,"
        "\"instance\":\"%llx\",\"sequence\":%llu,\"tick\":\"%llu\","
        "\"input_sequence\":%llu,\"input_active\":%s}",
        (unsigned long long)instance, (unsigned long long)input->sequence,
        (unsigned long long)tick, (unsigned long long)input->sequence, input->active ? "true" : "false");
    if (n < 0 || (size_t)n >= size) { out[0] = '\0'; return false; }
    return true;
}

enum {
    PTC_EDEN_TRACE_INPUT = 1, PTC_EDEN_TRACE_DISPATCH_DONE,
    PTC_EDEN_TRACE_TICK_BEGIN, PTC_EDEN_TRACE_TICK_END,
    PTC_EDEN_TRACE_POLL_BEGIN, PTC_EDEN_TRACE_POLL_END,
    PTC_EDEN_TRACE_DRAW_BEGIN, PTC_EDEN_TRACE_FRAMEBUFFER_READY,
    PTC_EDEN_TRACE_CONTENT_DONE, PTC_EDEN_TRACE_PRESENT_DONE,
    PTC_EDEN_TRACE_OBSERVE_BEGIN, PTC_EDEN_TRACE_OBSERVE_END,
    PTC_EDEN_TRACE_REQUEST_BEGIN, PTC_EDEN_TRACE_REQUEST_END,
    PTC_EDEN_TRACE_FORMAT_FAILED, PTC_EDEN_TRACE_PRESENT_BEGIN
};

static inline bool ptc_eden_format_progress(char *out, size_t size,
    const PtcEdenInputObservation *input, unsigned stage, int detail,
    uint64_t instance, uint64_t sequence, uint64_t tick)
{
    if (!out || !size) return false;
    out[0] = '\0';
    if (!input || stage < PTC_EDEN_TRACE_INPUT || stage > PTC_EDEN_TRACE_PRESENT_BEGIN) return false;
    int n = snprintf(out, size,
        "{\"schema_version\":1,\"instance\":\"%llx\",\"sequence\":%llu,\"tick\":\"%llu\","
        "\"stage\":%u,\"detail\":%d,\"input_sequence\":%llu,\"input_active\":%s}",
        (unsigned long long)instance, (unsigned long long)sequence, (unsigned long long)tick,
        stage, detail, (unsigned long long)input->sequence, input->active ? "true" : "false");
    if (n < 0 || (size_t)n >= size) { out[0] = '\0'; return false; }
    return true;
}

static inline void ptc_eden_sample_input(PtcEdenInputObservation *input, bool active)
{
    if (!input) return;
    if (input->sequence < UINT64_MAX) ++input->sequence;
    input->active = active;
}

static inline bool ptc_eden_target(char *out, size_t size, size_t *used,
                                   const char *name, PtcUiRect rect)
{
    int n = snprintf(out + *used, size - *used, ",\"%s\":[%d,%d]",
        name, rect.x + rect.w / 2, rect.y + rect.h / 2);
    if (n < 0 || (size_t)n >= size - *used) return false;
    *used += (size_t)n;
    return true;
}

/* Stable numeric source IDs; never copy a model's arbitrary string to JSON. */
static inline int ptc_eden_rule_source(const char *source)
{
    static const char *names[] = {"weekly", "today_override", "scheduled_override",
        "statutory_holiday", "makeup_workday"};
    if (source) for (int i = 0; i < 5; ++i) if (!strcmp(source, names[i])) return i;
    return -1;
}

/* Fixed result IDs only; never export the model's free-form feedback text. */
static inline int ptc_eden_notification_feedback(const PtcUiModel *m)
{
    if (!strcmp(m->reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PROBED_MISSING)) ||
        !strcmp(m->reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PROBED_NEED_HIDE))) return 1;
    const PtcUiTextId keys[] = {PTC_UI_T_NOTICE_PROBED, PTC_UI_T_NOTICE_TEST_NEEDS_CONFIG,
        PTC_UI_T_NOTICE_TEST_SENT, PTC_UI_T_NOTICE_TEST_FAILED, PTC_UI_T_REASON_NOTICE_SAVE_FAILED};
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        if (!strcmp(m->reason_test_message, ptc_ui_text(keys[i]))) return (int)i + 1;
    return 0;
}

/* Test-only observation, never an action or authentication interface. Keep this
 * whitelist numeric: model strings can contain PINs, codes or pairing secrets. */
static inline bool ptc_eden_format_ui(const PtcUiModel *m, char *out, size_t size)
{
    int n;
    size_t used;
    if (!out || size == 0) return false;
    out[0] = '\0';
    if (!m) return false;
    n = snprintf(out, size,
        "{\"view\":%d,\"parent_page\":%d,\"overlay\":%d,"
        "\"setup_step\":%d,\"setup_active\":%s,\"waiting\":%s,"
        "\"status_loaded\":%s,\"error_code\":%d,\"selected_index\":%d,"
        "\"today_quick_add_option\":%d,\"quick_add_refresh_pending\":%s,\"header_language_focused\":%s,"
        "\"pin_length\":%u,\"numpad_length\":%u,\"numpad_purpose\":%d,"
        "\"code_result_failed\":%s,\"code_result_pending\":%s,\"overlay_animating\":%s,"
        "\"plan_page\":%d,\"overlay_selection\":%d,\"editor_index\":%d,"
        "\"weekly_dirty\":%s,\"confirm_hold_required\":%s,\"config_groups\":%u,"
        "\"config_backup_ready\":%s,\"daily_buffer_available\":%s,\"daily_buffer_claimed\":%s,"
        "\"daily_restriction_active\":%s,\"dock_restriction_active\":%s,"
        "\"bedtime_active\":%s,\"bedtime_skipped\":%s,\"eye_resting\":%s,"
        "\"restricted_now\":%d,\"unrestricted_today\":%d,\"today_minutes\":%u,"
        "\"disable_flag_present\":%s,\"recovery_active\":%s,\"diagnostic_status\":%d,"
        "\"temporary_unlocked\":%s,\"parent_footer_status_visible\":%s,"
        "\"update_hub_tab\":%d,\"software_info_qr_tab\":%d,\"software_info_repo_source\":%d,"
        "\"update_repo_qr_open\":%s,\"activity_overlay_tab\":%d,"
        "\"usage_history_available\":%s,\"usage_history_range\":%d,"
        "\"usage_history_selected_offset\":%d,",
        (int)m->view, (int)m->parent_page, (int)m->overlay, m->setup_step,
        strcmp(m->setup_phase, "active") == 0 ? "true" : "false",
        m->waiting ? "true" : "false", m->status_loaded ? "true" : "false",
        m->error_code, m->selected_index, m->today_quick_add_option,
        m->quick_add_refresh_pending ? "true" : "false", m->header_language_focused ? "true" : "false",
        (unsigned)strlen(m->pin_text),
        (unsigned)strlen(m->numpad_text), (int)m->numpad_purpose,
        m->code_result_failed ? "true" : "false", m->code_result_pending ? "true" : "false",
        ((m->overlay != PTC_UI_OVERLAY_NONE && m->overlay_open_frames < PTC_UI_OVERLAY_OPEN_FRAMES) ||
         m->closing_overlay != PTC_UI_OVERLAY_NONE) ? "true" : "false",
        (int)m->plan_page, m->overlay_selection, m->editor_index,
        m->weekly_dirty ? "true" : "false", m->confirm_hold_required ? "true" : "false",
        (unsigned)m->config_groups, m->config_backup_ready ? "true" : "false",
        m->daily_buffer_available ? "true" : "false", m->daily_buffer_claimed ? "true" : "false",
        m->daily_restriction_active ? "true" : "false", m->dock_restriction_active ? "true" : "false",
        m->bedtime_active ? "true" : "false", m->bedtime_skipped ? "true" : "false",
        strcmp(m->eye_care_phase, "resting") == 0 ? "true" : "false",
        m->restricted_now, m->unrestricted_today, (unsigned)m->forecast[0].minutes,
        m->disable_flag_present ? "true" : "false", m->recovery_active ? "true" : "false",
        (int)m->diagnostic_status,
        (m->temporary_unlocked_available && m->temporary_unlocked) ? "true" : "false",
        ptc_ui_parent_footer_status_visible(m) ? "true" : "false",
        m->update_hub_tab, m->software_info_qr_tab, m->software_info_repo_source,
        m->update_repo_qr_open ? "true" : "false", m->activity_overlay_tab,
        m->usage_history_available ? "true" : "false", m->usage_history_range,
        m->usage_history_selected_offset);
    if (n < 0 || (size_t)n >= size) { out[0] = '\0'; return false; }
    used = (size_t)n;
    n = snprintf(out + used, size - used,
        "\"auth_cooldown_seconds\":%d,\"parent_support_only\":%s,"
        "\"quota_refresh_failed\":%s,\"confirm_hold_progress\":%u,"
        "\"quota_draft_minutes\":%d,\"played_minutes\":%d,"
        "\"setup_review_active\":%s,\"setup_review_option\":%d,"
        "\"notification_preview\":%d,\"reason_notifications_enabled\":%s,"
        "\"reason_external_notifications\":%d,\"reason_detail_ready\":%s,"
        "\"reason_overlay_installed\":%s,\"notification_feedback\":%d,\"notification_checked\":%s,"
        "\"grant_hub_mode\":%d,\"grant_qr_visible\":%s,\"grant_has_code\":%s,"
        "\"grant_offline_html_source\":%d,\"parent_export_html_written\":%s,",
        m->auth_cooldown_seconds, m->parent_support_only ? "true" : "false",
        m->quota_refresh_failed ? "true" : "false", (unsigned)m->confirm_hold_progress,
        m->overlay == PTC_UI_OVERLAY_CONFIRM && m->operation == PTC_UI_OPERATION_SET_TODAY_LIMIT
            ? (int)m->draft_minutes : -1,
        m->played_minutes_available ? m->played_minutes : -1,
        m->setup_review_active ? "true" : "false", ptc_ui_setup_next_option(m),
        m->notification_preview, m->reason_notifications_enabled ? "true" : "false",
        m->reason_external_notifications, m->reason_detail_ready ? "true" : "false",
        m->reason_overlay_installed ? "true" : "false", ptc_eden_notification_feedback(m),
        m->notification_checked ? "true" : "false",
        ptc_ui_grant_hub_active_mode(m), ptc_ui_pairing_qr_visible(m) ? "true" : "false",
        m->grant_has_code ? "true" : "false",
        ptc_ui_grant_offline_html_source(m), m->parent_export_html_written ? "true" : "false");
    if (n < 0 || (size_t)n >= size - used) goto fail;
    used += (size_t)n;
    /* Only this non-secret editor value is observable; other numeric entry
       buffers can contain a PIN or an offline code and stay private. */
    uint16_t minutes = 0;
    bool editor_valid = m->overlay == PTC_UI_OVERLAY_MINUTE_EDITOR &&
        m->numpad_purpose == PTC_UI_NUMPAD_DOCK_MINUTES && ptc_ui_duration_value(m, &minutes);
    PtcDockPolicy edited = m->draft_dock_policy;
    edited.force_docked = false;
    edited.undocked_limit_enabled = true;
    edited.undocked_daily_minutes = minutes;
    PtcUiDockPreview current, after;
    ptc_ui_project_dock_policy(m, &m->dock_policy, (int64_t)time(NULL), &current);
    ptc_ui_project_dock_policy(m, &edited, (int64_t)time(NULL), &after);
    n = snprintf(out + used, size - used,
        "\"dock_dirty\":%s,\"dock_used\":%d,\"dock_usage_known\":%s,"
        "\"dock_editor_minutes\":%d,\"dock_current_preview\":%d,\"dock_after_preview\":%d,"
        "\"dock_after_remaining\":%d,",
        m->dock_dirty ? "true" : "false", m->undocked_used_minutes,
        m->undocked_usage_available ? "true" : "false", editor_valid ? (int)minutes : -1,
        (int)current.state, editor_valid ? (int)after.state : -1,
        editor_valid && after.remaining_known ? after.remaining_minutes : -1);
    if (n < 0 || (size_t)n >= size - used) goto fail;
    used += (size_t)n;
    /* Insert read-only plan state before geometry. Policy values contain no
     * authentication material and are also checked against saved receipts. */
    n = snprintf(out + used, size - used,
        "\"calendar_tab\":%d,\"calendar_selected\":%d,\"calendar_count\":%d,"
        "\"calendar_builtin\":%s,\"bedtime_section\":%d,\"bedtime_dirty\":%s,"
        "\"bedtime_editor_day\":%d,\"bedtime_special_kind\":%d,"
        "\"bedtime_draft_enabled\":%s,\"bedtime_draft_calendar\":%s,"
        "\"bedtime_draft_present\":%s,\"bedtime_draft_start_day\":%u,\"bedtime_draft_end_day\":%u,"
        "\"bedtime_windows\":[",
        m->calendar_manager_tab, m->calendar_manager_selected, m->calendar_manager_count,
        m->calendar_builtin ? "true" : "false", (int)m->bedtime_section, m->bedtime_dirty ? "true" : "false",
        m->bedtime_editor_day, m->bedtime_special_kind,
        m->draft_bedtime_policy.enabled ? "true" : "false", m->draft_bedtime_policy.calendar_enabled ? "true" : "false",
        m->draft_bedtime_policy.scheduled_override.present ? "true" : "false",
        (unsigned)m->draft_bedtime_policy.scheduled_override.start_day_index,
        (unsigned)m->draft_bedtime_policy.scheduled_override.end_day_index);
    if (n < 0 || (size_t)n >= size - used) goto fail;
    used += (size_t)n;
    for (int i = 0; i < 10; ++i) {
        const PtcBedtimeSpecialRule *special = i < 7 ? NULL :
            (i == 7 ? &m->draft_bedtime_policy.holiday_rule :
             (i == 8 ? &m->draft_bedtime_policy.makeup_workday_rule : &m->draft_bedtime_policy.scheduled_override.rule));
        const PtcBedtimeWindow *w = i < 7 ? &m->draft_bedtime_policy.week[i] : &special->window;
        n = snprintf(out + used, size - used, "%s[%d,%u,%u]", i ? "," : "",
            special ? (int)special->mode : (int)w->enabled, (unsigned)w->start_minute, (unsigned)w->end_minute);
        if (n < 0 || (size_t)n >= size - used) goto fail;
        used += (size_t)n;
    }
    n = snprintf(out + used, size - used,
        "],\"school_dirty\":%s,\"school_editor_day\":%d,\"school_editor_count\":%u,"
        "\"school_enabled\":%s,\"school_active\":%s,\"school_skipped_id\":%llu,\"school_date_mode\":%d,\"forecast\":[",
        m->school_dirty ? "true" : "false", m->school_editor_day,
        m->school_edit_date ? m->draft_school_policy.date_windows.count : m->draft_school_policy.week[m->school_editor_day].count,
        m->school_status.enabled ? "true" : "false", m->school_status.current.active ? "true" : "false",
        (unsigned long long)m->school_status.skipped.window_instance_id, (int)m->draft_school_policy.date_mode);
    if (n < 0 || (size_t)n >= size - used) goto fail;
    used += (size_t)n;
    for (unsigned i = 0; i < PTC_RESULT_FORECAST_DAYS; ++i) {
        const PtcResultForecastDay *f = &m->forecast[i];
        n = snprintf(out + used, size - used, "%s[%u,%d,%u,%d,%s]", i ? "," : "",
            (unsigned)f->day_index, f->mode, (unsigned)f->minutes,
            ptc_eden_rule_source(f->rule_source), f->calendar_covered ? "true" : "false");
        if (n < 0 || (size_t)n >= size - used) goto fail;
        used += (size_t)n;
    }
    n = snprintf(out + used, size - used, "],\"targets\":{\"width\":1280,\"height\":720");
    if (n < 0 || (size_t)n >= size - used) goto fail;
    used += (size_t)n;
    if (!ptc_eden_target(out, size, &used, "holiday_manage", ptc_ui_holiday_manage_rect())) goto fail;
    for (int i = 0; i < 11; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "bedtime_field_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_bedtime_field_rect(m->bedtime_section, i))) goto fail;
    }
    if (m->plan_page == PTC_UI_PLAN_PAGE_BEDTIME && m->bedtime_section != PTC_UI_BEDTIME_SCHOOL) {
        for (int i = PTC_UI_BEDTIME_WEEKLY; i <= PTC_UI_BEDTIME_SCHEDULED; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "bedtime_section_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_bedtime_section_rect(i))) goto fail;
        }
    }
    if (m->bedtime_section == PTC_UI_BEDTIME_SCHOOL && m->plan_page == PTC_UI_PLAN_PAGE_BEDTIME) {
        for (int i = 0; i < PTC_UI_SCHOOL_FIELD_COUNT; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "school_field_%d", i);
            if (ptc_ui_school_field_visible(m, i) &&
                !ptc_eden_target(out, size, &used, key, ptc_ui_school_field_rect(m, i))) goto fail;
        }
    }
    for (int i = 0; i < 5; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "bedtime_preset_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_bedtime_preset_rect(m->overlay, i))) goto fail;
    }
    for (int i = 0; i < 3; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "bedtime_editor_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_bedtime_overlay_field_rect(m->overlay, i))) goto fail;
    }
    if (!ptc_eden_target(out, size, &used, "overlay_back", ptc_ui_cancel_rect(m->overlay)) ||
        !ptc_eden_target(out, size, &used, "overlay_complete", ptc_ui_confirm_rect(m->overlay)) ||
        !ptc_eden_target(out, size, &used, "plan_back", ptc_ui_parent_subpage_footer_rect(0))) goto fail;
    if (!ptc_eden_target(out, size, &used, "setup_primary", ptc_ui_setup_primary_rect()) ||
        !ptc_eden_target(out, size, &used, "setup_notifications", ptc_ui_setup_notifications_rect()) ||
        !ptc_eden_target(out, size, &used, "setup_lan_remote", ptc_ui_setup_lan_remote_rect()) ||
        !ptc_eden_target(out, size, &used, "header_language", ptc_ui_header_language_rect()) ||
        !ptc_eden_target(out, size, &used, "settings_language", ptc_ui_settings_language_rect()) ||
        !ptc_eden_target(out, size, &used, "settings_help_cta", ptc_ui_settings_help_cta_rect()) ||
        !ptc_eden_target(out, size, &used, "child_code", ptc_ui_child_submit_rect()) ||
        !ptc_eden_target(out, size, &used, "pin_confirm", ptc_ui_pin_confirm_rect()) ||
        !ptc_eden_target(out, size, &used, "parent_status_footer", ptc_ui_parent_status_footer_rect(m))) goto fail;
    if (m->overlay == PTC_UI_OVERLAY_NOTIFICATIONS) {
        for (int i = 0; i < PTC_UI_NOTIFICATION_OPTION_COUNT; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "notification_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_notification_option_rect(i))) goto fail;
        }
        for (int i = 0; i < 2; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "notice_preview_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_notification_preview_tab_rect(i))) goto fail;
        }
    }
    if (!ptc_eden_target(out, size, &used, "child_buffer", ptc_ui_child_buffer_rect())) goto fail;
    /* Only publish geometry for the current page. All centers come from the
     * production layout; the observer cannot submit or authorize an action. */
    for (int i = 0; i < 5; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "tab_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_parent_tab_rect(i))) goto fail;
    }
    for (int i = 0; i < 8; ++i) {
        char key[24];
        if (m->parent_page == PTC_UI_PARENT_TODAY && i == 1) {
            for (int option = 0; option < 4; ++option) {
                snprintf(key, sizeof(key), "quick_add_%d", option);
                if (!ptc_eden_target(out, size, &used, key, ptc_ui_today_quick_add_rect(option))) goto fail;
            }
            continue;
        }
        PtcUiRect rect = m->parent_page == PTC_UI_PARENT_TODAY ? ptc_ui_today_card_rect(i) :
            (m->parent_page == PTC_UI_PARENT_PLAN ? ptc_ui_plan_card_rect(i) :
             (m->parent_page == PTC_UI_PARENT_SUPPORT ? ptc_ui_support_card_rect(i) : ptc_ui_settings_card_rect(i)));
        snprintf(key, sizeof(key), "card_%d", i);
        if (!ptc_eden_target(out, size, &used, key, rect)) goto fail;
    }
    for (int i = 0; i < 7; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "week_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_weekly_day_minutes_rect(i))) goto fail;
    }
    for (int i = 0; i < 19; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "backup_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_config_backup_field_rect(i))) goto fail;
    }
    for (int i = 0; i < 11; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "dock_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_dock_field_rect(i))) goto fail;
    }
    for (int i = 0; i < 2; ++i) {
        char key[24];
        snprintf(key, sizeof(key), "duration_%d", i);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_minute_editor_field_rect((PtcUiDurationField)i))) goto fail;
    }
    if (!ptc_eden_target(out, size, &used, "eye_master", ptc_ui_eye_care_page_master_rect()) ||
        !ptc_eden_target(out, size, &used, "bedtime_master", ptc_ui_bedtime_master_switch_rect())) goto fail;
    if (m->overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY) {
        for (int i = 0; i < 2; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "activity_tab_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_activity_tab_rect(i))) goto fail;
            snprintf(key, sizeof(key), "usage_range_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_usage_range_rect(i))) goto fail;
        }
    }
    if (m->overlay == PTC_UI_OVERLAY_ONLINE_UPDATE || m->overlay == PTC_UI_OVERLAY_SOFTWARE_INFO) {
        if (!ptc_eden_target(out, size, &used, "update_repo_qr_btn", ptc_ui_update_repo_qr_button_rect())) goto fail;
    }
    if (m->parent_page == PTC_UI_PARENT_GRANT) {
        for (int i = 0; i < 3; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "grant_mode_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_grant_hub_mode_rect(i))) goto fail;
        }
        for (int i = 0; i < 2; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "grant_aux_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_grant_aux_rect(i))) goto fail;
        }
        for (int i = 0; i < 2; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "grant_offline_src_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_grant_offline_source_rect(i))) goto fail;
        }
        if (!ptc_eden_target(out, size, &used, "grant_qr_reveal", ptc_ui_qr_reveal_rect()) ||
            !ptc_eden_target(out, size, &used, "grant_qr_export", ptc_ui_qr_export_rect()) ||
            !ptc_eden_target(out, size, &used, "grant_generate", ptc_ui_grant_generate_rect())) goto fail;
        for (int i = 0; i < 5; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "grant_preset_%d", i);
            if (!ptc_eden_target(out, size, &used, key, ptc_ui_grant_preset_rect(i))) goto fail;
        }
    }
    for (int digit = 0; digit <= 9; ++digit) {
        char key[16];
        snprintf(key, sizeof(key), "pin_%d", digit);
        if (!ptc_eden_target(out, size, &used, key, ptc_ui_pin_key_rect(digit))) goto fail;
        snprintf(key, sizeof(key), "code_%d", digit);
        if (!ptc_eden_target(out, size, &used, key,
                m->overlay == PTC_UI_OVERLAY_MINUTE_EDITOR
                    ? ptc_ui_minute_editor_key_rect(digit == 0 ? 10 : digit - 1)
                    : ptc_ui_numpad_key_rect(digit == 0 ? 10 : digit - 1))) goto fail;
    }
    if (size - used < 3) goto fail;
    memcpy(out + used, "}}", 3);
    return true;
fail:
    out[0] = '\0';
    return false;
}

void ptc_eden_observe_ui(const PtcUiModel *model);
void ptc_eden_observe_input(bool active);
#endif
#endif
