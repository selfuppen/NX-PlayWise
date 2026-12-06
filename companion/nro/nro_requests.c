#define _POSIX_C_SOURCE 200809L
#include "nro_app_internal.h"
#include "../../common/protocol/request_schema.h"

void begin_wait(UiState *ui, const char *type, const char *message)
{
    ui->request_view = ui->model.view;
    ui->waiting = true;
    ui->elapsed_ms = 0;
    ui->result_poll_at_ms = ptc_ui_anim_now_ms();
    ui->last_result[0] = '\0';
    ui->model.result_status[0] = '\0';
    ui->model.feedback_detail[0] = '\0';
    set_command_name(ui, type);
    sync_transport_label(ui);
    if (message) snprintf(ui->model.message, sizeof(ui->model.message), "%s", message);
}

void submit_transport_empty(UiState *ui, const char *type, const char *ok_message, const char *fail_prefix)
{
    PtcCompanionStatus status;
    if (ui->waiting) return;
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_empty(&ui->transport, ui->active_request_id, time(NULL), type);
    set_command_name(ui, type);
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, type, ok_message);
        return;
    }
    ui->waiting = false;
    set_message(ui, fail_prefix, status);
}

void submit_status(UiState *ui)
{
    submit_status_with_origin(ui, PTC_UI_STATUS_OTHER);
}

void refresh_status_on_navigation(UiState *ui)
{
    time_t now;
    struct tm local;
    uint16_t day;
    if (!ui || ui->waiting || ui->recovering_redemption || ui->status_refresh_pending ||
        ui->transport.suspended) return;
    now = time(NULL);
    /* Navigation may reuse display data, never an action's safety precheck.
     * Keep the original timestamp so the visible age/manual refresh stay true. */
    if (!ui->model.home_details_refresh_failed &&
        strcmp(ui->model.result_status, "ok") == 0 &&
        ptc_ui_status_is_fresh(&ui->model, (int64_t)now) &&
        localtime_r(&now, &local) &&
        ptc_day_index_from_date((uint16_t)(local.tm_year + 1900), (uint8_t)(local.tm_mon + 1),
            (uint8_t)local.tm_mday, &day) && day == ui->model.day_index) return;
    submit_status(ui);
}

void submit_status_with_origin(UiState *ui, PtcUiStatusOrigin origin)
{
    PtcCompanionStatus status;
    if (!ui || ui->waiting) {
        return;
    }
    if (ui->model.view == PTC_UI_PARENT && ui->model.parent_page == PTC_UI_PARENT_GRANT &&
        ui->model.overlay == PTC_UI_OVERLAY_NONE)
        (void)load_redemption_history(ui);
    if (ui->model.overlay == PTC_UI_OVERLAY_HOME_DETAILS)
        ui->model.home_details_refresh_failed = true;
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_status(&ui->transport, ui->active_request_id, time(NULL));
#ifndef PLAYWISE_EDEN
    if (ui->status_trace.active)
        ptc_ui_status_trace_record(&ui->status_trace, ui->active_request_id, origin,
            armTicksToNs(armGetSystemTick()), appletGetFocusState(), status);
#else
    (void)origin;
#endif
    set_command_name(ui, "status");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        const char *wait_message = ui->model.view != PTC_UI_SETUP
            ? ptc_ui_text(PTC_UI_T_REFRESHING_TODAY_S_STATUS)
            : (ptc_ui_setup_message_visible(&ui->model) ? NULL : "");
        begin_wait(ui, "status", wait_message);
    } else {
        ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_STATUS, PTC_ERR_PCTL_READ_FAILED);
        set_message(ui, ptc_ui_text(PTC_UI_T_REFRESH_FAILED), status);
    }
}

