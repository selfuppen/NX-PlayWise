#include "nro_app_internal.h"

bool load_redemption_history(UiState *ui)
{
    char *text;
    bool ok;
    if (!ui || !ui->client.storage) return false;
    if (!ui->client.storage->vtable->exists(ui->client.storage, REDEMPTION_HISTORY_PATH)) {
        return ptc_ui_apply_redemption_history_text(&ui->model, "");
    }
    text = (char *)malloc(PTC_REDEMPTION_HISTORY_FILE_SIZE);
    if (!text || !ui->client.storage->vtable->read_text(
            ui->client.storage, REDEMPTION_HISTORY_PATH, text, PTC_REDEMPTION_HISTORY_FILE_SIZE)) {
        free(text);
        ui->model.redemption_history_available = false;
        ui->model.redemption_history_count = 0;
        ui->model.redemption_history_page = 0;
        return false;
    }
    ok = ptc_ui_apply_redemption_history_text(&ui->model, text);
    free(text);
    return ok;
}
void open_redemption_history(UiState *ui)
{
    (void)load_redemption_history(ui);
    ui->model.overlay = PTC_UI_OVERLAY_REDEMPTION_HISTORY;
    ui->model.redemption_detail_open = false;
    ui->model.redemption_detail_record_index = -1;
    ui->model.redemption_focus_zone = ptc_ui_redemption_visible_count(&ui->model) > 0 ? 0 : 1;
    ui->model.redemption_focus_index = 0;
    ui->model.confirm_hold_required = false;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_USAGE_RECORD));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
             "%s", ptc_ui_text(PTC_UI_T_ONLY_DISPLAYS_THE_LAST_100_SUCCESSFULLY_REDEEMED));
}
void request_clear_redemption_history(UiState *ui)
{
    if (!ui) return;
    if (ui->model.redemption_history_available && ui->model.redemption_history_count == 0) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_GRANT_CODE_USAGE));
        return;
    }
    open_danger_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_REDEMPTION_HISTORY,
        ptc_ui_text(PTC_UI_T_CLEAR_ALL_GRANT_CODE_USAGE_RECORDS),
        ptc_ui_text(PTC_UI_T_THIS_OPERATION_IS_IRREVERSIBLE_BUT_IT_WILL));
}
static bool load_activity_history(UiState *ui)
{
    char *text;
    bool ok;
    if (!ui || !ui->client.storage) return false;
    if (!ui->client.storage->vtable->exists(ui->client.storage, ACTIVITY_HISTORY_PATH)) {
        return ptc_ui_apply_activity_history_text(&ui->model, "");
    }
    text = (char *)malloc(PTC_ACTIVITY_HISTORY_FILE_SIZE);
    if (!text || !ui->client.storage->vtable->read_text(
            ui->client.storage, ACTIVITY_HISTORY_PATH, text, PTC_ACTIVITY_HISTORY_FILE_SIZE)) {
        free(text);
        ui->model.activity_history_available = false;
        ui->model.activity_history_count = 0;
        ui->model.activity_history_page = 0;
        return false;
    }
    ok = ptc_ui_apply_activity_history_text(&ui->model, text);
    free(text);
    return ok;
}
static char *read_optional_history_file(PtcStorage *storage, const char *path, size_t max_size)
{
    char *text;
    if (!storage || !storage->vtable || !storage->vtable->exists(storage, path)) return NULL;
    text = (char *)malloc(max_size);
    if (!text) return NULL;
    if (!storage->vtable->read_text(storage, path, text, max_size)) {
        free(text);
        return NULL;
    }
    return text;
}
static bool load_usage_history(UiState *ui)
{
    char *summary_archive = NULL;
    char *summary_current = NULL;
    char *timeline_archive = NULL;
    char *timeline_current = NULL;
    uint16_t today;
    bool ok;
    if (!ui || !ui->client.storage) return false;
    today = ui->model.day_index;
    if (today == 0) {
        int64_t now_s = (int64_t)time(NULL);
        if (now_s >= PTC_DAY_INDEX_EPOCH_UNIX) today = ptc_day_index_from_unix(now_s);
    }
    summary_archive = read_optional_history_file(ui->client.storage, DAILY_SUMMARY_HISTORY_PATH, PTC_DAILY_SUMMARY_FILE_SIZE);
    summary_current = read_optional_history_file(ui->client.storage, DAILY_SUMMARY_CURRENT_PATH, 2u * PTC_DAILY_SUMMARY_LINE_SIZE + 1u);
    timeline_archive = read_optional_history_file(ui->client.storage, DAILY_TIMELINE_HISTORY_PATH, PTC_USAGE_TIMELINE_FILE_SIZE);
    timeline_current = read_optional_history_file(ui->client.storage, DAILY_TIMELINE_CURRENT_PATH, PTC_USAGE_TIMELINE_CURRENT_FILE_SIZE);
    ok = ptc_ui_apply_usage_history_text(&ui->model, today,
        summary_archive, summary_current, timeline_archive, timeline_current);
    free(summary_archive);
    free(summary_current);
    free(timeline_archive);
    free(timeline_current);
    return ok;
}
void open_activity_history(UiState *ui)
{
    (void)load_usage_history(ui);
    (void)load_activity_history(ui);
    ui->model.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
    ui->model.activity_overlay_tab = 0;
    ui->model.activity_focus_zone = PTC_UI_ACTIVITY_FOCUS_MAIN;
    ui->model.activity_focus_index = 0;
    ui->model.usage_history_range = 0;
    ui->model.usage_history_selected_offset = 0;
    ui->model.usage_timeline_selected_slot = ptc_ui_usage_timeline_default_slot(&ui->model);
    ui->model.activity_detail_open = false;
    ui->model.activity_detail_record_index = -1;
    ui->model.confirm_hold_required = false;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITY_RECORD));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body),
        "%s", ptc_ui_text(PTC_UI_T_RETAINS_UP_TO_200_RULES_GRANT_AUTONOMOUS));
}
void request_clear_activity_history(UiState *ui)
{
    if (!ui) return;
    if (ui->model.activity_history_available && ui->model.activity_history_count == 0) {
        snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_THERE_ARE_CURRENTLY_NO_FAMILY_ACTIVITY_RECORDS));
        return;
    }
    ui->auth_retry_action = AUTH_RETRY_CLEAR_ACTIVITY_HISTORY;
    if (!verify_sensitive_pin(ui, ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THIS_APPLICATION_PIN_AGAIN_BEFORE_2))) return;
    open_danger_confirm_overlay(ui, PTC_UI_OPERATION_CLEAR_ACTIVITY_HISTORY,
        ptc_ui_text(PTC_UI_T_CLEAR_ALL_FAMILY_ACTIVITY_RECORDS),
        ptc_ui_text(PTC_UI_T_THIS_OPERATION_IS_IRREVERSIBLE_THE_GRANT_CODE));
}
