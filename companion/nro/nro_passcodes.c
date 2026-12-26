#include "nro_app_internal.h"

typedef struct {
    uint16_t day_index;
    const PtcDailyPasscodeStore *store;
    uint8_t used_count[PTC_PASSCODE_MAX_COUNT];
    int64_t used_at[PTC_PASSCODE_MAX_COUNT];
} PtcPasscodeUiLedgerCtx;

static bool visit_ui_passcode_ledger_line(const char *line, void *ctx)
{
    PtcPasscodeUiLedgerCtx *state = (PtcPasscodeUiLedgerCtx *)ctx;
    PtcPasscodeUsageRecord rec;
    int idx;
    if (!line || *line == '\0' || strcmp(line, "\r") == 0) return true;
    if (!ptc_passcode_usage_parse_line(line, &rec)) return true;
    idx = ptc_passcode_store_find_by_id(state->store, rec.passcode_id);
    if (idx >= 0 && idx < (int)PTC_PASSCODE_MAX_COUNT &&
        ptc_passcode_same_period(&state->store->items[idx], rec.day_index, state->day_index)) {
        if (state->used_count[idx] < 255u) ++state->used_count[idx];
        if (rec.used_at > state->used_at[idx]) state->used_at[idx] = rec.used_at;
    }
    return true;
}

void load_daily_passcodes(UiState *ui)
{
    char *text;
    PtcStorage *storage;
    PtcDailyPasscodeStore parsed;
    PtcPasscodeUiLedgerCtx ctx;
    char line[PTC_PASSCODE_LEDGER_LINE_SIZE];
    if (!ui || !ui->client.storage || !ui->client.storage->vtable) return;
    storage = ui->client.storage;
    ptc_passcode_store_init(&parsed);
    memset(ui->model.passcode_used_today, 0, sizeof(ui->model.passcode_used_today));
    memset(ui->model.passcode_used_count, 0, sizeof(ui->model.passcode_used_count));
    memset(ui->model.passcode_used_at, 0, sizeof(ui->model.passcode_used_at));
    text = (char *)calloc(PTC_PASSCODE_STORE_FILE_SIZE, 1);
    if (!text) {
        ui->model.passcodes_loaded = false;
        return;
    }
    if (!storage->vtable->exists(storage, PASSCODES_PATH)) {
        ui->model.passcodes = parsed;
        ui->model.passcodes_loaded = true;
        free(text);
        return;
    }
    if (!storage->vtable->read_text(storage, PASSCODES_PATH, text, PTC_PASSCODE_STORE_FILE_SIZE) ||
        !ptc_passcode_store_parse(text, &parsed)) {
        ui->model.passcodes_loaded = false;
        free(text);
        return;
    }
    free(text);
    ui->model.passcodes = parsed;
    ui->model.passcodes_loaded = true;
    if (ui->model.passcode_selected_index >= (int)parsed.count) {
        ui->model.passcode_selected_index = parsed.count > 0 ? (int)parsed.count - 1 : 0;
    }
    if (ui->model.day_index > 0 &&
        storage->vtable->exists(storage, PASSCODE_LEDGER_PATH) &&
        storage->vtable->read_lines) {
        size_t i;
        memset(&ctx, 0, sizeof(ctx));
        ctx.day_index = ui->model.day_index;
        ctx.store = &ui->model.passcodes;
        (void)storage->vtable->read_lines(storage, PASSCODE_LEDGER_PATH, line, sizeof(line),
            visit_ui_passcode_ledger_line, &ctx);
        memcpy(ui->model.passcode_used_count, ctx.used_count, sizeof(ctx.used_count));
        memcpy(ui->model.passcode_used_at, ctx.used_at, sizeof(ctx.used_at));
        for (i = 0; i < ui->model.passcodes.count && i < PTC_PASSCODE_MAX_COUNT; ++i) {
            uint8_t limit = ui->model.passcodes.items[i].max_uses == 0u
                ? 1u : ui->model.passcodes.items[i].max_uses;
            ui->model.passcode_used_today[i] = ctx.used_count[i] >= limit;
        }
    }
}