void activate_parent_status(UiState *ui)
{
    if (ptc_ui_parent_status_alert_visible(&ui->model)) {
        ui->model.parent_page = PTC_UI_PARENT_SUPPORT;
        ui->model.parent_footer_focused = false;
        ui->model.selected_index = ptc_ui_support_recommended_action(&ui->model);
        if (ui->model.selected_index < 0) ui->model.selected_index = 4;
    } else {
        refresh_disable_flag(ui);
        submit_status(ui);
    }
}

void enter_child_area(UiState *ui)
{
    bool from_error;
    if (!ui) {
        return;
    }
    from_error = ui->model.view == PTC_UI_ERROR;
    ui->model.header_language_focused = false;
    ui->model.view = PTC_UI_CHILD;
    if (!from_error) {
        refresh_status_on_navigation(ui);
    }
}

void submit_minutes(UiState *ui, PtcUiOperation operation, uint16_t minutes)
{
    PtcCompanionStatus status;
    const char *type;
    if (ui->model.disable_flag_present) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_IS_ENABLED_AND_LIMIT_MODIFICATION));
        return;
    }
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    if (operation == PTC_UI_OPERATION_SET_TODAY_LIMIT) {
        type = "set_today_limit";
        status = ptc_companion_transport_submit_set_today_limit(&ui->transport, ui->active_request_id, time(NULL), minutes);
    } else if (operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES) {
        type = "add_today_minutes";
        status = ptc_companion_transport_submit_add_today_minutes(&ui->transport, ui->active_request_id, time(NULL), minutes);
    } else {
        ui->waiting = false;
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UNSUPPORTED_QUOTA_OPERATION));
        return;
    }
    set_command_name(ui, type);
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, type, ptc_ui_text(PTC_UI_T_THE_SETTINGS_HAVE_BEEN_SUBMITTED_AND_ARE));
    } else {
        ui->waiting = false;
        set_message(ui, ptc_ui_text(PTC_UI_T_SETTING_SUBMISSION_FAILED), status);
    }
}

void submit_weekly(UiState *ui)
{
    PtcCompanionStatus status;
    if (ui->model.disable_flag_present) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_IS_ENABLED_AND_THE_WEEKLY));
        return;
    }
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_set_weekly_template(
        &ui->transport,
        ui->active_request_id,
        time(NULL),
        ui->model.draft_week);
    set_command_name(ui, "set_weekly_template");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, "set_weekly_template", ptc_ui_text(PTC_UI_T_SAVING_WEEKLY_PLAN));
    } else {
        ui->waiting = false;
        set_message(ui, ptc_ui_text(PTC_UI_T_WEEKLY_PLAN_SUBMISSION_FAILED), status);
    }
}

void submit_holiday_policy(UiState *ui)
{
    PtcCompanionStatus status;
    if (ui->model.disable_flag_present) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_NATIONAL_HOLIDAY_SETTINGS_ARE_TEMPORARI));
        return;
    }
    if (!ui->model.holiday_dirty) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_NATIONAL_HOLIDAY_SETTINGS_HAVE_NOT_BEEN_MODIFIED));
        return;
    }
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_set_holiday_policy(&ui->transport, ui->active_request_id, time(NULL),
        ui->model.draft_holiday_enabled, ui->model.draft_holiday_rule, ui->model.draft_makeup_workday_rule);
    set_command_name(ui, "set_holiday_policy");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, "set_holiday_policy", ptc_ui_text(PTC_UI_T_SAVING_NATIONAL_HOLIDAY_SETTINGS));
    } else {
        set_message(ui, ptc_ui_text(PTC_UI_T_NATIONAL_HOLIDAY_SETTING_SUBMISSION_FAILED), status);
    }
}

static PtcRuleMode parse_rule_mode(const char *mode)
{
    if (mode && strcmp(mode, "unlimited") == 0) {
        return PTC_RULE_MODE_UNLIMITED;
    }
    return PTC_RULE_MODE_LIMIT;
}

