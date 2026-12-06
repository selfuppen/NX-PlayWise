#include "nro_app_internal.h"
#include <limits.h>

static void load_calendar_view_year(UiState *ui)
{
    PtcCalendarIndex *active = NULL;
    PtcCalendarRuntime *runtime = NULL;
    uint16_t jan1;
    size_t i;
    ui->render_refresh_pending = true;
    ui->model.holiday_calendar_data = NULL;
    ui->model.holiday_calendar_page = 0;
    ui->model.holiday_calendar_year = 0;
    ui->model.holiday_calendar_has_previous_year = false;
    ui->model.holiday_calendar_has_next_year = false;
    if (ui->calendar_view_year_index < 0 ||
        ui->calendar_view_year_index >= ui->calendar_view_year_count) return;
    ui->model.holiday_calendar_year = ui->calendar_view_years[ui->calendar_view_year_index];
    ui->model.holiday_calendar_has_previous_year = ui->calendar_view_year_index > 0;
    ui->model.holiday_calendar_has_next_year =
        ui->calendar_view_year_index + 1 < ui->calendar_view_year_count;
    if (ui->model.calendar_builtin) {
        if (ui->calendar_view_data && ptc_calendar_published_load(ui->client.storage, APP_ROOT,
                ui->model.holiday_calendar_year, ui->calendar_view_data))
            ui->model.holiday_calendar_data = ui->calendar_view_data;
        return;
    }
    active = malloc(sizeof(*active));
    runtime = malloc(sizeof(*runtime));
    if (!active || !runtime || !ui->calendar_view_data ||
        !ptc_calendar_index_load(ui->client.storage, APP_ROOT, true, active, NULL) ||
        !ptc_calendar_selection_validate(ui->client.storage, APP_ROOT, active) ||
        !ptc_day_index_from_date(ui->model.holiday_calendar_year, 1, 1, &jan1) ||
        !ptc_calendar_runtime_from_selection(ui->client.storage, APP_ROOT, active,
            jan1, runtime)) goto done;
    for (i = 0; i < runtime->set.count; ++i) {
        if (runtime->set.years[i]->year != ui->model.holiday_calendar_year) continue;
        *ui->calendar_view_data = *runtime->set.years[i];
        ui->model.holiday_calendar_data = ui->calendar_view_data;
        break;
    }
done:
    free(runtime);
    free(active);
}

void calendar_manager_update_schedule(UiState *ui)
{
    PtcCalendarIndex *active = NULL;
    const PtcHolidayCalendarInfo *info = ptc_holiday_calendar_info();
    uint16_t current_year = info->first_year;
    uint8_t month, day;
    size_t i;
    if (!ui) return;
    (void)ptc_date_from_day_index(ui->model.day_index, &current_year, &month, &day);
    ui->calendar_view_year_count = 0;
    ui->calendar_view_year_index = 0;
    if (!ui->calendar_view_data) ui->calendar_view_data = malloc(sizeof(*ui->calendar_view_data));
    if (ui->model.calendar_builtin) {
        for (uint16_t year = info->first_year; year <= info->last_year; ++year)
            ui->calendar_view_years[ui->calendar_view_year_count++] = year;
        if (ui->calendar_view_data) {
            for (uint16_t year = (uint16_t)(info->last_year + 1u);
                    year <= PTC_CALENDAR_PUBLISHED_MAX_YEAR; ++year) {
                if (ptc_calendar_published_load(ui->client.storage, APP_ROOT, year, ui->calendar_view_data))
                    ui->calendar_view_years[ui->calendar_view_year_count++] = year;
            }
        }
    } else {
        int nearest_year_distance = INT_MAX;
        active = malloc(sizeof(*active));
        if (!active || !ptc_calendar_index_load(ui->client.storage, APP_ROOT, true, active, NULL) ||
            !ptc_calendar_selection_validate(ui->client.storage, APP_ROOT, active)) goto done;
        for (i = 0; i < active->count; ++i)
            ui->calendar_view_years[ui->calendar_view_year_count++] = active->entries[i].year;
        for (i = 1; i < (size_t)ui->calendar_view_year_count; ++i) {
            uint16_t value = ui->calendar_view_years[i];
            size_t j = i;
            while (j > 0 && ui->calendar_view_years[j - 1] > value) {
                ui->calendar_view_years[j] = ui->calendar_view_years[j - 1];
                --j;
            }
            ui->calendar_view_years[j] = value;
        }
        for (i = 0; i < (size_t)ui->calendar_view_year_count; ++i) {
            int distance = abs((int)ui->calendar_view_years[i] - current_year);
            if (distance <= nearest_year_distance) {
                ui->calendar_view_year_index = (int)i;
                nearest_year_distance = distance;
            }
        }
    }
done:
    free(active);
    {
        int best_distance = INT_MAX, best_year_index = ui->calendar_view_year_index;
        for (i = 0; i < (size_t)ui->calendar_view_year_count; ++i) {
            int distance;
            ui->calendar_view_year_index = (int)i;
            load_calendar_view_year(ui);
            (void)ptc_ui_holiday_calendar_nearest_page(&ui->model, &distance);
            if (distance <= best_distance && distance != INT_MAX) {
                best_distance = distance;
                best_year_index = (int)i;
            }
        }
        ui->calendar_view_year_index = best_year_index;
    }
    load_calendar_view_year(ui);
    ui->model.holiday_calendar_page = ptc_ui_holiday_calendar_nearest_page(&ui->model, NULL);
}