void toggle_passcode_reveal(UiState *ui)
{
    if (!ui) return;
    ui->model.passcodes_revealed = !ui->model.passcodes_revealed;
}

static uint16_t passcode_preset_days(int preset)
{
    switch (preset) {
    case 1: return 7u;
    case 2: return 30u;
    case 3: return 90u;
    default: return 0u;
    }
}

static int detect_validity_preset(const PtcDailyPasscode *item)
{
    uint32_t span;
    if (!item || item->end_day_index == 0u) return 0;
    if (item->end_day_index < item->start_day_index) return 4;
    span = (uint32_t)item->end_day_index - (uint32_t)item->start_day_index + 1u;
    if (span == 7u) return 1;
    if (span == 30u) return 2;
    if (span == 90u) return 3;
    return 4;
}

void generate_random_passcode_draft(UiState *ui)
{
    uint8_t bytes[8];
    char candidate[PTC_PASSCODE_CODE_SIZE];
    int attempt;
    if (!ui) return;
    for (attempt = 0; attempt < 32; ++attempt) {
        size_t i;
        if (!switch_random(bytes, sizeof(bytes), NULL)) break;
        for (i = 0; i < PTC_PASSCODE_CODE_LEN; ++i) {
            candidate[i] = (char)('0' + (bytes[i] % 10u));
        }
        candidate[PTC_PASSCODE_CODE_LEN] = '\0';
        int dup = ptc_passcode_store_find_by_code(&ui->model.passcodes, candidate);
        if (dup < 0 ||
            (ui->model.passcode_draft.id != 0u &&
             ui->model.passcodes.items[dup].id == ui->model.passcode_draft.id)) {
            memcpy(ui->model.passcode_draft.code, candidate, sizeof(candidate));
            ui->model.passcode_editor_error[0] = '\0';
            return;
        }
    }
}

void open_passcode_editor(UiState *ui, int item_index)
{
    uint16_t today;
    if (!ui) return;
    today = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    memset(&ui->model.passcode_draft, 0, sizeof(ui->model.passcode_draft));
    ui->model.passcode_editor_error[0] = '\0';
    ui->model.passcode_editor_field = 0;
    if (item_index >= 0 && item_index < (int)ui->model.passcodes.count) {
        ui->model.passcode_draft = ui->model.passcodes.items[item_index];
        ui->model.passcode_validity_preset = detect_validity_preset(&ui->model.passcode_draft);
        snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_EDIT_TITLE));
    } else {
        if (ui->model.passcodes.count >= PTC_PASSCODE_MAX_COUNT) {
            snprintf(ui->model.message, sizeof(ui->model.message), "%s",
                     ptc_ui_text(PTC_UI_T_PASSCODE_ERR_LIMIT));
            return;
        }
        ui->model.passcode_draft.id = 0u;
        ui->model.passcode_draft.minutes = ui->model.grant_max_minutes > 0 && ui->model.grant_max_minutes < 30u
            ? ui->model.grant_max_minutes : 30u;
        ui->model.passcode_draft.enabled = true;
        ui->model.passcode_draft.start_day_index = today;
        ui->model.passcode_draft.end_day_index = 0u;
        ptc_passcode_init_defaults(&ui->model.passcode_draft);
        ui->model.passcode_validity_preset = 0;
        generate_random_passcode_draft(ui);
        snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_NEW_TITLE));
    }
    ui->model.overlay = PTC_UI_OVERLAY_PASSCODE_EDITOR;
}