void edit_scheduled_minutes(UiState *ui)
{
    PtcScheduledOverride *draft;
    if (!ui) return;
    draft = &ui->model.draft_scheduled_override;
    if (draft->rule.mode != PTC_RULE_MODE_LIMIT) {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_IS_CURRENTLY_UNLIMITED_PRESS_X_TO_SWITCH));
        return;
    }
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_SCHEDULED_MINUTES,
        PTC_UI_OVERLAY_SCHEDULED, ptc_ui_text(PTC_UI_T_SET_THE_QUOTA_FOR_THE_SPECIFIED_DATE),
        ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY_TOTALING_1), 4, 1, 1440,
        draft->rule.minutes);
}

void edit_grant_minutes(UiState *ui)
{
    if (!ui) return;
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_GRANT_MINUTES,
        PTC_UI_OVERLAY_NONE, ptc_ui_text(PTC_UI_T_SET_CODE_DURATION),
        ptc_ui_text(PTC_UI_T_LEGAL_DENOMINATIONS_1_4_5_120_EVERY), 4, 1,
        ui->model.grant_max_minutes, ui->model.grant_minutes);
}

static PtcBedtimeOverrideMode parse_bedtime_override_mode(const char *mode)
{
    if (mode && strcmp(mode, "disabled") == 0) return PTC_BEDTIME_OVERRIDE_DISABLED;
    if (mode && strcmp(mode, "custom") == 0) return PTC_BEDTIME_OVERRIDE_CUSTOM;
    return PTC_BEDTIME_OVERRIDE_INHERIT;
}

static const char *rule_json_string(const cJSON *object, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) && item->valuestring ? item->valuestring : NULL;
}

static int rule_json_int(const cJSON *object, const char *name, int fallback)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? item->valueint : fallback;
}