void open_holiday_calendar_view(UiState *ui)
{
    if (!ui) return;
    calendar_manager_update_schedule(ui);
    ui->model.calendar_manager_tab = 0;
    ui->model.overlay = PTC_UI_OVERLAY_HOLIDAY_CALENDAR;
    ui->model.overlay_selection = 2;
    {
        const char *title = ui->model.calendar_region_name[0] ? ui->model.calendar_region_name :
            (ui->model.calendar_builtin ? ptc_ui_text(PTC_UI_T_CALENDAR_BUILTIN_CHINA) :
             ptc_ui_text(PTC_UI_T_CALENDAR_INVALID_FILE));
        size_t bytes = strlen(title);
        if (bytes >= sizeof(ui->model.overlay_title)) {
            bytes = sizeof(ui->model.overlay_title) - 1u;
            while (bytes > 0 && ((unsigned char)title[bytes] & 0xc0u) == 0x80u)
                --bytes;
        }
        memcpy(ui->model.overlay_title, title, bytes);
        ui->model.overlay_title[bytes] = '\0';
    }
}

void holiday_calendar_view_year_step(UiState *ui, int direction)
{
    int next;
    if (!ui || (direction != -1 && direction != 1)) return;
    next = ui->calendar_view_year_index + direction;
    if (next < 0 || next >= ui->calendar_view_year_count) return;
    ptc_audio_play(PTC_SE_STEP);
    ui->calendar_view_year_index = next;
    load_calendar_view_year(ui);
    ui->model.holiday_calendar_page = 0;
}

void holiday_calendar_view_step(UiState *ui, int direction)
{
    if (!ui || (direction != -1 && direction != 1)) return;
    int next = ui->model.holiday_calendar_page + direction;
    if (next >= 0 && next < ptc_ui_calendar_pages(&ui->model))
        ui->model.holiday_calendar_page = next;
}