void handle_passcode_editor_preset(UiState *ui, int preset)
{
    uint16_t days;
    if (!ui || preset < 0 || preset > 4) return;
    ui->model.passcode_validity_preset = preset;
    if (ui->model.passcode_draft.start_day_index == 0u) {
        ui->model.passcode_draft.start_day_index = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    }
    if (preset == 0) {
        ui->model.passcode_draft.end_day_index = 0u;
    } else if (preset >= 1 && preset <= 3) {
        days = passcode_preset_days(preset);
        if ((uint32_t)ui->model.passcode_draft.start_day_index + days - 1u <= UINT16_MAX) {
            ui->model.passcode_draft.end_day_index =
                (uint16_t)(ui->model.passcode_draft.start_day_index + days - 1u);
        }
    } else if (ui->model.passcode_draft.end_day_index < ui->model.passcode_draft.start_day_index) {
        uint32_t end = (uint32_t)ui->model.passcode_draft.start_day_index + 29u;
        ui->model.passcode_draft.end_day_index = end <= UINT16_MAX ? (uint16_t)end : UINT16_MAX;
    }
    ui->model.passcode_editor_error[0] = '\0';
}

void handle_passcode_editor_period(UiState *ui, int period_kind)
{
    uint8_t max_allowed;
    if (!ui || period_kind < 0 || period_kind > (int)PTC_PASSCODE_PERIOD_TOTAL) return;
    ui->model.passcode_draft.period_kind = (uint8_t)period_kind;
    if (period_kind == (int)PTC_PASSCODE_PERIOD_INTERVAL) {
        if (ui->model.passcode_draft.interval_days < PTC_PASSCODE_MIN_INTERVAL_DAYS) {
            ui->model.passcode_draft.interval_days = 2u;
        }
    } else {
        ui->model.passcode_draft.interval_days = 1u;
    }
    max_allowed = (period_kind == (int)PTC_PASSCODE_PERIOD_TOTAL)
        ? PTC_PASSCODE_MAX_TOTAL_USES : PTC_PASSCODE_MAX_PERIOD_USES;
    if (ui->model.passcode_draft.max_uses < 1u) ui->model.passcode_draft.max_uses = 1u;
    if (ui->model.passcode_draft.max_uses > max_allowed) ui->model.passcode_draft.max_uses = max_allowed;
    ui->model.passcode_editor_error[0] = '\0';
}

void handle_passcode_editor_day_filter(UiState *ui, int day_filter)
{
    if (!ui || day_filter < 0 || day_filter > (int)PTC_PASSCODE_DAYS_WEEKEND) return;
    ui->model.passcode_draft.day_filter = (uint8_t)day_filter;
    ui->model.passcode_editor_error[0] = '\0';
}

void handle_passcode_editor_minute_chip(UiState *ui, int chip)
{
    static const uint16_t PRESETS[3] = {15u, 30u, 60u};
    uint16_t max_m;
    if (!ui || chip < 0 || chip > 3) return;
    ui->model.passcode_editor_field = 2;
    ui->model.passcode_editor_error[0] = '\0';
    max_m = (ui->model.grant_max_minutes >= 1u && ui->model.grant_max_minutes <= PTC_PASSCODE_MAX_MINUTES)
        ? ui->model.grant_max_minutes : PTC_PASSCODE_MAX_MINUTES;
    if (chip < 3) {
        ui->model.passcode_draft.minutes = PRESETS[chip] > max_m ? max_m : PRESETS[chip];
    } else {
        handle_passcode_editor_field(ui, 2);
    }
}