void load_rule_drafts(UiState *ui)
{
    PtcRules rules;
    char text[RESULT_TEXT_SIZE];
    cJSON *root;
    const cJSON *week;
    const cJSON *version;
    const cJSON *override_present;
    const cJSON *override_mode;
    const cJSON *override_minutes;
    const cJSON *override_day;
    unsigned int index;
    ptc_rules_default(&rules);
    /* The model points into calendar_runtime, which is refreshed in place. */
    ui->render_refresh_pending = true;
    if (ptc_calendar_runtime_load(ui->client.storage, APP_ROOT, ui->model.day_index,
            &ui->calendar_runtime)) {
        ui->model.calendar = &ui->calendar_runtime.set;
        ui->model.calendar_builtin = ui->calendar_runtime.builtin;
        snprintf(ui->model.calendar_option_id, sizeof(ui->model.calendar_option_id), "%s",
            ui->calendar_runtime.option_id);
        snprintf(ui->model.calendar_region_name, sizeof(ui->model.calendar_region_name), "%s",
            ui->calendar_runtime.region_name);
    } else {
        memset(&ui->calendar_runtime, 0, sizeof(ui->calendar_runtime));
        ui->model.calendar = &ui->calendar_runtime.set;
        ui->model.calendar_builtin = false;
        ui->model.calendar_option_id[0] = '\0';
        ui->model.calendar_region_name[0] = '\0';
    }
    memcpy(ui->model.draft_week, rules.week, sizeof(rules.week));
    memcpy(ui->model.current_week, rules.week, sizeof(rules.week));
    ui->model.weekly_baseline_available = false;
    ui->model.today_override_present = false;
    ui->model.holiday_enabled = rules.holiday_enabled;
    ui->model.draft_holiday_enabled = rules.holiday_enabled;
    ui->model.holiday_rule = rules.holiday_rule;
    ui->model.draft_holiday_rule = rules.holiday_rule;
    ui->model.makeup_workday_rule = rules.makeup_workday_rule;
    ui->model.draft_makeup_workday_rule = rules.makeup_workday_rule;
    ui->model.scheduled_override = rules.scheduled_override;
    ui->model.draft_scheduled_override = rules.scheduled_override;
    ui->model.autonomy_policy = rules.autonomy_policy;
    ui->model.draft_autonomy_policy = rules.autonomy_policy;
    ui->model.dock_policy = rules.dock_policy;
    if (!ui->model.dock_dirty) ui->model.draft_dock_policy = rules.dock_policy;
    ui->model.bedtime_policy = rules.bedtime;
    ui->model.draft_bedtime_policy = rules.bedtime;
    ui->model.school_policy = rules.school;
    if (!ui->model.school_dirty) ui->model.draft_school_policy = rules.school;
    if (!ui->client.storage->vtable->read_text(ui->client.storage, RULES_PATH, text, sizeof(text))) {
        return;
    }
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return;
    }
    version = cJSON_GetObjectItemCaseSensitive(root, "version");
    if (!cJSON_IsNumber(version) || (version->valueint != 1 && version->valueint != 2)) {
        cJSON_Delete(root);
        return;
    }
    week = cJSON_GetObjectItemCaseSensitive(root, "week");
    if (cJSON_IsArray(week) && cJSON_GetArraySize(week) == 7) {
        bool valid = true;
        for (index = 0; index < 7; ++index) {
            const cJSON *day = cJSON_GetArrayItem(week, (int)index);
            const char *mode = rule_json_string(day, "mode");
            const cJSON *minutes = cJSON_GetObjectItemCaseSensitive(day, "minutes");
            valid = valid && mode && (strcmp(mode, "limit") == 0 || strcmp(mode, "unlimited") == 0) &&
                cJSON_IsNumber(minutes) && minutes->valuedouble >= 0 && minutes->valuedouble <= 1440 &&
                minutes->valuedouble == minutes->valueint;
            rules.week[index].mode = parse_rule_mode(mode);
            rules.week[index].minutes = ptc_ui_clamp_persisted_rule_minutes(rule_json_int(day, "minutes", rules.week[index].minutes));
        }
        ui->model.weekly_baseline_available = valid;
    }
    override_present = cJSON_GetObjectItemCaseSensitive(root, "today_override_present");
    override_day = cJSON_GetObjectItemCaseSensitive(root, "today_override_day_index");
    override_mode = cJSON_GetObjectItemCaseSensitive(root, "today_override_mode");
    override_minutes = cJSON_GetObjectItemCaseSensitive(root, "today_override_minutes");
    if (cJSON_IsTrue(override_present) && cJSON_IsNumber(override_day) &&
        override_day->valueint == (int)ui->model.day_index) {
        ui->model.today_override_present = true;
        ui->model.today_override_rule.mode = parse_rule_mode(cJSON_GetStringValue(override_mode));
        ui->model.today_override_rule.minutes = ptc_ui_clamp_persisted_rule_minutes(
            cJSON_IsNumber(override_minutes) ? override_minutes->valueint : 60);
    }
    rules.holiday_enabled = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "holiday_enabled"));
    rules.holiday_rule.mode = parse_rule_mode(rule_json_string(root, "holiday_mode"));
    rules.holiday_rule.minutes = ptc_ui_clamp_persisted_rule_minutes(rule_json_int(root, "holiday_minutes", rules.holiday_rule.minutes));
    rules.makeup_workday_rule.mode = parse_rule_mode(rule_json_string(root, "makeup_workday_mode"));
    rules.makeup_workday_rule.minutes = ptc_ui_clamp_persisted_rule_minutes(
        rule_json_int(root, "makeup_workday_minutes", rules.makeup_workday_rule.minutes));
    rules.scheduled_override.enabled = cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(root, "scheduled_override_enabled"));
    rules.scheduled_override.start_day_index = (uint16_t)rule_json_int(
        root, "scheduled_override_start_day_index", 0);
    rules.scheduled_override.end_day_index = (uint16_t)rule_json_int(
        root, "scheduled_override_end_day_index", 0);
    rules.scheduled_override.rule.mode = parse_rule_mode(
        rule_json_string(root, "scheduled_override_mode"));
    rules.scheduled_override.rule.minutes = ptc_ui_clamp_persisted_rule_minutes(rule_json_int(
        root, "scheduled_override_minutes", rules.scheduled_override.rule.minutes));
    if (!ptc_scheduled_override_is_valid(&rules.scheduled_override)) {
        rules.scheduled_override.enabled = false;
    }
    rules.dock_policy.force_docked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "force_docked"));
    rules.dock_policy.undocked_limit_enabled = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "undocked_limit_enabled"));
    int dock_minutes = rule_json_int(root, "undocked_daily_minutes", 30);
    rules.dock_policy.undocked_daily_minutes = (uint16_t)(dock_minutes >= 0 && dock_minutes <= 1440 ? dock_minutes : 30);
    rules.autonomy_policy.daily_buffer_minutes = (uint16_t)rule_json_int(
        root, "daily_buffer_minutes", 0);
    if (!ptc_autonomy_policy_is_valid(&rules.autonomy_policy)) {
        rules.autonomy_policy.daily_buffer_minutes = 0;
    }
    if (version->valueint >= 2) {
        const cJSON *bedtime_week = cJSON_GetObjectItemCaseSensitive(root, "bedtime_week");
        const cJSON *item;
        rules.bedtime.enabled = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "bedtime_enabled"));
        if (cJSON_IsArray(bedtime_week) && cJSON_GetArraySize(bedtime_week) == 7) {
            for (index = 0; index < 7; ++index) {
                const cJSON *day = cJSON_GetArrayItem(bedtime_week, (int)index);
                rules.bedtime.week[index].enabled = cJSON_IsTrue(
                    cJSON_GetObjectItemCaseSensitive(day, "enabled"));
                rules.bedtime.week[index].start_minute = (uint16_t)rule_json_int(
                    day, "start_minute", rules.bedtime.week[index].start_minute);
                rules.bedtime.week[index].end_minute = (uint16_t)rule_json_int(
                    day, "end_minute", rules.bedtime.week[index].end_minute);
            }
        }
        rules.bedtime.calendar_enabled = cJSON_IsTrue(
            cJSON_GetObjectItemCaseSensitive(root, "bedtime_calendar_enabled"));
        rules.bedtime.holiday_rule.mode = parse_bedtime_override_mode(
            rule_json_string(root, "bedtime_holiday_mode"));
        /* Optional legacy fields retain storage defaults, so a weekly save
         * cannot silently disable another section's stored window. */
        item = cJSON_GetObjectItemCaseSensitive(root, "bedtime_holiday_enabled");
        if (cJSON_IsBool(item)) rules.bedtime.holiday_rule.window.enabled = cJSON_IsTrue(item);
        rules.bedtime.holiday_rule.window.start_minute = (uint16_t)rule_json_int(
            root, "bedtime_holiday_start_minute", rules.bedtime.holiday_rule.window.start_minute);
        rules.bedtime.holiday_rule.window.end_minute = (uint16_t)rule_json_int(
            root, "bedtime_holiday_end_minute", rules.bedtime.holiday_rule.window.end_minute);
        rules.bedtime.makeup_workday_rule.mode = parse_bedtime_override_mode(
            rule_json_string(root, "bedtime_makeup_mode"));
        item = cJSON_GetObjectItemCaseSensitive(root, "bedtime_makeup_enabled");
        if (cJSON_IsBool(item)) rules.bedtime.makeup_workday_rule.window.enabled = cJSON_IsTrue(item);
        rules.bedtime.makeup_workday_rule.window.start_minute = (uint16_t)rule_json_int(
            root, "bedtime_makeup_start_minute", rules.bedtime.makeup_workday_rule.window.start_minute);
        rules.bedtime.makeup_workday_rule.window.end_minute = (uint16_t)rule_json_int(
            root, "bedtime_makeup_end_minute", rules.bedtime.makeup_workday_rule.window.end_minute);
        rules.bedtime.scheduled_override.present = cJSON_IsTrue(
            cJSON_GetObjectItemCaseSensitive(root, "bedtime_scheduled_present"));
        rules.bedtime.scheduled_override.start_day_index = (uint16_t)rule_json_int(
            root, "bedtime_scheduled_start_day_index", rules.bedtime.scheduled_override.start_day_index);
        rules.bedtime.scheduled_override.end_day_index = (uint16_t)rule_json_int(
            root, "bedtime_scheduled_end_day_index", rules.bedtime.scheduled_override.end_day_index);
        rules.bedtime.scheduled_override.rule.mode = parse_bedtime_override_mode(
            rule_json_string(root, "bedtime_scheduled_mode"));
        rules.bedtime.scheduled_override.rule.window.enabled = cJSON_IsTrue(
            cJSON_GetObjectItemCaseSensitive(root, "bedtime_scheduled_enabled"));
        rules.bedtime.scheduled_override.rule.window.start_minute = (uint16_t)rule_json_int(
            root, "bedtime_scheduled_start_minute", rules.bedtime.scheduled_override.rule.window.start_minute);
        rules.bedtime.scheduled_override.rule.window.end_minute = (uint16_t)rule_json_int(
            root, "bedtime_scheduled_end_minute", rules.bedtime.scheduled_override.rule.window.end_minute);
        rules.bedtime.confirmation_version = (uint16_t)rule_json_int(
            root, "bedtime_confirmation_version", rules.bedtime.confirmation_version);
        item = cJSON_GetObjectItemCaseSensitive(root, "bedtime_official_setting_confirmed_at");
        if (cJSON_IsNumber(item)) rules.bedtime.official_setting_confirmed_at = (int64_t)item->valuedouble;
        item = cJSON_GetObjectItemCaseSensitive(root, "bedtime_confirmed_environment");
        if (cJSON_IsString(item) && item->valuestring) {
            snprintf(rules.bedtime.confirmed_environment, sizeof(rules.bedtime.confirmed_environment),
                "%s", item->valuestring);
        }
        rules.bedtime.unverified_overlay_risk_accepted = cJSON_IsTrue(
            cJSON_GetObjectItemCaseSensitive(root, "bedtime_overlay_risk_accepted"));
        if (!ptc_bedtime_policy_is_valid(&rules.bedtime)) {
            PtcRules defaults;
            ptc_rules_default(&defaults);
            rules.bedtime = defaults.bedtime;
        }
    }
    memcpy(ui->model.draft_week, rules.week, sizeof(rules.week));
    memcpy(ui->model.current_week, rules.week, sizeof(rules.week));
    ui->model.weekly_dirty = false;
    ui->model.holiday_enabled = rules.holiday_enabled;
    ui->model.draft_holiday_enabled = rules.holiday_enabled;
    ui->model.holiday_rule = rules.holiday_rule;
    ui->model.draft_holiday_rule = rules.holiday_rule;
    ui->model.makeup_workday_rule = rules.makeup_workday_rule;
    ui->model.draft_makeup_workday_rule = rules.makeup_workday_rule;
    ui->model.scheduled_override = rules.scheduled_override;
    ui->model.draft_scheduled_override = rules.scheduled_override;
    ui->model.autonomy_policy = rules.autonomy_policy;
    ui->model.draft_autonomy_policy = rules.autonomy_policy;
    ui->model.dock_policy = rules.dock_policy;
    if (!ui->model.dock_dirty) ui->model.draft_dock_policy = rules.dock_policy;
    ui->model.bedtime_policy = rules.bedtime;
    ui->model.draft_bedtime_policy = rules.bedtime;
    const cJSON *school = cJSON_GetObjectItemCaseSensitive(root, "school");
    if (school) (void)ptc_school_policy_decode(school, &rules.school);
    ui->model.school_policy = rules.school;
    if (!ui->model.school_dirty) ui->model.draft_school_policy = rules.school;
    ui->model.holiday_dirty = false;
    cJSON_Delete(root);
}