static void calendar_preview(UiState *ui)
{
    PtcUiModel *model = &ui->model;
    PtcUiCalendarRow *row;
    PtcImportedCalendarYear *imported = NULL;
    PtcCalendarIndex *catalog = NULL, *selected = NULL;
    PtcCalendarRuntime *runtime = NULL;
    char *text = NULL, path[320];
    uint16_t year;
    uint8_t month, day;
    size_t i;
    model->calendar_preview_count = 0;
    model->calendar_region_preview = (PtcUiCalendarPreview){0};
    model->calendar_pending_file[0] = '\0';
    model->calendar_pending_sha256[0] = '\0';
    model->calendar_pending_option_id[0] = '\0';
    model->calendar_pending_catalog_sha256[0] = '\0';
    if (model->calendar_manager_selected < 0 ||
        model->calendar_manager_selected >= model->calendar_manager_count) return;
    row = &model->calendar_manager_rows[model->calendar_manager_selected];
    catalog = malloc(sizeof(*catalog));
    selected = malloc(sizeof(*selected));
    imported = malloc(sizeof(*imported));
    runtime = malloc(sizeof(*runtime));
    text = malloc(PTC_CALENDAR_IMPORT_MAX_BYTES + 1u);
    if (!catalog || !selected || !imported || !runtime || !text ||
        !ptc_calendar_index_load(ui->client.storage, APP_ROOT, false, catalog,
            model->calendar_pending_catalog_sha256)) goto done;
    if (model->calendar_manager_tab == 2) {
        if (!ptc_calendar_file_name_valid(row->id) ||
            snprintf(path, sizeof(path), "%s/calendar-import/%s", APP_ROOT, row->id) >= (int)sizeof(path) ||
            !ui->client.storage->vtable->read_text(ui->client.storage, path, text,
                PTC_CALENDAR_IMPORT_MAX_BYTES + 1u) ||
            !ptc_holiday_calendar_parse_import(text, strlen(text), imported)) {
            snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
                "%s", ptc_ui_text(PTC_UI_T_CALENDAR_INVALID_FILE));
            goto done;
        }
        ptc_calendar_sha256_hex(text, strlen(text), model->calendar_pending_sha256);
        snprintf(model->calendar_pending_file, sizeof(model->calendar_pending_file), "%s", row->id);
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            "%s (%s) - %u", imported->region_name, imported->region_id, imported->year);
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            ptc_ui_text(PTC_UI_T_CALENDAR_DATES_SUMMARY),
            imported->holiday_day_count, imported->workday_count);
        for (i = 0; i < imported->group_count && i < 6u; ++i) {
            const PtcCalendarHolidayGroup *group = &imported->groups[i];
            uint16_t ey;
            uint8_t sm, sd, em, ed;
            if (!ptc_date_from_day_index(group->first_day_index, &ey, &sm, &sd) ||
                !ptc_date_from_day_index(group->last_day_index, &ey, &em, &ed)) continue;
            snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
                "%s  %02u-%02u - %02u-%02u", group->name, sm, sd, em, ed);
        }
        if (imported->group_count > 6u)
            snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
                "+%u", (unsigned int)(imported->group_count - 6u));
        {
            uint16_t first = 0;
            unsigned int shown = 0;
            if (ptc_day_index_from_date(imported->year, 1, 1, &first)) {
                for (uint16_t offset = 0; offset < 366 && shown < 2u &&
                    model->calendar_preview_count < 12; ++offset) {
                    uint16_t y;
                    uint8_t m, d;
                    if (imported->days[offset] != PTC_CALENDAR_DAY_MAKEUP_WORKDAY ||
                        !ptc_date_from_day_index((uint16_t)(first + offset), &y, &m, &d)) continue;
                    snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
                        "%s  %04u-%02u-%02u", ptc_ui_text(PTC_UI_T_MAKEUP_WORKDAY), y, m, d);
                    ++shown;
                }
            }
        }
        goto done;
    }
    if (!ptc_calendar_build_selection(catalog, row->id, selected) ||
        !ptc_calendar_selection_validate(ui->client.storage, APP_ROOT, selected)) {
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            "%s", ptc_ui_text(PTC_UI_T_CALENDAR_INVALID_FILE));
        goto done;
    }
    snprintf(model->calendar_pending_option_id, sizeof(model->calendar_pending_option_id), "%s", row->id);
    snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
        ptc_ui_text(PTC_UI_T_CALENDAR_YEAR_SUMMARY), row->title, row->detail);
    if (!ptc_date_from_day_index(model->day_index, &year, &month, &day) ||
        !ptc_calendar_runtime_from_selection(ui->client.storage, APP_ROOT, selected,
            model->day_index, runtime)) goto done;
    {
        PtcRules rules;
        PtcDayRule today;
        PtcBedtimeEvaluation bedtime;
        char quota[48];
        time_t raw_now = time(NULL);
        struct tm *local_now = localtime(&raw_now);
        uint16_t minute_of_day = local_now ? (uint16_t)(local_now->tm_hour * 60 + local_now->tm_min) : 0;
        ptc_rules_default(&rules);
        memcpy(rules.week, model->current_week, sizeof(rules.week));
        rules.today_override.present = model->today_override_present;
        rules.today_override.day_index = model->day_index;
        rules.today_override.rule = model->today_override_rule;
        rules.scheduled_override = model->scheduled_override;
        rules.holiday_enabled = model->holiday_enabled;
        rules.holiday_rule = model->holiday_rule;
        rules.makeup_workday_rule = model->makeup_workday_rule;
        rules.bedtime = model->bedtime_policy;
        rules.calendar = &runtime->set;
        today = ptc_rules_today_rule(&rules, model->day_index,
            ptc_weekday_from_day_index(model->day_index));
        bedtime = ptc_bedtime_evaluate(&rules, model->day_index,
            ptc_weekday_from_day_index(model->day_index), minute_of_day);
        model->calendar_region_preview.available = true;
        model->calendar_region_preview.quota = today;
        model->calendar_region_preview.bedtime_active = bedtime.active;
        if (today.mode == PTC_RULE_MODE_UNLIMITED)
            snprintf(quota, sizeof(quota), "%s", ptc_ui_text(PTC_UI_T_BASIS_UNLIMITED));
        else snprintf(quota, sizeof(quota), ptc_ui_text(PTC_UI_T_U_MIN), today.minutes);
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            ptc_ui_text(PTC_UI_T_CALENDAR_TODAY_QUOTA), quota);
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            ptc_ui_text(PTC_UI_T_CALENDAR_TODAY_BEDTIME),
            bedtime.active ? ptc_ui_text(PTC_UI_T_CALENDAR_BEDTIME_ACTIVE) :
            ptc_ui_text(PTC_UI_T_CALENDAR_BEDTIME_INACTIVE));
    }
    for (i = 0; i < 7u && model->calendar_preview_count < 11; ++i) {
        uint16_t date = (uint16_t)(model->day_index + i), y;
        uint8_t m, d;
        bool covered = false;
        PtcCalendarDayType kind = ptc_holiday_calendar_classify_in(
            &runtime->set, date, &covered);
        const char *label = !covered ? ptc_ui_text(PTC_UI_T_CALENDAR_UNCOVERED) :
            kind == PTC_CALENDAR_DAY_STATUTORY_HOLIDAY ? ptc_ui_text(PTC_UI_T_STATUTORY_HOLIDAY) :
            kind == PTC_CALENDAR_DAY_MAKEUP_WORKDAY ? ptc_ui_text(PTC_UI_T_MAKEUP_WORKDAY) :
            ptc_ui_text(PTC_UI_T_WEEKLY_PLAN);
        if (i > UINT16_MAX - (unsigned int)model->day_index ||
            !ptc_date_from_day_index(date, &y, &m, &d)) break;
        model->calendar_region_preview.days[model->calendar_region_preview.day_count++] =
            (PtcUiCalendarPreviewDay){date, kind, covered};
        snprintf(model->calendar_preview_lines[model->calendar_preview_count++], 144,
            "%04u-%02u-%02u  %s", y, m, d, label);
    }