void handle_passcode_editor_field(UiState *ui, int field)
{
    if (!ui) return;
    ui->model.passcode_editor_field = field;
    ui->model.passcode_editor_error[0] = '\0';
    switch (field) {
    case 0: {
        char buf[PTC_PASSCODE_LABEL_SIZE];
        snprintf(buf, sizeof(buf), "%s", ui->model.passcode_draft.label);
        if (keyboard_input(ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_LABEL),
                ptc_ui_text(PTC_UI_T_PASSCODE_LABEL_GUIDE),
                buf, sizeof(buf), false, false, false)) {
            if (ptc_passcode_label_valid(buf)) {
                snprintf(ui->model.passcode_draft.label, sizeof(ui->model.passcode_draft.label), "%s", buf);
            } else {
                snprintf(ui->model.passcode_editor_error, sizeof(ui->model.passcode_editor_error), "%s",
                         ptc_ui_text(PTC_UI_T_PASSCODE_LABEL_INVALID));
            }
        }
        break;
    }
    case 1:
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_PASSCODE_CODE, PTC_UI_OVERLAY_PASSCODE_EDITOR,
                           ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_CODE),
                           ptc_ui_text(PTC_UI_T_PASSCODE_CODE_GUIDE),
                           8, 0, 0, 0);
        ptc_ui_numpad_set_initial_text(&ui->model, ui->model.passcode_draft.code, true);
        break;
    case 6:
        generate_random_passcode_draft(ui);
        break;
    case 2: {
        char buf[8];
        uint16_t max_m = (ui->model.grant_max_minutes >= 1u && ui->model.grant_max_minutes <= PTC_PASSCODE_MAX_MINUTES)
            ? ui->model.grant_max_minutes : PTC_PASSCODE_MAX_MINUTES;
        uint16_t cur_m = ui->model.passcode_draft.minutes >= 1u && ui->model.passcode_draft.minutes <= max_m
            ? ui->model.passcode_draft.minutes : 15u;
        if (cur_m > max_m) cur_m = max_m;
        snprintf(buf, sizeof(buf), "%u", (unsigned)cur_m);
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_PASSCODE_MINUTES, PTC_UI_OVERLAY_PASSCODE_EDITOR,
                           ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_MINUTES),
                           ptc_ui_text(PTC_UI_T_PASSCODE_MINUTES_GUIDE),
                           3, 1u, max_m, cur_m);
        ptc_ui_numpad_set_initial_text(&ui->model, buf, true);
        break;
    }
    case 8:
        handle_passcode_editor_period(ui, (ui->model.passcode_draft.period_kind + 1) % 5);
        break;
    case 9: {
        char buf[8];
        uint16_t max_u = (ui->model.passcode_draft.period_kind == PTC_PASSCODE_PERIOD_TOTAL)
            ? PTC_PASSCODE_MAX_TOTAL_USES : PTC_PASSCODE_MAX_PERIOD_USES;
        uint16_t cur_u = ui->model.passcode_draft.max_uses ? ui->model.passcode_draft.max_uses : 1u;
        if (cur_u > max_u) cur_u = max_u;
        snprintf(buf, sizeof(buf), "%u", (unsigned)cur_u);
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_PASSCODE_MAX_USES, PTC_UI_OVERLAY_PASSCODE_EDITOR,
                           ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_MAX_USES),
                           ptc_ui_text(PTC_UI_T_PASSCODE_MAX_USES_GUIDE),
                           2, 1u, max_u, cur_u);
        ptc_ui_numpad_set_initial_text(&ui->model, buf, true);
        break;
    }
    case 10: {
        char buf[8];
        uint16_t cur_iv;
        if (ui->model.passcode_draft.period_kind != PTC_PASSCODE_PERIOD_INTERVAL) break;
        cur_iv = ui->model.passcode_draft.interval_days >= PTC_PASSCODE_MIN_INTERVAL_DAYS
            ? ui->model.passcode_draft.interval_days : PTC_PASSCODE_MIN_INTERVAL_DAYS;
        if (cur_iv > PTC_PASSCODE_MAX_INTERVAL_DAYS) cur_iv = PTC_PASSCODE_MAX_INTERVAL_DAYS;
        snprintf(buf, sizeof(buf), "%u", (unsigned)cur_iv);
        ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_PASSCODE_INTERVAL, PTC_UI_OVERLAY_PASSCODE_EDITOR,
                           ptc_ui_text(PTC_UI_T_PASSCODE_FIELD_INTERVAL),
                           ptc_ui_text(PTC_UI_T_PASSCODE_INTERVAL_GUIDE),
                           3, PTC_PASSCODE_MIN_INTERVAL_DAYS, PTC_PASSCODE_MAX_INTERVAL_DAYS, cur_iv);
        ptc_ui_numpad_set_initial_text(&ui->model, buf, true);
        break;
    }
    case 11:
        handle_passcode_editor_day_filter(ui, (ui->model.passcode_draft.day_filter + 1) % 3);
        break;
    case 3:
        handle_passcode_editor_preset(ui, (ui->model.passcode_validity_preset + 1) % 5);
        break;
    case 4:
        open_date_range_start_numpad(ui, PTC_UI_DATE_TARGET_PASSCODE);
        break;
    case 7:
        open_date_range_span_numpad(ui, PTC_UI_DATE_TARGET_PASSCODE);
        break;
    case 5:
        ui->model.passcode_draft.enabled = !ui->model.passcode_draft.enabled;
        break;
    case 12:
        if (ui->model.passcode_draft.id != 0u) {
            int idx = ptc_passcode_store_find_by_id(&ui->model.passcodes, ui->model.passcode_draft.id);
            if (idx >= 0) {
                ui->model.overlay = PTC_UI_OVERLAY_NONE;
                ui->model.passcode_editor_error[0] = '\0';
                request_delete_passcode(ui, idx);
            }
        }
        break;
    case 13:
        submit_passcode_draft(ui);
        break;
    default:
        break;
    }
}

void submit_passcode_draft(UiState *ui)
{
    PtcCompanionStatus status;
    uint16_t max_m;
    int dup;
    if (!ui || ui->waiting) return;
    max_m = (ui->model.grant_max_minutes >= 1u && ui->model.grant_max_minutes <= PTC_PASSCODE_MAX_MINUTES)
        ? ui->model.grant_max_minutes : PTC_PASSCODE_MAX_MINUTES;
    if (!ptc_passcode_label_valid(ui->model.passcode_draft.label)) {
        snprintf(ui->model.passcode_editor_error, sizeof(ui->model.passcode_editor_error), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_LABEL_INVALID));
        return;
    }
    if (!ptc_passcode_code_valid(ui->model.passcode_draft.code)) {
        snprintf(ui->model.passcode_editor_error, sizeof(ui->model.passcode_editor_error), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_CODE_INVALID));
        return;
    }
    if (ui->model.passcode_draft.minutes < 1u || ui->model.passcode_draft.minutes > max_m) {
        snprintf(ui->model.passcode_editor_error, sizeof(ui->model.passcode_editor_error), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_MINUTES_INVALID));
        return;
    }
    dup = ptc_passcode_store_find_by_code(&ui->model.passcodes, ui->model.passcode_draft.code);
    if (dup >= 0 &&
        (ui->model.passcode_draft.id == 0u ||
         ui->model.passcodes.items[dup].id != ui->model.passcode_draft.id)) {
        snprintf(ui->model.passcode_editor_error, sizeof(ui->model.passcode_editor_error), "%s",
                 ptc_ui_text(PTC_UI_T_PASSCODE_ERR_DUPLICATE));
        return;
    }
    if (ui->model.passcode_draft.start_day_index == 0u) {
        ui->model.passcode_draft.start_day_index = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    }
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_upsert_daily_passcode(
        &ui->transport, ui->active_request_id, time(NULL), &ui->model.passcode_draft);
    set_command_name(ui, "upsert_daily_passcode");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        ui->model.overlay = PTC_UI_OVERLAY_NONE;
        begin_wait(ui, "upsert_daily_passcode", ptc_ui_text(PTC_UI_T_PASSCODE_SAVING));
    } else {
        set_message(ui, ptc_ui_text(PTC_UI_T_PASSCODE_CMD_SAVE), status);
    }
}

void toggle_passcode_enabled(UiState *ui, int item_index)
{
    PtcCompanionStatus status;
    const PtcDailyPasscode *item;
    if (!ui || ui->waiting || item_index < 0 || item_index >= (int)ui->model.passcodes.count) return;
    item = &ui->model.passcodes.items[item_index];
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_set_daily_passcode_enabled(
        &ui->transport, ui->active_request_id, time(NULL), item->id, !item->enabled);
    set_command_name(ui, "set_daily_passcode_enabled");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, "set_daily_passcode_enabled", ptc_ui_text(PTC_UI_T_PASSCODE_SAVING));
    } else {
        set_message(ui, ptc_ui_text(PTC_UI_T_PASSCODE_CMD_TOGGLE), status);
    }
}