done:
    free(text);
    free(runtime);
    free(imported);
    free(selected);
    free(catalog);
}

void calendar_manager_refresh(UiState *ui)
{
    PtcUiModel *model = &ui->model;
    if (model->calendar_manager_tab == 0) return;
    PtcCalendarIndex *catalog = malloc(sizeof(*catalog));
    PtcCalendarIndex *active = malloc(sizeof(*active));
    size_t i, count = 0;
    char names[95][128];
    char directory[320];
    bool loaded = false;
    model->calendar_manager_count = 0;
    if (!catalog || !active ||
        !ptc_calendar_index_load(ui->client.storage, APP_ROOT, false, catalog, NULL) ||
        !ptc_calendar_index_load(ui->client.storage, APP_ROOT, true, active, NULL)) goto done;
    loaded = true;
    if (model->calendar_manager_tab == 2) {
        snprintf(directory, sizeof(directory), "%s/calendar-import", APP_ROOT);
        if (ui->client.storage->vtable->exists(ui->client.storage, directory) &&
            ui->client.storage->vtable->list_json(ui->client.storage, directory, names, 95, &count)) {
            for (i = 0; i < count && model->calendar_manager_count < 96; ++i) {
                PtcUiCalendarRow *row;
                if (!ptc_calendar_file_name_valid(names[i])) continue;
                row = &model->calendar_manager_rows[model->calendar_manager_count++];
                row->status = PTC_UI_CALENDAR_ROW_IMPORTED;
                snprintf(row->id, sizeof(row->id), "%.80s", names[i]);
                snprintf(row->title, sizeof(row->title), "%.95s", names[i]);
                snprintf(row->detail, sizeof(row->detail), "%s",
                    ptc_ui_text(PTC_UI_T_CALENDAR_USER_IMPORT));
            }
        }
    } else {
        PtcUiCalendarRow *row = &model->calendar_manager_rows[model->calendar_manager_count++];
        snprintf(row->id, sizeof(row->id), "builtin-cn");
        snprintf(row->title, sizeof(row->title), "%s", ptc_ui_text(PTC_UI_T_CALENDAR_BUILTIN_CHINA));
        row->status = strcmp(active->option_id, row->id) == 0 ?
            PTC_UI_CALENDAR_ROW_ACTIVE : PTC_UI_CALENDAR_ROW_BUILTIN;
        const PtcHolidayCalendarInfo *info = ptc_holiday_calendar_info();
        PtcImportedCalendarYear *published = malloc(sizeof(*published));
        int used = 0;
        for (uint16_t year = info->first_year; year <= PTC_CALENDAR_PUBLISHED_MAX_YEAR; ++year) {
            if (year > info->last_year && (!published ||
                    !ptc_calendar_published_load(ui->client.storage, APP_ROOT, year, published)))
                continue;
            used += snprintf(row->detail + used, sizeof(row->detail) - (size_t)used,
                "%s%u", used ? ", " : "", year);
            if ((size_t)used >= sizeof(row->detail)) break;
        }
        free(published);
        for (i = 0; i < catalog->count && model->calendar_manager_count < 96; ++i) {
            const PtcCalendarIndexEntry *entry = &catalog->entries[i];
            PtcUiCalendarRow *candidate;
            size_t j;
            for (j = 1; j < (size_t)model->calendar_manager_count; ++j)
                if (strcmp(model->calendar_manager_rows[j].id, entry->region_id) == 0) break;
            if (j < (size_t)model->calendar_manager_count) continue;
            candidate = &model->calendar_manager_rows[model->calendar_manager_count++];
            snprintf(candidate->id, sizeof(candidate->id), "%s", entry->region_id);
            snprintf(candidate->title, sizeof(candidate->title), "%s (%s)", entry->region_name,
                entry->region_id);
            {
                uint16_t years[PTC_CALENDAR_MAX_INDEX_ENTRIES];
                size_t matched = 0, total = 0;
                bool applied = strcmp(active->option_id, entry->region_id) == 0;
                for (size_t k = 0; k < catalog->count; ++k) {
                    const PtcCalendarIndexEntry *version = &catalog->entries[k];
                    if (strcmp(version->region_id, entry->region_id) != 0) continue;
                    size_t year_index = total++;
                    while (year_index > 0 && years[year_index - 1] > version->year) {
                        years[year_index] = years[year_index - 1];
                        --year_index;
                    }
                    years[year_index] = version->year;
                    for (size_t a = 0; applied && a < active->count; ++a)
                        if (active->entries[a].year == version->year &&
                            strcmp(active->entries[a].sha256, version->sha256) == 0)
                            ++matched;
                }
                candidate->status = !applied ? PTC_UI_CALENDAR_ROW_IMPORTED :
                    matched == total && matched == active->count ?
                    PTC_UI_CALENDAR_ROW_ACTIVE : PTC_UI_CALENDAR_ROW_PENDING;
                size_t used = 0;
                for (size_t k = 0; k < total; ++k) {
                    int n = snprintf(candidate->detail + used, sizeof(candidate->detail) - used,
                        "%s%u", used ? ", " : "", years[k]);
                    if (n < 0 || (size_t)n >= sizeof(candidate->detail) - used) break;
                    used += (size_t)n;
                }
            }
        }
    }
done:
    free(active);
    free(catalog);
    int index = model->calendar_manager_selected;
    if (index >= model->calendar_manager_count) index = model->calendar_manager_count - 1;
    if (!ptc_ui_calendar_select_index(model, index < 0 ? 0 : index)) {
        model->calendar_manager_selected = -1;
        model->calendar_manager_page = 0;
        if (model->calendar_sources_focus >= PTC_UI_CALENDAR_FOCUS_FILE)
            model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_SCAN;
    }
    calendar_preview(ui);
    if (!loaded) {
        model->calendar_preview_count = 1;
        snprintf(model->calendar_preview_lines[0], sizeof(model->calendar_preview_lines[0]),
            "%s", ptc_ui_text(PTC_UI_T_CALENDAR_INVALID_FILE));
    }
}