void request_delete_passcode(UiState *ui, int item_index)
{
    const PtcDailyPasscode *item;
    char body[256];
    if (!ui || ui->waiting || item_index < 0 || item_index >= (int)ui->model.passcodes.count) return;
    item = &ui->model.passcodes.items[item_index];
    ui->model.passcode_pending_delete_id = item->id;
    snprintf(body, sizeof(body), ptc_ui_text(PTC_UI_T_PASSCODE_DELETE_CONFIRM_BODY),
             item->label[0] ? item->label : ptc_ui_text(PTC_UI_T_PASSCODE_UNNAMED));
    open_danger_confirm_overlay(ui, PTC_UI_OPERATION_DELETE_PASSCODE,
        ptc_ui_text(PTC_UI_T_PASSCODE_DELETE_CONFIRM_TITLE), body);
}

void confirm_delete_passcode(UiState *ui)
{
    PtcCompanionStatus status;
    uint32_t id;
    if (!ui || ui->waiting || ui->model.passcode_pending_delete_id == 0u) return;
    id = ui->model.passcode_pending_delete_id;
    ui->model.passcode_pending_delete_id = 0u;
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    status = ptc_companion_transport_submit_delete_daily_passcode(
        &ui->transport, ui->active_request_id, time(NULL), id);
    set_command_name(ui, "delete_daily_passcode");
    sync_transport_label(ui);
    if (status == PTC_COMPANION_OK) {
        begin_wait(ui, "delete_daily_passcode", ptc_ui_text(PTC_UI_T_PASSCODE_SAVING));
    } else {
        set_message(ui, ptc_ui_text(PTC_UI_T_PASSCODE_CMD_DELETE), status);
    }
}

bool handle_passcode_editor_input(UiState *ui, u64 down)
{
    int f;
    bool is_interval;
    bool is_custom_range;
    bool is_edit;
    if (!ui || ui->model.overlay != PTC_UI_OVERLAY_PASSCODE_EDITOR) return false;
    f = ui->model.passcode_editor_field;
    is_interval = (ui->model.passcode_draft.period_kind == PTC_PASSCODE_PERIOD_INTERVAL);
    is_custom_range = (ui->model.passcode_validity_preset == 4);
    is_edit = (ui->model.passcode_draft.id != 0u);
    if (down & HidNpadButton_B) {
        ptc_audio_play(PTC_SE_CANCEL);
        ui->model.overlay = PTC_UI_OVERLAY_NONE;
        ui->model.passcode_editor_error[0] = '\0';
        return true;
    }
    if (down & HidNpadButton_Plus) {
        ptc_audio_play(PTC_SE_CONFIRM);
        submit_passcode_draft(ui);
        return true;
    }
    if (down & HidNpadButton_Y) {
        ptc_audio_play(PTC_SE_STEP);
        generate_random_passcode_draft(ui);
        return true;
    }
    if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        switch (f) {
        case 1: case 6: f = 0; break;
        case 2: f = 1; break;
        case 8: f = 2; break;
        case 9: case 10: f = 8; break;
        case 11: f = 9; break;
        case 3: f = 11; break;
        case 4: case 7: f = 3; break;
        case 5: f = is_custom_range ? 4 : 3; break;
        case 12: f = 5; break;
        case 13: f = is_edit ? 12 : 5; break;
        default: break;
        }
        ui->model.passcode_editor_field = f;
        return true;
    }
    if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        switch (f) {
        case 0: f = 1; break;
        case 1: case 6: f = 2; break;
        case 2: f = 8; break;
        case 8: f = 9; break;
        case 9: case 10: f = 11; break;
        case 11: f = 3; break;
        case 3: f = is_custom_range ? 4 : 5; break;
        case 4: case 7: f = 5; break;
        case 5: f = is_edit ? 12 : 13; break;
        case 12: f = 13; break;
        default: break;
        }
        ui->model.passcode_editor_field = f;
        return true;
    }
    if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (f == 6) ui->model.passcode_editor_field = 1;
        else if (f == 2) {
            static const uint16_t PRESETS[3] = {15u, 30u, 60u};
            uint16_t cur = ui->model.passcode_draft.minutes;
            int idx = (cur == 15u ? 0 : (cur == 30u ? 1 : (cur == 60u ? 2 : 3)));
            idx = (idx + 2) % 3;
            handle_passcode_editor_minute_chip(ui, idx);
            (void)PRESETS;
        }
        else if (f == 10) ui->model.passcode_editor_field = 9;
        else if (f == 7) ui->model.passcode_editor_field = 4;
        else if (f == 8) handle_passcode_editor_period(ui, (ui->model.passcode_draft.period_kind + 4) % 5);
        else if (f == 11) handle_passcode_editor_day_filter(ui, (ui->model.passcode_draft.day_filter + 2) % 3);
        else if (f == 3) handle_passcode_editor_preset(ui, (ui->model.passcode_validity_preset + 4) % 5);
        else if (f == 12 || f == 13) ui->model.passcode_editor_field = 5;
        return true;
    }
    if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (f == 1) ui->model.passcode_editor_field = 6;
        else if (f == 2) {
            uint16_t cur = ui->model.passcode_draft.minutes;
            int idx = (cur == 15u ? 0 : (cur == 30u ? 1 : (cur == 60u ? 2 : 3)));
            idx = (idx + 1) % 3;
            handle_passcode_editor_minute_chip(ui, idx);
        }
        else if (f == 9 && is_interval) ui->model.passcode_editor_field = 10;
        else if (f == 4 && is_custom_range) ui->model.passcode_editor_field = 7;
        else if (f == 8) handle_passcode_editor_period(ui, (ui->model.passcode_draft.period_kind + 1) % 5);
        else if (f == 11) handle_passcode_editor_day_filter(ui, (ui->model.passcode_draft.day_filter + 1) % 3);
        else if (f == 3) handle_passcode_editor_preset(ui, (ui->model.passcode_validity_preset + 1) % 5);
        else if (f == 5) ui->model.passcode_editor_field = is_edit ? 12 : 13;
        return true;
    }
    if (down & HidNpadButton_A) {
        ptc_audio_play(PTC_SE_CONFIRM);
        handle_passcode_editor_field(ui, ui->model.passcode_editor_field);
        return true;
    }
    return true;
}

void toggle_numpad_code_mask(UiState *ui)
{
    if (!ui || ui->model.numpad_purpose != PTC_UI_NUMPAD_OFFLINE_CODE) return;
    if (ui->model.numpad_code_stick_mode) {
        /* Stick blind input always stays masked to prevent shoulder-surfing. */
        ui->model.numpad_code_masked = true;
        return;
    }
    ui->model.numpad_code_masked = !ui->model.numpad_code_masked;
}

void toggle_numpad_code_stick_mode(UiState *ui)
{
    HidAnalogStickState left = {0, 0};
    HidAnalogStickState right = {0, 0};
    if (!ui || ui->model.numpad_purpose != PTC_UI_NUMPAD_OFFLINE_CODE) return;
    ui->model.numpad_code_stick_mode = !ui->model.numpad_code_stick_mode;
    /* Entering blind stick mode forces masking; exiting keeps it masked so
       partially entered digits are never accidentally flashed on screen. */
    ui->model.numpad_code_masked = true;
    if (ui->model.numpad_code_stick_mode && g_active_pad) {
        padUpdate(g_active_pad);
        left = padGetStickPos(g_active_pad, 0);
        right = padGetStickPos(g_active_pad, 1);
        ptc_pin_stick_latch_current(&ui->code_left_stick, left.x, left.y);
        ptc_pin_stick_latch_current(&ui->code_right_stick, right.x, right.y);
    } else {
        ptc_pin_stick_init(&ui->code_left_stick);
        ptc_pin_stick_init(&ui->code_right_stick);
    }
}