void open_calendar_manager(UiState *ui)
{
    if (!ui || ui->waiting || !ptc_ui_open_calendar_manager(&ui->model)) return;
    ptc_audio_play(PTC_SE_POPUP);
    calendar_manager_update_schedule(ui);
    if (!ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL))) submit_status(ui);
}

void calendar_manager_select_tab(UiState *ui, int tab)
{
    if (!ui || tab < 0 || tab > 2 || tab == ui->model.calendar_manager_tab) return;
    ptc_audio_play(PTC_SE_TAB);
    ui->model.calendar_manager_tab = tab;
    ui->model.calendar_manager_selected = 0;
    ui->model.calendar_manager_page = 0;
    ui->model.calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_CHECK;
    if (tab != 0) calendar_manager_refresh(ui);
}

void calendar_manager_select_index(UiState *ui, int index)
{
    if (!ptc_ui_calendar_select_index(&ui->model, index)) return;
    ptc_audio_play(PTC_SE_FOCUS);
    calendar_preview(ui);
}

void calendar_manager_select_row(UiState *ui, int row)
{
    int index = ptc_ui_calendar_row_index(&ui->model, row);
    if (index < 0) return;
    if (ui->model.calendar_manager_tab == 2)
        ui->model.calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_FILE;
    calendar_manager_select_index(ui, index);
}

void calendar_manager_nav(UiState *ui, PtcUiCalendarAction action)
{
    PtcUiModel *model = &ui->model;
    if (!ptc_ui_calendar_action_enabled(model, action, (int64_t)time(NULL))) return;
    if (ui->waiting && action != PTC_UI_CALENDAR_BACK && action != PTC_UI_CALENDAR_FORMAT &&
        action != PTC_UI_CALENDAR_PREV_PAGE && action != PTC_UI_CALENDAR_NEXT_PAGE &&
        action != PTC_UI_CALENDAR_PREV_YEAR && action != PTC_UI_CALENDAR_NEXT_YEAR) return;
    switch (action) {
    case PTC_UI_CALENDAR_BACK:
        ptc_audio_play(PTC_SE_CANCEL);
        ptc_ui_cancel_overlay(model);
        break;
    case PTC_UI_CALENDAR_FORMAT:
        model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_FORMAT;
        ptc_audio_play(PTC_SE_POPUP);
        model->overlay = PTC_UI_OVERLAY_CALENDAR_FORMAT;
        snprintf(model->overlay_title, sizeof(model->overlay_title), "%s",
            ptc_ui_text(PTC_UI_T_CALENDAR_FORMAT_TITLE));
        model->overlay_body[0] = '\0';
        break;
    case PTC_UI_CALENDAR_PREV_YEAR:
    case PTC_UI_CALENDAR_NEXT_YEAR:
        holiday_calendar_view_year_step(ui, action == PTC_UI_CALENDAR_PREV_YEAR ? -1 : 1);
        break;
    case PTC_UI_CALENDAR_PREV_PAGE:
    case PTC_UI_CALENDAR_NEXT_PAGE: {
        int direction = action == PTC_UI_CALENDAR_PREV_PAGE ? -1 : 1;
        if (model->calendar_manager_tab == 0) {
            ptc_audio_play(PTC_SE_STEP);
            model->holiday_calendar_page += direction;
        } else {
            int page = model->calendar_manager_page + direction;
            if (model->calendar_manager_tab == 2)
                model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_FILE;
            calendar_manager_select_index(ui, page * ptc_ui_calendar_list_page_size(model->calendar_manager_tab));
        }
        break;
    }
    case PTC_UI_CALENDAR_REFRESH:
    case PTC_UI_CALENDAR_SCAN:
        ptc_audio_play(PTC_SE_CONFIRM);
        if (action == PTC_UI_CALENDAR_SCAN) model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_SCAN;
        if (model->calendar_manager_tab != 0) calendar_manager_refresh(ui);
        submit_status_with_origin(ui, PTC_UI_STATUS_BUTTON_Y);
        break;
    case PTC_UI_CALENDAR_CHECK:
        model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_CHECK;
        ptc_audio_play(PTC_SE_CONFIRM);
        check_calendar_update(ui);
        break;
    case PTC_UI_CALENDAR_STARTUP:
        model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_STARTUP;
        ptc_audio_play(PTC_SE_TOGGLE);
        model->calendar_check_on_startup = !model->calendar_check_on_startup;
        if (!save_ui_preferences(ui))
            model->calendar_check_on_startup = !model->calendar_check_on_startup;
        break;
    case PTC_UI_CALENDAR_APPLY:
        ptc_audio_play(PTC_SE_CONFIRM);
        open_danger_confirm_overlay(ui, PTC_UI_OPERATION_ACTIVATE_CALENDAR,
            ptc_ui_text(PTC_UI_T_CALENDAR_APPLY_ACTION),
            ptc_ui_text(PTC_UI_T_CALENDAR_APPLY_WARNING));
        break;
    case PTC_UI_CALENDAR_IMPORT:
        model->calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_IMPORT;
        ptc_audio_play(PTC_SE_CONFIRM);
        open_confirm_overlay(ui, PTC_UI_OPERATION_IMPORT_CALENDAR,
            ptc_ui_text(PTC_UI_T_CALENDAR_IMPORT_ACTION),
            ptc_ui_text(PTC_UI_T_CALENDAR_IMPORT_CONFIRM));
        break;
    default: break;
    }
}

void submit_calendar_operation(UiState *ui, PtcUiOperation operation)
{
    char json[640];
    const char *type = operation == PTC_UI_OPERATION_IMPORT_CALENDAR ?
        "import_holiday_calendar" : "activate_holiday_calendar";
    PtcCompanionStatus status;
    if (operation == PTC_UI_OPERATION_ACTIVATE_CALENDAR && ui->model.disable_flag_present) return;
    if (operation == PTC_UI_OPERATION_ACTIVATE_CALENDAR &&
        !ptc_ui_status_is_fresh(&ui->model, (int64_t)time(NULL))) {
        ui->model.overlay = PTC_UI_OVERLAY_CALENDAR_MANAGER;
        submit_status(ui);
        return;
    }
    /* Re-read the selected source to reject changed files and stale catalog previews. */
    {
        char old_file[81], old_hash[65], old_option[17], old_catalog[65];
        snprintf(old_file, sizeof(old_file), "%s", ui->model.calendar_pending_file);
        snprintf(old_hash, sizeof(old_hash), "%s", ui->model.calendar_pending_sha256);
        snprintf(old_option, sizeof(old_option), "%s", ui->model.calendar_pending_option_id);
        snprintf(old_catalog, sizeof(old_catalog), "%s", ui->model.calendar_pending_catalog_sha256);
        calendar_preview(ui);
        if ((operation == PTC_UI_OPERATION_IMPORT_CALENDAR &&
                (strcmp(old_file, ui->model.calendar_pending_file) != 0 ||
                 strcmp(old_hash, ui->model.calendar_pending_sha256) != 0)) ||
            (operation == PTC_UI_OPERATION_ACTIVATE_CALENDAR &&
                (strcmp(old_option, ui->model.calendar_pending_option_id) != 0 ||
                 strcmp(old_catalog, ui->model.calendar_pending_catalog_sha256) != 0))) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                ptc_ui_text(PTC_UI_T_CALENDAR_PENDING));
            ui->model.overlay = PTC_UI_OVERLAY_CALENDAR_MANAGER;
            return;
        }
    }
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    if (operation == PTC_UI_OPERATION_IMPORT_CALENDAR)
        snprintf(json, sizeof(json),
            "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"created_at\":%lld,\"payload\":{\"file_name\":\"%s\",\"sha256\":\"%s\"}}\n",
            ui->active_request_id, type, (long long)time(NULL),
            ui->model.calendar_pending_file, ui->model.calendar_pending_sha256);
    else
        snprintf(json, sizeof(json),
            "{\"version\":1,\"request_id\":\"%s\",\"type\":\"%s\",\"created_at\":%lld,\"payload\":{\"option_id\":\"%s\",\"catalog_sha256\":\"%s\"}}\n",
            ui->active_request_id, type, (long long)time(NULL),
            ui->model.calendar_pending_option_id, ui->model.calendar_pending_catalog_sha256);
    status = ptc_companion_transport_submit_json(&ui->transport, ui->active_request_id, json);
    if (status == PTC_COMPANION_OK) {
        ui->model.overlay = PTC_UI_OVERLAY_CALENDAR_MANAGER;
        begin_wait(ui, type, ptc_ui_text(PTC_UI_T_THE_SETTINGS_HAVE_BEEN_SUBMITTED_AND_ARE));
    } else set_message(ui, ptc_ui_text(PTC_UI_T_SETTING_SUBMISSION_FAILED), status);
}
