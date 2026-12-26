#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include "nro_app_internal.h"
#include "../../common/update/update.h"
#include "../../common/protocol/request_schema.h"
#include "../../platform/host/mem_storage.h"
#include "../../companion/nro/eden_observe.h"
#include "../../platform/reason_detail.h"
#include "../../platform/ultrahand_config.h"

/* Exercise the actual page actions and quota prechecks with in-memory receipts. */
#include "../../companion/nro/nro_touch_input.c"
#include "../../companion/nro/nro_page_input.c"
#include "../../companion/nro/nro_action_dispatch.c"
enum { HidNpadButton_StickR = 16384 };
#include "../../companion/nro/nro_input.c"
#include "../../companion/nro/nro_overlay_account_input.c"
#include "../../companion/nro/nro_history.c"

static int failures;
static int sound_count;
static PtcSoundEffect last_sound;

void __wrap_ptc_audio_play(PtcSoundEffect effect)
{
    ++sound_count;
    last_sound = effect;
}

static int glyph_refreshes;
static SetLanguage system_language = SetLanguage_ENUS;
static int system_focus_state = AppletFocusState_InFocus;
static const char *pin_values[2];
static int pin_cursor;
static int pin_opens;
static bool pin_opened_empty;
static int64_t fixed_time = 1800000000;
static void check(bool condition, const char *label);
static int eden_dispatches;
static PtcEdenRequest *eden_dispatch_slot;
static void test_eden_dispatch(void *ctx, const char *id, const char *json)
{
    ++eden_dispatches;
    check(strcmp(id, "owned-request") == 0 && strcmp(json, "{\"owned\":true}") == 0,
          "Eden dispatch uses its owned immutable request copy");
    check(ctx == eden_dispatch_slot && !ptc_eden_request_submit(eden_dispatch_slot, "reentrant", "{}"),
          "running Eden request cannot be overwritten by reentrant submission");
}
time_t time(time_t *out) { if (out) *out = (time_t)fixed_time; return (time_t)fixed_time; }
Result setsysInitialize(void) { return 0; }
Result setsysGetColorSetId(ColorSetId *out) { *out = ColorSetId_Light; return 0; }
void setsysExit(void) {}
Result setInitialize(void) { return 0; }
Result setGetSystemLanguage(u64 *out) { *out = 1; return 0; }
Result setMakeLanguage(u64 code, SetLanguage *out) { (void)code; *out = system_language; return 0; }
void setExit(void) {}
int appletGetFocusState(void) { return system_focus_state; }
void randomGet(void *out, size_t size) { memset(out, 0x35, size); }
void ptc_ui_graphics_language_changed(void) { ++glyph_refreshes; }
static int64_t monotonic_offset_ms;
int64_t ptc_ui_anim_now_ms(void) { return fixed_time * 1000 + monotonic_offset_ms; }
void show_pending_redemption(UiState *ui) { (void)ui; }
void calendar_manager_refresh(UiState *ui) { (void)ui; }
void calendar_manager_update_schedule(UiState *ui) { (void)ui; }
static int code_opens;
void open_offline_code_input(UiState *ui) { (void)ui; ++code_opens; }
void submit_eye_care_policy(UiState *ui) { (void)ui; }
void save_dock_from_page(UiState *ui) { (void)ui; }
void request_dock_waiver(UiState *ui) { (void)ui; }
void submit_bedtime_confirmation(UiState *ui) { (void)ui; }
void submit_bedtime_policy(UiState *ui) { (void)ui; }
void submit_school_policy(UiState *ui) { (void)ui; }
/* Unrelated handlers referenced by the shared parent and confirmation dispatch. */
void retry_error(UiState *ui) { (void)ui; }
void submit_autonomy_policy(UiState *ui) { (void)ui; }
void holiday_calendar_view_step(UiState *ui, int direction) { (void)ui; (void)direction; }
void holiday_calendar_view_year_step(UiState *ui, int direction) { (void)ui; (void)direction; }
void calendar_manager_select_index(UiState *ui, int index) { (void)ui; (void)index; }
void open_calendar_manager(UiState *ui) { (void)ui; }
void calendar_manager_select_tab(UiState *ui, int tab) { (void)ui; (void)tab; }
void calendar_manager_select_row(UiState *ui, int row) { (void)ui; (void)row; }
void calendar_manager_nav(UiState *ui, PtcUiCalendarAction action) { (void)ui; (void)action; }
static int keyboard_input_calls;
static bool test_date_range_ptrs(UiState *ui, PtcUiDateRangeTarget target, uint16_t **out_start, uint16_t **out_end)
{
    if (!ui || !out_start || !out_end) return false;
    switch (target) {
    case PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE:
        *out_start = &ui->model.draft_scheduled_override.start_day_index;
        *out_end = &ui->model.draft_scheduled_override.end_day_index;
        return true;
    case PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED:
        *out_start = &ui->model.draft_bedtime_policy.scheduled_override.start_day_index;
        *out_end = &ui->model.draft_bedtime_policy.scheduled_override.end_day_index;
        return true;
    case PTC_UI_DATE_TARGET_SCHOOL_DATE:
        *out_start = &ui->model.draft_school_policy.date_start;
        *out_end = &ui->model.draft_school_policy.date_end;
        return true;
    case PTC_UI_DATE_TARGET_PASSCODE:
        *out_start = &ui->model.passcode_draft.start_day_index;
        *out_end = &ui->model.passcode_draft.end_day_index;
        return true;
    default:
        return false;
    }
}
void open_date_range_start_numpad(UiState *ui, PtcUiDateRangeTarget target)
{
    uint16_t *start = NULL, *end = NULL, year;
    uint8_t month, day;
    uint16_t today, init_day, max_start;
    uint32_t duration;
    char initial[16];
    if (!test_date_range_ptrs(ui, target, &start, &end)) return;
    today = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    init_day = *start >= today ? *start : today;
    if (!ui->model.status_loaded || !ptc_date_from_day_index(init_day, &year, &month, &day)) return;
    duration = *end >= *start ? (uint32_t)*end - *start + 1u : 1u;
    max_start = (target == PTC_UI_DATE_TARGET_PASSCODE && ui->model.passcode_validity_preset == 0)
        ? UINT16_MAX : (uint16_t)(UINT16_MAX - duration + 1u);
    snprintf(initial, sizeof(initial), "%04u%02u%02u",
             (unsigned)(year % 10000u), (unsigned)(month % 100u), (unsigned)(day % 100u));
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_DATE_START, ui->model.overlay,
                       "YYYYMMDD", "today or future", 8, today, max_start, init_day);
    ui->model.numpad_date_target = target;
    ptc_ui_numpad_set_initial_text(&ui->model, initial, true);
}
void open_date_range_span_numpad(UiState *ui, PtcUiDateRangeTarget target)
{
    uint16_t *start = NULL, *end = NULL;
    uint32_t duration;
    char initial[4];
    if (!test_date_range_ptrs(ui, target, &start, &end)) return;
    duration = *end >= *start ? (uint32_t)*end - *start + 1u : 1u;
    if (duration < 1u) duration = 1u;
    if (duration > 366u) duration = 366u;
    snprintf(initial, sizeof(initial), "%u", (unsigned)duration);
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_DATE_SPAN, ui->model.overlay,
                       "days", "1-366", 3, 1, 366, (uint16_t)duration);
    ui->model.numpad_date_target = target;
    ptc_ui_numpad_set_initial_text(&ui->model, initial, true);
}
void submit_eye_care_skip(UiState *ui) { (void)ui; }
#include "../../companion/nro/nro_overlay_plan_input.c"
void edit_overlay_minutes(UiState *ui) { (void)ui; }
void edit_weekly_minutes(UiState *ui) { (void)ui; }
void submit_calendar_operation(UiState *ui, PtcUiOperation operation) { (void)ui; (void)operation; }
void submit_scheduled_override(UiState *ui) { (void)ui; }
void submit_bedtime_skip(UiState *ui) { (void)ui; }
void submit_school_skip(UiState *ui, bool clear) { (void)ui; (void)clear; }
void submit_dock_policy(UiState *ui) { (void)ui; }
void submit_dock_waiver(UiState *ui) { (void)ui; }
void submit_clear_bedtime_skip(UiState *ui) { (void)ui; }
void submit_preview_offline_code(UiState *ui, const char *code)
{
    /* The host target stubs the redemption input unit. Use the real transport
       so confirmation and the result poller see the same request boundary. */
    make_next_request_id(ui->active_request_id, sizeof(ui->active_request_id));
    PtcCompanionStatus status = ptc_companion_transport_submit_preview_offline_code(
        &ui->transport, ui->active_request_id, fixed_time, code);
    if (status == PTC_COMPANION_OK) begin_wait(ui, "preview_offline_code", "");
}
bool keyboard_input(const char *header, const char *guide, char *out, size_t size, bool password,
                    bool numeric, bool download_code)
{
    (void)header; (void)guide; (void)out; (void)size; (void)password; (void)numeric; (void)download_code;
    ++keyboard_input_calls;
    return false;
}
void dock_page_action(UiState *ui, int action, int delta) { (void)ui; (void)action; (void)delta; }
bool pin_input(UiState *ui, const char *title, const char *guide, char *out, size_t size)
{
    ptc_ui_pin_open(&ui->model, title, guide);
    ++pin_opens;
    pin_opened_empty = ui->model.pin_text[0] == '\0';
    const char *pin = pin_cursor < 2 ? pin_values[pin_cursor++] : NULL;
    if (!pin) { ptc_ui_pin_finish(&ui->model); return false; }
    snprintf(out, size, "%s", pin);
    ptc_ui_pin_finish(&ui->model);
    return true;
}
static void check(bool condition, const char *label)
{ if (!condition) { fprintf(stderr, "FAIL setup: %s\n", label); ++failures; } }
static void test_eden_request_release_boundary(void)
{
    PtcEdenRequest slot = {0};
    char id[] = "owned-request", json[] = "{\"owned\":true}";
    char large[PTC_IPC_MAX_REQUEST_SIZE + 2], long_id[PTC_COMPANION_REQUEST_ID_SIZE + 1];
    eden_dispatches = 0;
    eden_dispatch_slot = &slot;
    check(ptc_eden_request_submit(&slot, id, json), "Eden accepts one bounded request");
    id[0] = 'x'; json[0] = 'x';
    check(!ptc_eden_request_submit(&slot, "second", "{}"), "queued Eden request cannot be overwritten");
    for (int i = 0; i < 100; ++i)
        check(!ptc_eden_request_dispatch(&slot, true, &slot, test_eden_dispatch),
              "held input defers synchronous core work");
    check(eden_dispatches == 0 && slot.state == PTC_EDEN_REQUEST_QUEUED,
          "held input neither executes nor consumes the pending request");
    check(!ptc_eden_request_dispatch(&slot, false, &slot, NULL), "missing processor leaves request pending");
    check(ptc_eden_request_dispatch(&slot, false, &slot, test_eden_dispatch) && eden_dispatches == 1 &&
          slot.state == PTC_EDEN_REQUEST_IDLE && !slot.id[0] && !slot.json[0],
          "neutral input executes once and clears the owned request");
    check(!ptc_eden_request_dispatch(&slot, false, &slot, test_eden_dispatch) && eden_dispatches == 1,
          "dispatch never replays an outcome even when the callback produced no receipt");
    memset(large, 'x', sizeof(large)); large[PTC_IPC_MAX_REQUEST_SIZE] = '\0';
    check(ptc_eden_request_submit(&slot, "limit", large), "Eden accepts the protocol byte limit");
    memset(&slot, 0, sizeof(slot));
    large[PTC_IPC_MAX_REQUEST_SIZE] = 'x'; large[sizeof(large) - 1] = '\0';
    memset(long_id, 'a', sizeof(long_id)); long_id[sizeof(long_id) - 1] = '\0';
    check(!ptc_eden_request_submit(&slot, "limit", large) &&
          !ptc_eden_request_submit(&slot, long_id, "{}") && !ptc_eden_request_submit(&slot, "bad/id", "{}") &&
          !ptc_eden_request_submit(&slot, "empty", "") && !ptc_eden_request_submit(NULL, "none", "{}") &&
          slot.state == PTC_EDEN_REQUEST_IDLE, "invalid or oversized Eden requests never enter the slot");
}
static void init(UiState *ui, PtcMemStorage *mem)
{
    ptc_mem_storage_init(mem);
    memset(ui, 0, sizeof(*ui));
    clear_pending_today_action(ui);
    ui->pending_parent_page = ui->pending_bedtime_section = -1;
    ptc_companion_file_client_init(&ui->client, APP_ROOT, &mem->storage);
    ptc_companion_transport_init(&ui->transport, APP_ROOT, &mem->storage, NULL, NULL);
    ptc_companion_auth_init(&ui->auth, APP_ROOT, &mem->storage);
    mem->storage.vtable->write_text_atomic(&mem->storage, APP_ROOT "/auth.json",
        "{\"version\":1,\"pin_hash\":\"\",\"pin_salt\":\"\",\"hash\":\"hmac-sha256\"}");
    load_ui_preferences(ui);
    ui->model.view = PTC_UI_SETUP;
    ui->model.setup_step = PTC_UI_SETUP_PREPARE;
    pin_cursor = 0;
    pin_opens = 0;
    pin_opened_empty = false;
    pin_values[0] = pin_values[1] = NULL;
}

static void parent_error_action(UiState *ui, bool touch, u64 button)
{
    if (!touch) {
        check(handle_parent_auth_error_input(ui, button), "entry error consumes pad input");
        return;
    }
    PtcUiRect rect = button == HidNpadButton_A ? ptc_ui_confirm_rect(ui->model.overlay)
        : (button == HidNpadButton_B ? ptc_ui_cancel_rect(ui->model.overlay) : ptc_ui_auth_error_guide_rect());
    check(handle_parent_auth_error_touch(ui, rect.x + rect.w / 2, rect.y + rect.h / 2),
          "entry error consumes touch input at the rendered button");
}

static void init_parent_entry(UiState *ui, PtcMemStorage *mem)
{
    init(ui, mem);
    check(ptc_companion_auth_set_pin(&ui->auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK,
          "entry PIN fixture");
    ui->model.view = PTC_UI_CHILD;
    ui->model.selected_index = 2;
    ui->model.setup_pin_ready = true;
    pin_values[0] = "9999";
    enter_parent_area(ui);
}

static void test_grant_hub_pairing_authentication(void)
{
    static PtcMemStorage mem;
    UiState ui;
    char first_code[16];
    init(&ui, &mem);
    check(ptc_companion_auth_set_pin(&ui.auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK,
          "pairing PIN fixture");
    check(mem.storage.vtable->write_text_atomic(&mem.storage, CONFIG_PATH, "{\"device_id\":\"fixture-device\"}") &&
          mem.storage.vtable->write_text_atomic(&mem.storage, CREDENTIALS_PATH,
              "{\"grant_secret\":\"fixture-secret-for-pairing-tests-012345\"}"), "pairing config fixture");
    ui.model.view = PTC_UI_PARENT;
    ui.model.parent_page = PTC_UI_PARENT_GRANT;
    ui.model.status_loaded = true;
    ui.model.status_updated_at = fixed_time;
    ui.model.day_index = 2380;
    ui.model.remaining_minutes = 40;
    ui.model.grant_max_minutes = 240;

    enter_grant_page(&ui);
    ui.waiting = false;
    ui.model.waiting = false;
    check(pin_opens == 0 && ui.model.parent_page == PTC_UI_PARENT_GRANT &&
          ui.model.grant_hub_mode == 0 && ui.model.selected_index == 0 &&
          !ptc_ui_pairing_qr_visible(&ui.model),
          "grant main page opens on mode 0 with anti-shoulder-surfing mask and zero PIN prompts");

    toggle_pairing_qr(&ui);
    check(pin_opens == 0 && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
          ptc_ui_pairing_qr_visible(&ui.model),
          "QR reveals on main page without redundant PIN verification");
    toggle_pairing_qr(&ui);
    check(!ptc_ui_pairing_qr_visible(&ui.model), "second toggle hides revealed pairing QR");

    toggle_pairing_qr(&ui);
    check(ptc_ui_pairing_qr_visible(&ui.model), "QR reveals before mode switch");
    select_grant_hub_mode(&ui, 1);
    check(pin_opens == 0 && ui.model.grant_hub_mode == 1 &&
          !ptc_ui_pairing_qr_visible(&ui.model),
          "switching away from mode 0 scrubs QR cache without PIN prompts");

    export_parent_import(&ui);
    check(pin_opens == 0 && ui.model.overlay == PTC_UI_OVERLAY_PARENT_EXPORT_RESULT &&
          ui.model.parent_export_succeeded &&
          mem.storage.vtable->exists(&mem.storage, APP_ROOT "/parent-import.json"),
          "file pairing tab exports pairing config without redundant PIN");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.parent_page == PTC_UI_PARENT_GRANT,
          "dismissing export result returns cleanly to grant main page");

    select_grant_hub_mode(&ui, 2);
    ui.waiting = false;
    ui.model.waiting = false;
    check(ui.model.grant_hub_mode == 2,
          "selecting local generation mode updates main page workbench");
    generate_local_grant_code(&ui);
    check(pin_opens == 0 && ui.model.grant_has_code && strlen(ui.model.grant_code) == 8 &&
          ui.model.selected_index == 6,
          "local code generation succeeds on main page without PIN");
    snprintf(first_code, sizeof(first_code), "%s", ui.model.grant_code);
    generate_local_grant_code(&ui);
    check(pin_opens == 0 && ui.model.grant_has_code &&
          strcmp(ui.model.grant_code, first_code) != 0,
          "consecutive local code generation produces a distinct nonce without PIN");

    open_credential_manager(&ui, 2);
    check(pin_opens == 0 && ui.model.overlay == PTC_UI_OVERLAY_CREDENTIAL &&
          ui.model.credential_kind == 2 && ui.model.credential_current[0] != '\0',
          "secret manager opens without extra PIN prompt");
    randomize_credential(&ui);
    request_save_credential(&ui);
    check(pin_opens == 0 && ui.model.overlay == PTC_UI_OVERLAY_CONFIRM &&
          ui.model.confirm_hold_required && ui.model.operation == PTC_UI_OPERATION_SAVE_CREDENTIAL,
          "saving a new secret uses 1s danger hold confirmation without extra PIN");
    check(commit_credential(&ui) && pin_opens == 0 &&
          ui.model.overlay == PTC_UI_OVERLAY_GRANT_MANAGER,
          "confirmed secret save returns to Grant Settings without extra PIN");
    ptc_ui_cancel_overlay(&ui.model);

    request_reset_pairing_base_url(&ui);
    check(pin_opens == 0 && ui.model.overlay == PTC_UI_OVERLAY_CONFIRM &&
          !ui.model.confirm_hold_required && ui.model.operation == PTC_UI_OPERATION_RESET_PAIRING_URL,
          "resetting default pairing URL uses plain confirmation without extra PIN");
    ptc_ui_cancel_overlay(&ui.model);
}

static void test_update_badge_entry(void)
{
    static PtcMemStorage mem; UiState ui;
    for (int action = 0; action < 4; ++action) {
        init(&ui, &mem);
        check(ptc_companion_auth_set_pin(&ui.auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK, "badge PIN fixture");
        ui.model.view = PTC_UI_CHILD; ui.model.update_status = 3;
        strcpy(ui.model.update_version, "2.0.0");
        pin_values[0] = action == 0 ? "1234" : (action == 1 ? NULL : "9999");
        open_online_update_badge(&ui);
        if (action == 0) check(ui.model.view == PTC_UI_PARENT && ui.model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE &&
            !ui.update_open_after_parent_auth && !ui.waiting, "badge opens update details only after successful parent authentication");
        else if (action == 1) check(ui.model.view == PTC_UI_CHILD && !ui.update_open_after_parent_auth && !ui.waiting,
            "canceling badge authentication stays on child page without starting requests");
        else {
            check(ui.model.view == PTC_UI_CHILD && ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR && ui.update_open_after_parent_auth,
                "incorrect badge PIN retains only the authenticated destination");
            if (action == 2) {
                pin_cursor = 0; pin_values[0] = "1234";
                parent_error_action(&ui, false, HidNpadButton_A);
                check(ui.model.view == PTC_UI_PARENT && ui.model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE && !ui.update_open_after_parent_auth,
                    "retrying the badge PIN reaches update details after success");
            } else {
                parent_error_action(&ui, true, HidNpadButton_B);
                check(ui.model.view == PTC_UI_CHILD && !ui.update_open_after_parent_auth,
                    "canceling the badge PIN error clears its destination");
            }
        }
    }
    init(&ui, &mem); ui.model.view = PTC_UI_PARENT; ui.model.parent_support_only = true;
    ui.model.update_status = 3; strcpy(ui.model.update_version, "2.0.0");
    open_online_update_badge(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE && ui.model.parent_support_only && !ui.waiting,
        "read-only support badge preserves read-only authorization");
}

static void test_parent_pin_error(void)
{
    static PtcMemStorage mem; UiState ui;
    const int64_t start = fixed_time;
    for (int touch = 0; touch < 2; ++touch) {
        init_parent_entry(&ui, &mem);
        check(ui.model.view == PTC_UI_CHILD && ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR &&
              ui.model.auth_error_parent_entry && ui.auth_retry_action == AUTH_RETRY_ENTER_PARENT &&
              !ui.setup_parent_authorized && !ui.waiting, "wrong PIN shows choices without support navigation or authorization");
        check(strcmp(ui.model.auth_error_title, ptc_ui_text(PTC_UI_T_PIN_IS_INCORRECT)) == 0 &&
              strcmp(ui.model.auth_error_message, ptc_ui_text(PTC_UI_T_PARENT_PIN_ERROR_CHOICE)) == 0,
              "entry error uses its own title and choice message");
        check(ui.model.pin_text[0] == '\0', "failed PIN is cleared");
        pin_cursor = 0;
        parent_error_action(&ui, touch, HidNpadButton_A);
        check(ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR && pin_opens == 2 && pin_opened_empty,
              "repeated wrong PIN returns to choices with an empty input");
        parent_error_action(&ui, touch, HidNpadButton_B);
        check(ui.model.view == PTC_UI_CHILD && ui.model.selected_index == 2 && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
              ui.auth_retry_action == AUTH_RETRY_NONE && !ui.model.auth_error_parent_entry,
              "return preserves child page and focus and clears retry");
        pin_cursor = 0; enter_parent_area(&ui);
        pin_cursor = 0; pin_values[0] = "1234";
        parent_error_action(&ui, touch, HidNpadButton_A);
        check(ui.model.view == PTC_UI_PARENT && ui.model.parent_page == PTC_UI_PARENT_TODAY &&
              ui.setup_parent_authorized && !ui.model.parent_support_only && pin_opened_empty,
              "correct retry unlocks the normal today page");

        init_parent_entry(&ui, &mem);
        parent_error_action(&ui, touch, HidNpadButton_X);
        check(ui.model.view == PTC_UI_PARENT && ui.model.parent_page == PTC_UI_PARENT_SUPPORT &&
              ui.model.selected_index == 4 && ui.model.parent_support_only && !ui.setup_parent_authorized &&
              ui.auth_retry_action == AUTH_RETRY_NONE && ui.model.overlay == PTC_UI_OVERLAY_NONE && !ui.waiting,
              "support choice opens read-only diagnostics and clears retry without a guide overlay");
        for (int action = 0; action < 4; ++action)
            check(!ptc_ui_parent_read_only_action(&ui.model, action), "read-only support disallows control actions");
        export_diagnostics(&ui);
        check(ui.model.diagnostic_status == PTC_UI_DIAGNOSTIC_SUCCESS, "support choice permits redacted diagnostics");

        init_parent_entry(&ui, &mem);
        for (int attempt = 1; attempt < 5; ++attempt) {
            pin_cursor = 0;
            parent_error_action(&ui, touch, HidNpadButton_A);
        }
        check(ui.model.auth_cooldown_seconds == 30 && ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR && pin_opens == 5,
              "fifth wrong PIN starts the existing 30-second cooldown");
        char before[1024], after[1024];
        mem.storage.vtable->read_text(&mem.storage, APP_ROOT "/auth.json", before, sizeof(before));
        pin_cursor = 0; pin_values[0] = "1234";
        parent_error_action(&ui, touch, HidNpadButton_A);
        check(pin_opens == 5 && !ui.setup_parent_authorized, "cooldown retry cannot open input or authorize");
        parent_error_action(&ui, touch, HidNpadButton_B);
        ptc_companion_auth_init(&ui.auth, APP_ROOT, &mem.storage);
        pin_cursor = 0; enter_parent_area(&ui);
        check(ui.model.auth_cooldown_seconds == 30 && ui.model.auth_error_parent_entry && !ui.setup_parent_authorized && pin_opens == 5,
              "closing and re-entering intercepts before opening PIN input even with the correct PIN");
        mem.storage.vtable->read_text(&mem.storage, APP_ROOT "/auth.json", after, sizeof(after));
        check(strcmp(before, after) == 0, "cooldown re-entry does not alter persisted failure counters");
        fixed_time = start + 29;
        refresh_auth_error_cooldown(&ui);
        check(ui.model.auth_cooldown_seconds == 1, "cooldown countdown uses fixed time");
        fixed_time = start + 30;
        refresh_auth_error_cooldown(&ui);
        check(ui.model.auth_cooldown_seconds == 0 && ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR && pin_opens == 5,
              "cooldown expiry enables retry without opening input automatically");
        pin_cursor = 0;
        parent_error_action(&ui, touch, HidNpadButton_A);
        check(ui.setup_parent_authorized && !ui.model.parent_support_only && pin_opened_empty && pin_opens == 6,
              "explicit correct retry succeeds at the cooldown boundary");
        fixed_time = start;
    }
    init_parent_entry(&ui, &mem);
    snprintf(ui.model.setup_phase, sizeof(ui.model.setup_phase), "failed");
    pin_cursor = 0; pin_values[0] = "1234";
    parent_error_action(&ui, false, HidNpadButton_A);
    check(ui.model.parent_page == PTC_UI_PARENT_SUPPORT && ui.setup_parent_authorized &&
          !ui.model.parent_support_only && ui.model.result_status[0] == '\0',
          "successful retry into support clears the previous authentication error feedback");
    init_parent_entry(&ui, &mem);
    pin_cursor = 0; pin_values[0] = NULL;
    parent_error_action(&ui, false, HidNpadButton_A);
    check(ui.model.view == PTC_UI_CHILD && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
          ui.auth_retry_action == AUTH_RETRY_NONE && !ui.setup_parent_authorized,
          "canceling the retry PIN dialog returns without authorization");
    init_parent_entry(&ui, &mem);
    close_auth_error(&ui, true);
    mem.fail_write_path_contains = "/auth.json";
    pin_cursor = 0; enter_parent_area(&ui);
    check(ui.model.parent_support_only && ui.model.parent_page == PTC_UI_PARENT_SUPPORT &&
          !ui.model.auth_error_parent_entry, "authentication persistence failure retains support fallback");
    mem.fail_write_path_contains = NULL;
    init_parent_entry(&ui, &mem);
    close_auth_error(&ui, true);
    {
        char before[1024], after[1024];
        mem.storage.vtable->read_text(&mem.storage, APP_ROOT "/auth.json", before, sizeof(before));
        fixed_time = 0;
        pin_cursor = 0; pin_values[0] = "1234";
        enter_parent_area(&ui);
        check(ui.model.parent_support_only && !ui.setup_parent_authorized &&
              strcmp(ui.model.message, ptc_ui_text(PTC_UI_T_PIN_CLOCK_UNAVAILABLE)) == 0,
              "unavailable clock cannot authorize and explains the unchanged failure count");
        mem.storage.vtable->read_text(&mem.storage, APP_ROOT "/auth.json", after, sizeof(after));
        check(strcmp(before, after) == 0, "unavailable clock never resets or increments persisted authentication state");
        fixed_time = start;
    }
    mem.storage.vtable->write_text_atomic(&mem.storage, APP_ROOT "/auth.json", "{}");
    enter_parent_area(&ui);
    check(ui.model.parent_support_only && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
          ui.auth_retry_action == AUTH_RETRY_NONE, "invalid credentials retain read-only support fallback");
    init_parent_entry(&ui, &mem);
    close_auth_error(&ui, true);
    ui.model.view = PTC_UI_SETUP;
    pin_cursor = 0; enter_parent_area(&ui);
    check(ui.model.view == PTC_UI_SETUP && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
          ui.auth_retry_action == AUTH_RETRY_NONE && !ui.model.auth_error_parent_entry,
          "setup entry errors retain inline feedback");
    ui.model.view = PTC_UI_PARENT;
    ui.auth_retry_action = AUTH_RETRY_CHANGE_PIN;
    show_auth_error(&ui, ptc_ui_text(PTC_UI_T_PIN_VERIFICATION_FAILED),
                    ptc_ui_text(PTC_UI_T_PIN_IS_INCORRECT_PLEASE_TRY_AGAIN), 0);
    check(!ui.model.auth_error_parent_entry && !handle_parent_auth_error_input(&ui, HidNpadButton_X) &&
          !handle_parent_auth_error_touch(&ui, 640, 470) && ui.auth_retry_action == AUTH_RETRY_CHANGE_PIN,
          "sensitive-operation error keeps its existing handlers and retry action");
}
static void test_notification_preferences(void)
{
    static PtcMemStorage mem;
    UiState ui, reopened;
    init(&ui, &mem);
    check(!ui.model.reason_notifications_enabled, "new notification preference is off");
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/config/ultrahand/config.ini",
        "[ultrahand]\nnotifications=false\nother=retained\n");
    check(toggle_notification_preference(&ui, 0), "notification setting saves");
    char external[256];
    check(mem.storage.vtable->read_text(&mem.storage, "sdmc:/config/ultrahand/config.ini", external, sizeof(external)) &&
        !strcmp(external, "[ultrahand]\nnotifications=true\nother=retained\n") && ui.model.reason_external_notifications == 1,
        "enabling prepares manager setting with readback and preserves unrelated keys");
    reopened = ui;
    load_ui_preferences(&reopened);
    check(reopened.model.reason_notifications_enabled, "notification setting round trips");
    mem.fail_writes = true;
    check(!toggle_notification_preference(&ui, 0) && ui.model.reason_notifications_enabled,
        "failed notification save restores its switch");
    bool audio_before = ptc_audio_is_enabled();
    check(!toggle_notification_preference(&ui, 1) && ptc_audio_is_enabled() == audio_before,
        "notification page rejects removed audio option");
    mem.fail_writes = false;
    check(!toggle_notification_preference(&ui, 1) && ptc_audio_is_enabled() == audio_before,
        "removed audio option cannot change sound even when storage is writable");
    check(toggle_notification_preference(&ui, 0), "disable own hint preference");
    check(mem.storage.vtable->read_text(&mem.storage, "sdmc:/config/ultrahand/config.ini", external, sizeof(external)) &&
        strstr(external, "notifications=true"), "disabling hints does not disable global notices for other apps");
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/config/ultrahand/config.ini", "[ultrahand]\nnotifications=false\n");
    mem.fail_writes = true;
    check(!toggle_notification_preference(&ui, 0), "failed own enable never prepares third-party setting");
    mem.fail_writes = false;
    check(mem.storage.vtable->read_text(&mem.storage, "sdmc:/config/ultrahand/config.ini", external, sizeof(external)) &&
        strstr(external, "notifications=false"), "manager unchanged when preference save fails");
    ui.model.view = PTC_UI_SETUP; ui.model.setup_step = PTC_UI_SETUP_PARENT; ui.model.setup_focus = 6;
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(ui.model.overlay == PTC_UI_OVERLAY_NOTIFICATIONS && !ui.model.reason_notifications_enabled,
        "setup optional hint entry opens compatibility and global-setting disclosure without enabling");
    handle_notification_preferences_input(&ui, HidNpadButton_R);
    check(ui.model.notification_preview == 1 && !ui.model.reason_notifications_enabled && !ui.notification_test.pending,
        "short-notice preview does not enable or send notifications");
    handle_notification_preferences_input(&ui, HidNpadButton_L);
    check(ui.model.notification_preview == 0 && !ui.waiting, "overlay preview is local and returns with L");
    handle_notification_preferences_input(&ui, HidNpadButton_Down);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_FOCUS_PRELOAD, "down reaches preload toggle pill");
    handle_notification_preferences_input(&ui, HidNpadButton_Down);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0, "down reaches detail preview card");
    handle_notification_preferences_input(&ui, HidNpadButton_Down);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_PROBE, "down reaches footer probe");
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(!ui.model.reason_notifications_enabled && ui.model.reason_test_message[0],
        "probing refreshes inline feedback without enabling notifications");
    handle_notification_preferences_input(&ui, HidNpadButton_Right);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_TEST, "right reaches footer test");
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(!ui.notification_test.pending && !ui.waiting && ui.model.notification_preview == 1 &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_TEST_NEEDS_CONFIG)),
          "unavailable test still selects its brief-notice example without enabling or sending");
    handle_notification_preferences_input(&ui, HidNpadButton_L);
    check(ui.model.notification_preview == 0 &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_TEST_NEEDS_CONFIG)) &&
          !ui.notification_test.pending && !ui.model.reason_notifications_enabled,
          "switching the example preserves the real check result and notification preference");
    handle_notification_preferences_input(&ui, HidNpadButton_Left);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_PROBE, "left returns to probe");
    handle_notification_preferences_input(&ui, HidNpadButton_Up);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0, "up reaches detail preview card");
    handle_notification_preferences_input(&ui, HidNpadButton_Up);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_FOCUS_PRELOAD, "up reaches preload toggle pill");
    handle_notification_preferences_input(&ui, HidNpadButton_Up);
    check(ui.model.overlay_selection == PTC_UI_NOTIFICATION_TOGGLE, "up returns to toggle without a sound stop");
    mem.fail_writes = true;
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(!ui.model.reason_notifications_enabled &&
        !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_REASON_NOTICE_SAVE_FAILED)),
        "pad save failure restores toggle and shows inline feedback");
    mem.fail_writes = false;
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(ui.model.reason_notifications_enabled && ptc_audio_is_enabled() == audio_before,
        "pad toggle saves notifications without changing sound");
    handle_notification_preferences_input(&ui, HidNpadButton_B);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.view == PTC_UI_SETUP,
        "back returns to setup after optional notification actions");
    PtcUiRect entry = ptc_ui_setup_notifications_rect();
    ui.model.overlay = PTC_UI_OVERLAY_NONE;
    check(ptc_ui_hit_test(&ui.model, entry.x + entry.w / 2, entry.y + entry.h / 2).kind == PTC_UI_HIT_SETUP_NOTIFICATIONS,
        "setup touch and controller share notification entry");
    ui.model.notification_preview = 0;
    ui.model.reason_notifications_enabled = false;
    test_notification(&ui);
    check(ui.model.notification_preview == 1 && ui.notification_test.pending &&
          !ui.model.reason_notifications_enabled &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_TEST_SENT)),
          "successful standalone test aligns the brief example without enabling automatic reminders");

    /* Stage A mute detection & Stage B opt-in preload toggle */
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/config/ultrahand/flags/notifications/playwise.flag", "");
    ui.notification_test.pending = false;
    test_notification(&ui);
    check(ui.model.reason_app_muted && !ui.notification_test.pending &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PROBED_MUTED)),
          "playwise.flag mute blocks standalone test and reports muted state");
    mem.storage.vtable->remove_path(&mem.storage, "sdmc:/config/ultrahand/flags/notifications/playwise.flag");

    check(!toggle_notification_preload(&ui) &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PRELOAD_NEEDS_ENABLE)),
          "boot preload refuses to enable while master reminder switch is off");
    check(toggle_notification_preference(&ui, PTC_UI_NOTIFICATION_TOGGLE) && ui.model.reason_notifications_enabled,
          "re-enable master reminder switch for preload test");
    check(!toggle_notification_preload(&ui) &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PRELOAD_UNAVAILABLE)),
          "boot preload refuses when Ultrahand/loader/playwise.ovl are not verified");

    {
        uint8_t *ovl = calloc(1, 0x40B8);
        check(ovl != NULL, "setup preload fake ovlmenu allocation");
        memcpy(ovl + 0x10, "NRO0", 4);
        ovl[0x18] = 0x80;
        memcpy(ovl + 0x80, "ASET", 4);
        ovl[0x80 + 0x18] = 0x38;
        ovl[0x80 + 0x21] = 0x40;
        snprintf((char *)(ovl + 0xB8), 0x200, "Ultrahand");
        snprintf((char *)(ovl + 0x2B8), 0x100, "ppkantorski");
        snprintf((char *)(ovl + 0xB8 + 0x3060), 0x10, "2.5.3");
        ptc_mem_storage_write_bytes(&mem, "sdmc:/switch/.overlays/ovlmenu.ovl", ovl, 0x40B8);
        free(ovl);
    }
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/atmosphere/contents/420000000007E51A/exefs.nsp", "nsp");
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/atmosphere/contents/420000000007E51A/flags/boot2.flag", "");
    mem.storage.vtable->write_text_atomic(&mem.storage, "sdmc:/switch/.overlays/playwise.ovl", "ovl");
    check(toggle_notification_preload(&ui) && ui.model.reason_overlay_preload_enabled &&
          ui.model.reason_preload_state == 1 &&
          !strcmp(ui.model.reason_manager_label, "Ultrahand 2.5.3"),
          "boot preload enables on verified Ultrahand 2.5.3 and writes boot_package.ini");
    reopened = ui;
    load_ui_preferences(&reopened);
    check(reopened.model.reason_overlay_preload_enabled, "boot preload preference round trips");
    ui.model.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
    PtcUiRect preload_rect = ptc_ui_notification_preload_rect();
    check(ptc_ui_hit_test(&ui.model, preload_rect.x + preload_rect.w / 2, preload_rect.y + preload_rect.h / 2).kind ==
          PTC_UI_HIT_NOTIFICATION_PRELOAD, "preload pill touch hit-test resolves to PTC_UI_HIT_NOTIFICATION_PRELOAD");
    check(toggle_notification_preference(&ui, PTC_UI_NOTIFICATION_TOGGLE) && !ui.model.reason_notifications_enabled &&
          ptc_ultrahand_preload_inspect(&mem.storage) == 0,
          "disabling master reminder switch cleans PlayWise boot preload entry");
}

static void test_incremental_setup_options(void)
{
    static PtcMemStorage mem;
    UiState ui, reopened;
    init(&ui, &mem);
    ui.model.setup_wizard_completed = ui.model.setup_completion_known = true;
    ui.model.view = PTC_UI_CHILD;
    snprintf(ui.model.setup_phase, sizeof(ui.model.setup_phase), "protection");
    ptc_ui_setup_sync(&ui.model);
    check(ui.model.view == PTC_UI_SETUP && ui.model.setup_review_active && ui.model.setup_wizard_completed,
        "old completed install reviews missing choices independently of activation or protection");
    setup_review_action(&ui, 0);
    check(ui.model.overlay == PTC_UI_OVERLAY_LANGUAGE && ptc_ui_setup_next_option(&ui.model) == 0,
        "opening an editor does not acknowledge an option");
    ptc_ui_cancel_overlay(&ui.model);
    handle_setup_input(&ui, HidNpadButton_B, 0);
    check(ptc_ui_setup_next_option(&ui.model) == 1 && (ui.model.setup_option_skipped & 1),
        "B explicitly skips only the current revision");
    ui.setup_parent_authorized = false;
    ui.model.setup_pin_ready = true;
    pin_values[0] = NULL; pin_cursor = 0;
    setup_review_action(&ui, 0);
    check(!ui.setup_parent_authorized && ui.model.view == PTC_UI_SETUP && ptc_ui_setup_next_option(&ui.model) == 1,
        "upgraded guide cannot edit parental preferences through canceled PIN");
    ui.model.overlay = PTC_UI_OVERLAY_NONE;
    setup_review_action(&ui, 1);
    check(ptc_ui_setup_next_option(&ui.model) == 2 && !(ui.model.setup_option_skipped & 2),
        "explicit keep records intentional defaults as configured");
    memset(&reopened, 0, sizeof(reopened)); reopened.client = ui.client;
    load_ui_preferences(&reopened);
    check(ptc_ui_setup_next_option(&reopened.model) == 2 && (reopened.model.setup_option_skipped & 1),
        "serialized configured and skipped revisions survive reopen without guessing from default values");
    ui.model.overlay = PTC_UI_OVERLAY_NONE;
    handle_setup_input(&ui, HidNpadButton_X, 0);
    check(!ui.model.setup_review_active && ui.model.view == PTC_UI_CHILD && !ui.waiting && !ui.active_request_id[0],
        "skip remaining completes only the UI guide without control requests");
    load_ui_preferences(&reopened);
    check(ptc_ui_setup_next_option(&reopened.model) == -1, "same item revisions do not prompt on ordinary updates");
    /* An added requirement invalidates only that item's acknowledgement. */
    reopened.model.setup_option_versions[PTC_UI_SETUP_OPTION_NOTIFICATIONS] = 0;
    reopened.model.setup_wizard_completed = reopened.model.setup_completion_known = true;
    reopened.model.view = PTC_UI_CHILD;
    ptc_ui_setup_sync(&reopened.model);
    check(ptc_ui_setup_next_option(&reopened.model) == PTC_UI_SETUP_OPTION_NOTIFICATIONS && reopened.model.setup_review_active,
        "a new notification requirement leaves other configured items resolved");
    PtcUiRect r = ptc_ui_setup_review_rect(2);
    PtcUiHit hit = ptc_ui_hit_test(&reopened.model, r.x + r.w / 2, r.y + r.h / 2);
    check(hit.kind == PTC_UI_HIT_SETUP_PRIMARY && hit.index == 2,
        "touch skip maps to the same guide action as controller B");
    mem.fail_writes = true;
    setup_review_action(&reopened, 2);
    check(ptc_ui_setup_next_option(&reopened.model) < 0 && reopened.model.view == PTC_UI_CHILD,
        "failed acknowledgement persistence cannot trap this session");
    mem.fail_writes = false;
    mem.storage.vtable->write_text_atomic(&mem.storage, APP_ROOT "/setup-guide.json", "{broken");
    load_setup_options(&reopened);
    reopened.model.setup_review_active = true; reopened.model.view = PTC_UI_SETUP;
    setup_review_action(&reopened, 3);
    char original[32];
    check(mem.storage.vtable->read_text(&mem.storage, APP_ROOT "/setup-guide.json", original, sizeof(original)) &&
        !strcmp(original, "{broken") && reopened.model.view == PTC_UI_CHILD,
        "malformed local progress is preserved while skip remains available");
    load_setup_options(&reopened);
    check(ptc_ui_setup_next_option(&reopened.model) == 0, "unpersisted choices are retried on reopening");
    init(&ui, &mem);
    check(apply_language_preference(&ui, PTC_UI_LANGUAGE_ENGLISH), "real language choice saves");
    check(ui.model.setup_option_versions[PTC_UI_SETUP_OPTION_LANGUAGE] == 1,
        "first wizard successful configuration prevents duplicate supplemental language prompt");

    /* Incremental upgrade prompts only for newly added LAN remote option (default off). */
    init(&reopened, &mem);
    for (int i = 0; i < PTC_UI_SETUP_OPTION_LAN_REMOTE; ++i)
        reopened.model.setup_option_versions[i] = ptc_ui_setup_option_revision(i);
    reopened.model.setup_option_versions[PTC_UI_SETUP_OPTION_LAN_REMOTE] = 0;
    reopened.model.setup_wizard_completed = reopened.model.setup_completion_known = true;
    reopened.model.setup_options_loaded = true;
    reopened.model.view = PTC_UI_CHILD;
    snprintf(reopened.model.setup_phase, sizeof(reopened.model.setup_phase), "active");
    ptc_ui_setup_sync(&reopened.model);
    check(ptc_ui_setup_next_option(&reopened.model) == PTC_UI_SETUP_OPTION_LAN_REMOTE &&
          reopened.model.setup_review_active && reopened.model.view == PTC_UI_SETUP,
          "new LAN remote option prompts independently when older options are resolved");
    reopened.setup_parent_authorized = false;
    reopened.model.setup_pin_ready = true;
    pin_values[0] = NULL; pin_cursor = 0;
    setup_review_action(&reopened, 0);
    check(reopened.model.overlay == PTC_UI_OVERLAY_NONE &&
          ptc_ui_setup_next_option(&reopened.model) == PTC_UI_SETUP_OPTION_LAN_REMOTE,
          "supplemental LAN remote edit requires parent PIN authorization");
    reopened.setup_parent_authorized = true;
    setup_review_action(&reopened, 0);
    check(reopened.model.overlay == PTC_UI_OVERLAY_LAN_REMOTE &&
          ptc_ui_setup_next_option(&reopened.model) == PTC_UI_SETUP_OPTION_LAN_REMOTE &&
          !reopened.model.lan_enabled && !reopened.model.lan_boot2_enabled,
          "opening LAN overlay from review keeps default off and waits for explicit save or keep");
    handle_lan_remote_input(&reopened, HidNpadButton_B);
    check(reopened.model.overlay == PTC_UI_OVERLAY_NONE && reopened.model.view == PTC_UI_SETUP &&
          ptc_ui_setup_next_option(&reopened.model) == PTC_UI_SETUP_OPTION_LAN_REMOTE,
          "closing LAN overlay returns to supplemental review queue");
    setup_review_action(&reopened, 1);
    check(ptc_ui_setup_next_option(&reopened.model) < 0 && !reopened.model.setup_review_active &&
          !reopened.model.lan_enabled && !reopened.model.lan_boot2_enabled,
          "keeping default off completes LAN supplemental review without enabling autostart");
}

static void test_block_section_navigation(void)
{
    UiState ui = {0};
    ui.pending_bedtime_section = -1;
    ui.pending_parent_page = -1;
    select_bedtime_section(&ui, PTC_UI_BEDTIME_SCHEDULED);
    check(ui.model.last_bedtime_sub_section == PTC_UI_BEDTIME_SCHEDULED,
          "date tab is remembered for the night scene");
    ui.model.draft_bedtime_policy.enabled = true;
    select_bedtime_section(&ui, PTC_UI_BEDTIME_SCHOOL);
    check(ui.model.overlay == PTC_UI_OVERLAY_BEDTIME_LEAVE &&
          ui.model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED &&
          ui.pending_bedtime_section == PTC_UI_BEDTIME_SCHOOL,
          "switching scenes preserves the dirty night editor until confirmation");
    cancel_bedtime_navigation(&ui);
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED && ui.model.draft_bedtime_policy.enabled,
          "cancelling a switch retains the night draft");
    select_bedtime_section(&ui, PTC_UI_BEDTIME_SCHOOL);
    discard_bedtime_draft(&ui);
    ptc_ui_cancel_overlay(&ui.model);
    finish_bedtime_navigation(&ui);
    check(ui.model.bedtime_section == PTC_UI_BEDTIME_SCHOOL &&
          !ui.model.draft_bedtime_policy.enabled, "discard completes the pending switch");
    select_bedtime_section(&ui, ui.model.last_bedtime_sub_section);
    check(ui.model.bedtime_section == PTC_UI_BEDTIME_SCHEDULED,
          "switching back restores the last night sub-tab");
}

static void test_notification_environment_and_preview(void)
{
    static PtcMemStorage mem;
    UiState ui;
    init(&ui, &mem);
    PtcStorage *s = &mem.storage;
    const uint64_t now = (uint64_t)fixed_time * 1000;
    open_notification_preferences(&ui);
    ui.model.overlay_selection = PTC_UI_NOTIFICATION_PROBE;
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(ui.model.notification_checked &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PROBED_MISSING)),
          "environment check reports missing overlay and enables recheck");
    s->vtable->write_text_atomic(s, "sdmc:/switch/.overlays/playwise.ovl", "overlay sentinel");
    handle_notification_preferences_input(&ui, HidNpadButton_A);
    check(ui.model.notification_checked && ui.model.reason_overlay_installed &&
          !strcmp(ui.model.reason_test_message, ptc_ui_text(PTC_UI_T_NOTICE_PROBED_NEED_HIDE)),
          "recheck reads the changed environment without reopening the page");
    open_notification_preferences(&ui);
    check(!ui.model.notification_checked && !ui.model.reason_test_message[0],
          "a new visit starts with the initial check label");
    check(ui.model.reason_external_notifications == -1 && !ui.model.reason_detail_ready,
        "missing optional dependencies remain unknown without blocking setup");
    test_notification(&ui);
    check(!ui.notification_test.pending && !ui.waiting && ui.model.view == PTC_UI_SETUP,
        "unknown manager refuses publishing and leaves core setup available");
    s->vtable->write_text_atomic(s, "sdmc:/config/ultrahand/config.ini", "[ultrahand]\nnotifications=true\n");
    s->vtable->write_text_atomic(s, "sdmc:/config/ultrahand/overlays.ini", "[playwise.ovl]\nkey_combo=L+DDOWN\n");
    s->vtable->write_text_atomic(s, "sdmc:/switch/.overlays/playwise.ovl", "overlay sentinel");
    s->vtable->write_text_atomic(s, APP_ROOT "/handover/runtime-ready.json",
        "{\"profile\":\"release\",\"release_id\":\"host-setup-test\",\"boot_id\":\"0123456789abcdef\"}");
    PtcReasonDetail ready = {0};
    snprintf(ready.release, sizeof(ready.release), "%s", PLAYWISE_BUILD_RELEASE_ID);
    snprintf(ready.boot, sizeof(ready.boot), "0123456789abcdef");
    ready.ui_instance = 7; ready.issued_ms = now; ready.expires_ms = now + 1500;
    check(ptc_reason_detail_write(s, APP_ROOT, "ready", &ready), "write optional ready fixture");
    mem.fail_writes = true;
    probe_notification_environment(&ui);
    check(ui.model.reason_external_notifications == 1 && ui.model.reason_overlay_installed &&
        ui.model.reason_detail_ready && !strcmp(ui.model.reason_overlay_shortcut, "L＋↓") &&
        !ui.model.reason_notifications_enabled && !ui.waiting,
        "read-only environment probe works without writes or enabling hints");
    fixed_time += 2;
    probe_notification_environment(&ui);
    check(!ui.model.reason_detail_ready, "expired ready cannot claim current automatic details");
    fixed_time -= 2;
    mem.fail_writes = false;
    test_notification(&ui);
    check(ui.notification_test.pending && !ui.waiting && ui.model.view == PTC_UI_SETUP,
        "one explicit test publishes without restricting setup or enabling automatic hints");
    char published[1024], path[256];
    snprintf(path, sizeof(path), "%s", ui.notification_test.path);
    check(s->vtable->read_text(s, path, published, sizeof(published)) && strstr(published, "test-v1") &&
        strstr(published, "10000"), "test payload is explicitly labelled and bounded");
    check(!ptc_notification_test_send(&ui.notification_test, s, APP_ROOT, now + 1, 5, "test", "test"),
        "repeated presses cannot queue test notifications");
    ptc_notification_test_poll(&ui.notification_test, s, APP_ROOT, now + 1999);
    check(s->vtable->exists(s, path), "test retained only inside its pending window");
    ptc_notification_test_poll(&ui.notification_test, s, APP_ROOT, now + 2000);
    check(!s->vtable->exists(s, path) && !ui.notification_test.pending,
        "test expires without waiting for user confirmation or receiver");
    check(!ptc_notification_test_send(&ui.notification_test, s, APP_ROOT, now + 9999, 5, "test", "test"),
        "ten-second rate limit spans cleanup");
    mem.fail_renames = true;
    check(!ptc_notification_test_send(&ui.notification_test, s, APP_ROOT, now + 10000, 5, "test", "test"),
        "publish failure is reported without business requests");
    mem.fail_renames = false;
    PtcNotificationTest restarted = {0};
    check(ptc_notification_test_cleanup(&restarted, s, APP_ROOT) &&
        !s->vtable->exists(s, APP_ROOT "/support/notification-test-owned.json"),
        "new NRO recovers its own staged notification after interrupted publication");
    memset(&ui.notification_test, 0, sizeof(ui.notification_test));
    check(ptc_notification_test_send(&ui.notification_test, s, APP_ROOT, now + 20000, 6, "test", "test"),
        "independent new test fixture publishes");
    s->vtable->write_text_atomic(s, ui.notification_test.path, "changed by another writer");
    for (unsigned i = 0; i < 5; ++i)
        ptc_notification_test_poll(&ui.notification_test, s, APP_ROOT, now + 22000 + i * 10000);
    check(ui.notification_test.blocked && ui.notification_test.failures == 5 &&
        s->vtable->exists(s, ui.notification_test.path), "unknown bytes preserved with bounded cleanup failure budget");
    s->vtable->write_text_atomic(s, "sdmc:/config/ultrahand/config.ini",
        "[ultrahand]\nnotifications=true\n[ultrahand]\nother=true\n");
    probe_notification_environment(&ui);
    check(ui.model.reason_external_notifications == -1, "duplicate manager sections are ambiguous even with one value");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.view == PTC_UI_SETUP && !ui.waiting,
        "test failures never prevent returning to setup");
}

static void test_bedtime_legacy_optional_windows(void)
{
    static PtcMemStorage mem;
    UiState ui;
    init(&ui, &mem);
    mem.storage.vtable->write_text_atomic(&mem.storage, APP_ROOT "/rules.json",
        "{\"version\":2,\"bedtime_holiday_mode\":\"inherit\",\"bedtime_makeup_mode\":\"inherit\"}");
    load_rule_drafts(&ui);
    check(ui.model.bedtime_policy.holiday_rule.window.enabled &&
          ui.model.bedtime_policy.makeup_workday_rule.window.enabled,
          "legacy absent optional special window flags retain storage defaults");
    ui.model.draft_bedtime_policy = ui.model.bedtime_policy;
    ui.model.draft_bedtime_policy.week[1].start_minute = 1290;
    PtcBedtimePolicy merged = ptc_ui_bedtime_section_policy(&ui.model, PTC_UI_BEDTIME_WEEKLY);
    check(merged.holiday_rule.window.enabled && merged.makeup_workday_rule.window.enabled,
          "saving weekly legacy draft preserves unrelated special window flags");
    mem.storage.vtable->write_text_atomic(&mem.storage, APP_ROOT "/rules.json",
        "{\"version\":2,\"bedtime_holiday_mode\":\"inherit\",\"bedtime_makeup_mode\":\"inherit\","
        "\"bedtime_holiday_enabled\":false,\"bedtime_makeup_enabled\":false}");
    load_rule_drafts(&ui);
    check(!ui.model.bedtime_policy.holiday_rule.window.enabled &&
          !ui.model.bedtime_policy.makeup_workday_rule.window.enabled,
          "explicit false special window flags remain false instead of receiving defaults");
}

static void test_config_backup_ui(void)
{
    static PtcMemStorage mem; UiState ui; char stage[256], text[8192], path[320];
    init(&ui,&mem);
    check(ptc_companion_auth_set_pin(&ui.auth,"1234",fixed_time,switch_random,NULL) == PTC_AUTH_OK,"backup UI PIN");
    mem.storage.vtable->write_text_atomic(&mem.storage,APP_ROOT "/config.json","{\"version\":1,\"device_id\":\"kid\",\"theme\":\"light\"}");
    mem.storage.vtable->write_text_atomic(&mem.storage,APP_ROOT "/credentials.json","{\"version\":1,\"grant_secret\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}");
    mem.storage.vtable->write_text_atomic(&mem.storage,APP_ROOT "/rules.json",
        "{\"version\":1,\"week\":[{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},"
        "{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60},{\"mode\":\"limit\",\"minutes\":60}],\"today_override_day_index\":2}");
    ui.model.view = PTC_UI_PARENT; ui.model.parent_page = PTC_UI_PARENT_SUPPORT;
    ui.model.selected_index = 3; ui.model.day_index = 1; ui.model.status_loaded = true;
    ui.model.status_updated_at = fixed_time;
    check(ptc_config_stage_path(stage,sizeof(stage),APP_ROOT,"ui-backup") && ptc_config_stage_create(&mem.storage,APP_ROOT,stage,fixed_time) &&
        ptc_config_archive_save(&mem.storage,stage,APP_ROOT "/backups/config-backup.json"),"UI backup fixture");
    open_config_backup(&ui);
    check(ui.model.config_backup_tab == 0 && ui.model.overlay_selection == 13,
          "backup entry defaults to create tab and create action");
    config_backup_action(&ui,18);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP && !ui.waiting,
          "installation restore with no snapshot creates no confirmation or request");
    ui.model.setup_snapshot_available = true;
    config_backup_action(&ui,18);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM &&
          ui.model.operation == PTC_UI_OPERATION_RESTORE_INSTALL_SNAPSHOT && ui.model.confirm_hold_required,
          "installation restore opens the existing held confirmation");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP && !ui.waiting,
          "cancel installation restore returns to backup without submission");
    ui.model.recovery_active = true;
    config_backup_action(&ui,18);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP && !ui.waiting,
          "active recovery blocks installation restore action");
    ui.model.recovery_active = false;
    ui.model.overlay_selection = 13;
    check(ui.model.config_backup_ready && ui.model.config_groups == 507 && !ui.model.config_today_available,"ordinary defaults exclude expired today and security");
    config_backup_action(&ui,2); check(ui.model.config_groups == 507,"expired today cannot toggle");
    config_backup_action(&ui,11); check(ui.model.config_groups == 2043,"all selects available groups");
    config_backup_action(&ui,12); check(ui.model.config_groups == 0,"clear selection");
    config_backup_action(&ui,14); check(ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP && !ui.waiting,"empty import disabled");
    config_backup_action(&ui,8);
    ui.model.played_minutes_available = true; ui.model.played_minutes = 225;
    config_backup_preview(&ui);
    check(ui.model.config_groups == PTC_CONFIG_PREFS &&
        !strcmp(ui.model.config_preview, ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_NON_POLICY)) &&
        !ui.model.config_needs_confirmation, "preferences-only preview preserves rules even with consumed quota");
    pin_cursor=0; pin_values[0]="1234";
    request_config_restore(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && ui.model.confirm_hold_required,"import requires hold after current PIN");
    check(strstr(ui.model.overlay_body, ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_NON_POLICY)) != NULL,
        "preferences confirmation keeps the actual non-policy impact after PIN");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP && !ui.waiting,"cancel hold returns to backup without submission");
    ui.model.config_groups = PTC_CONFIG_WEEK;
    config_backup_preview(&ui);
    check(strstr(ui.model.config_preview, ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_RESTRICT)) != NULL,
        "restoring an exhausted real limit still warns of immediate restriction");
    ui.model.config_groups = PTC_CONFIG_PREFS;
    config_backup_preview(&ui);
    config_backup_action(&ui,9); pin_cursor=0; pin_values[0]="1234"; pin_values[1]="9999";
    request_config_restore(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_AUTH_ERROR && !ui.waiting,"incorrect source PIN cannot confirm import");
    close_auth_error(&ui, true);
    pin_cursor=0; pin_values[0]=pin_values[1]="1234";
    request_config_restore(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && ui.model.confirm_hold_required,"source PIN authorizes restore");
    ptc_ui_cancel_overlay(&ui.model);
    ui.model.recovery_active=true;
    request_config_restore(&ui); check(!ui.waiting && ui.model.overlay == PTC_UI_OVERLAY_CONFIG_BACKUP,"recovery blocks import");
    ui.model.recovery_active=false;
    submit_config_backup(&ui,true);
    snprintf(path,sizeof(path),APP_ROOT "/inbox/pending/%s.json",ui.active_request_id);
    PtcRequest request;
    check(mem.storage.vtable->read_text(&mem.storage,path,text,sizeof(text)) && ptc_request_parse(text,&request) == PTC_ERR_OK &&
        request.type == PTC_REQUEST_RESTORE_CONFIG_BACKUP && !strstr(text,"1234") && !strstr(text,"pin_hash") && !strstr(text,"theme"),"NRO submits only valid metadata IPC");
    ui.waiting=false; ui.model.waiting=false; config_backup_action(&ui,15);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.selected_index == 3,"backup back restores support card focus");

    snprintf(ui.active_request_id,sizeof(ui.active_request_id),"ui-create-failed");
    check(ptc_config_stage_path(stage,sizeof(stage),APP_ROOT,ui.active_request_id) &&
        ptc_config_stage_create(&mem.storage,APP_ROOT,stage,fixed_time),"failed save stage fixture");
    snprintf(path,sizeof(path),"%s/manifest.json",stage);
    snprintf(ui.model.result_type,sizeof(ui.model.result_type),"create_config_backup");
    snprintf(ui.model.result_status,sizeof(ui.model.result_status),"ok");
    mem.fail_write_path_contains_once="backups/config-backup.json";
    config_backup_result(&ui);
    check(!mem.storage.vtable->exists(&mem.storage,path) &&
        mem.storage.vtable->exists(&mem.storage,APP_ROOT "/backups/config-backup.json"),"failed save removes owned secret stage and retains backup");

    open_config_backup(&ui);
    ui.config_submitted_groups=PTC_CONFIG_PIN; ui.setup_parent_authorized=true;
    snprintf(ui.model.result_type,sizeof(ui.model.result_type),"restore_config_backup");
    check(ptc_config_stage_path(stage,sizeof(stage),APP_ROOT,ui.config_stage_id),"source PIN preview stage");
    snprintf(path,sizeof(path),"%s/manifest.json",stage);
    config_backup_result(&ui);
    check(ui.model.view == PTC_UI_CHILD && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
        !ui.setup_parent_authorized && !ui.config_stage_id[0] && !mem.storage.vtable->exists(&mem.storage,path),
        "PIN restore leaves parent session and cleans owned preview");
}

static unsigned navigation_reads, navigation_writes;
static const PtcStorageVTable *navigation_io;
static bool navigation_read(PtcStorage *storage, const char *path, char *out, size_t size)
{
    ++navigation_reads;
    return navigation_io->read_text(storage, path, out, size);
}
static bool navigation_write(PtcStorage *storage, const char *path, const char *text)
{
    ++navigation_writes;
    return navigation_io->write_text_atomic(storage, path, text);
}
static void navigation_fixture(UiState *ui, PtcMemStorage *mem)
{
    init(ui, mem);
    time_t now = (time_t)fixed_time;
    struct tm local;
    check(localtime_r(&now, &local) &&
        ptc_day_index_from_date((uint16_t)(local.tm_year + 1900), (uint8_t)(local.tm_mon + 1),
            (uint8_t)local.tm_mday, &ui->model.day_index), "navigation local date fixture");
    ui->model.status_loaded = true;
    ui->model.status_updated_at = fixed_time - 30;
    ui->model.view = PTC_UI_PARENT;
    ui->model.parent_page = PTC_UI_PARENT_TODAY;
    ui->model.setup_wizard_completed = true;
    strcpy(ui->model.setup_phase, "active");
    strcpy(ui->model.result_status, "ok");
}

static void tap_rect(UiState *ui, PtcUiRect rect)
{
    handle_touch(ui, rect.x + rect.w / 2, rect.y + rect.h / 2);
}

static int pending_requests(const PtcMemStorage *mem, const char *kind)
{
    int count = 0;
    for (int i = 0; i < PTC_MEM_STORAGE_MAX_FILES; ++i) {
        const PtcMemStorageFile *file = &mem->files[i];
        if (file->present && strstr(file->path, "/inbox/pending/") && strstr(file->text, kind)) ++count;
    }
    return count;
}

static void today_receipt(UiState *ui, const char *id, const char *type, int quota, int played, bool ok)
{
    PtcResultState state;
    char result[32768], path[320];
    ptc_result_state_default(&state, ui->model.day_index);
    state.forecast[0] = (PtcResultForecastDay){.day_index=state.day_index, .mode=PTC_RULE_MODE_LIMIT,
        .minutes=quota, .rule_source="weekly"};
    state.played_minutes_available = state.remaining_available = true;
    state.played_minutes = played;
    state.remaining_minutes = quota - played;
    state.usage_available = state.usage_supported = true;
    state.usage_ns = played * UINT64_C(60000000000);
    state.usage_captured_at = fixed_time;
    int rc = ok ? ptc_result_ok_json(result, sizeof(result), id, type, NULL, false, &state, fixed_time) :
        ptc_result_error_json(result, sizeof(result), id, type, NULL, false, PTC_ERR_BAD_REQUEST, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", id);
    PtcStorage *storage = ui->client.storage;
    check(!rc && storage->vtable->write_text_atomic(storage, path, result), "publish today receipt");
    poll_eden_ready_result(ui);
}

static void publish_week(UiState *ui, int tuesday, int wednesday)
{
    char json[512];
    snprintf(json, sizeof(json), "{\"version\":2,\"week\":["
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":%d},{\"mode\":\"limit\",\"minutes\":%d},"
        "{\"mode\":\"limit\",\"minutes\":120},{\"mode\":\"limit\",\"minutes\":120},"
        "{\"mode\":\"limit\",\"minutes\":120}]}", tuesday, wednesday);
    PtcStorage *storage = ui->client.storage;
    check(storage->vtable->write_text_atomic(storage, RULES_PATH, json), "P01 publish weekly readback");
}

static bool same_week(const PtcDayRule *a, const PtcDayRule *b)
{
    for (int i = 0; i < 7; ++i)
        if (a[i].mode != b[i].mode || a[i].minutes != b[i].minutes) return false;
    return true;
}

static void accept_stage5_dialog(UiState *ui, bool touch, bool accept)
{
    if (touch) {
        PtcUiRect rect = accept ? ptc_ui_confirm_rect(ui->model.overlay) : ptc_ui_cancel_rect(ui->model.overlay);
        tap_rect(ui, rect);
    } else {
        handle_overlay_input(ui, accept ? HidNpadButton_A : HidNpadButton_B);
    }
}

static void stage5_code_receipt(UiState *ui, const char *type, const PtcOfflineCodePreview *preview, PtcErrorCode error)
{
    PtcResultState state;
    char result[32768], path[320];
    ptc_result_state_default(&state, ui->model.day_index);
    state.limited_today = 1;
    state.unrestricted_today = 0;
    state.remaining_available = state.played_minutes_available = true;
    state.remaining_minutes = !preview && !error ? 25 : 20;
    state.played_minutes = 1415;
    int rc;
    if (error)
        rc = ptc_result_error_json(result, sizeof(result), ui->active_request_id, type,
                                  NULL, false, error, &state, fixed_time);
    else if (preview)
        rc = ptc_result_preview_ok_json(result, sizeof(result), ui->active_request_id, type,
                                       &state, preview, fixed_time);
    else
        rc = ptc_result_ok_json(result, sizeof(result), ui->active_request_id, type, NULL, false, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui->active_request_id);
    PtcStorage *storage = ui->client.storage;
    check(!rc && storage->vtable->write_text_atomic(storage, path, result), "S02 publish redemption fixture");
    poll_eden_ready_result(ui);
}

static void stage5_type_code(UiState *ui, bool touch)
{
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_OFFLINE_CODE, PTC_UI_OVERLAY_NONE, "", "", 8, 0, 0, 0);
    for (int i = 0; i < 8; ++i) {
        if (touch) {
            tap_rect(ui, ptc_ui_numpad_key_rect(i));
        } else {
            if (i && i % 3 == 0) handle_overlay_input(ui, HidNpadButton_Down);
            if (i) handle_overlay_input(ui, HidNpadButton_Right);
            handle_overlay_input(ui, HidNpadButton_A);
        }
    }
    check(strcmp(ui->model.numpad_text, "12345678") == 0, "S02 pad and touch enter the same eight digits");
    if (touch) tap_rect(ui, ptc_ui_confirm_rect(PTC_UI_OVERLAY_NUMPAD));
    else handle_overlay_input(ui, HidNpadButton_Plus);
}

static void test_stage5_redemption_requests(void)
{
    static PtcMemStorage mem;
    UiState ui;
    const PtcOfflineCodePreview capped = {.grant_minutes = 30, .remaining_after_available = true,
        .remaining_after_minutes = 25, .effective_add_minutes = 5, .capped = true};

    for (int scenario = 0; scenario < 4; ++scenario) {
        bool touch = scenario % 2 != 0;
        bool fail_write = scenario >= 2;
        navigation_fixture(&ui, &mem);
        ui.model.view = PTC_UI_CHILD;
        stage5_type_code(&ui, touch);
        check(ui.waiting && pending_requests(&mem, "\"type\":\"offline_code\"") == 0, "S02 typing submits preview only");
        stage5_code_receipt(&ui, "preview_offline_code", &capped, PTC_ERR_OK);
        check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && ui.model.code_preview_capped &&
              ui.model.code_effective_add_minutes == 5, "S02 preview distinguishes face value from capped increase");
        accept_stage5_dialog(&ui, touch, false);
        check(!ui.waiting && !ui.pending_redemption.request_id[0] &&
              pending_requests(&mem, "\"type\":\"offline_code\"") == 0, "S02 cancellation leaves no consumption request");

        stage5_type_code(&ui, touch);
        stage5_code_receipt(&ui, "preview_offline_code", &capped, PTC_ERR_OK);
        accept_stage5_dialog(&ui, touch, true);
        check(ui.waiting && ui.code_preview_recheck && pending_requests(&mem, "\"type\":\"offline_code\"") == 0,
              "S02 confirm waits for the second preview");
        stage5_code_receipt(&ui, "preview_offline_code", &capped, PTC_ERR_OK);
        char original[sizeof(ui.active_request_id)];
        snprintf(original, sizeof(original), "%s", ui.active_request_id);
        check(ui.waiting && strcmp(ui.active_request_id, ui.pending_redemption.request_id) == 0 &&
              pending_requests(&mem, "\"type\":\"offline_code\"") == 1, "S02 submits the redemption once");
        poll_eden_ready_result(&ui);
        check(ui.waiting && strcmp(ui.active_request_id, original) == 0 &&
              ui.model.overlay != PTC_UI_OVERLAY_CODE_RESULT, "S02 missing receipt keeps the original request pending");

        if (fail_write) {
            stage5_code_receipt(&ui, "offline_code", NULL, PTC_ERR_STORAGE_WRITE_FAILED);
            check(ui.model.view == PTC_UI_ERROR && !ui.model.code_actual_add_available && !ui.waiting &&
                  pending_requests(&mem, "\"type\":\"offline_code\"") == 1, "S02 write failure does not credit time or retry");
        } else {
            char ledger_line[PTC_REDEMPTION_HISTORY_LINE_SIZE];
            int n = snprintf(ledger_line, sizeof(ledger_line),
                "{\"version\":1,\"redeemed_at\":%lld,\"day_index\":%u,\"token_version\":2,"
                "\"grant_minutes\":30,\"effective_add_minutes\":5,"
                "\"remaining_after_available\":true,\"remaining_after_minutes\":25}\n",
                (long long)fixed_time, (unsigned int)ui.model.day_index);
            check(n > 0 && (size_t)n < sizeof(ledger_line) &&
                  mem.storage.vtable->write_text_atomic(&mem.storage, REDEMPTION_HISTORY_PATH, ledger_line),
                  "S02 seed matching redemption ledger");
            stage5_code_receipt(&ui, "offline_code", NULL, PTC_ERR_OK);
            check(ui.model.overlay == PTC_UI_OVERLAY_CODE_RESULT && !ui.model.code_result_failed &&
                  ui.model.code_actual_add_available && ui.model.code_actual_add_minutes == 5 &&
                  ui.model.remaining_minutes == 25, "S02 credited minutes use the matching ledger and final balance uses receipt");
            accept_stage5_dialog(&ui, touch, true);
            stage5_type_code(&ui, touch);
            stage5_code_receipt(&ui, "preview_offline_code", NULL, PTC_ERR_USED_TOKEN);
            check(!ui.waiting && ui.model.error_code == PTC_ERR_USED_TOKEN &&
                  pending_requests(&mem, "\"type\":\"offline_code\"") == 1, "S02 repeated code cannot submit another redemption");
        }
    }
}

static void check_stage5_pairing_cleared(const UiState *ui, const char *label)
{
    static const uint8_t empty_qr[sizeof(ui->model.qr_code)];
    static const char empty_url[sizeof(ui->model.pairing_url)];
    check(!ptc_ui_pairing_qr_visible(&ui->model) &&
          memcmp(ui->model.qr_code, empty_qr, sizeof(empty_qr)) == 0 &&
          memcmp(ui->model.pairing_url, empty_url, sizeof(empty_url)) == 0, label);
}

static void test_stage5_pairing_navigation(void)
{
    static PtcMemStorage mem;
    UiState ui;
    navigation_fixture(&ui, &mem);
    check(mem.storage.vtable->write_text_atomic(&mem.storage, CONFIG_PATH, "{\"device_id\":\"fixture-device\"}") &&
          mem.storage.vtable->write_text_atomic(&mem.storage, CREDENTIALS_PATH,
              "{\"grant_secret\":\"fixture-secret-for-pairing-tests-012345\"}"), "S03 paired device fixture");
    ui.model.parent_page = PTC_UI_PARENT_GRANT;
    ui.model.selected_index = 5;
    handle_parent_page_input(&ui, HidNpadButton_A);
    check(ptc_ui_pairing_qr_visible(&ui.model), "S03 pad reveals QR");
    tap_rect(&ui, ptc_ui_grant_hub_mode_rect(1));
    check_stage5_pairing_cleared(&ui, "S03 file tab scrubs all QR and pairing URL bytes");
    mem.fail_write_path_contains_once = "parent-import.json";
    tap_rect(&ui, ptc_ui_qr_export_rect());
    check(ui.model.overlay == PTC_UI_OVERLAY_PARENT_EXPORT_RESULT && !ui.model.parent_export_succeeded &&
          !ui.model.parent_export_html_written &&
          strcmp(ui.model.message, ptc_ui_text(PTC_UI_T_FAILED_TO_WRITE_TO_THE_SD_CARD)) == 0,
          "S03 export failure identifies SD write and reports no success");
    accept_stage5_dialog(&ui, true, false);
    check(ui.model.selected_index == 5 && ui.model.grant_hub_mode == 1, "I01 export closes to the file action");

    tap_rect(&ui, ptc_ui_grant_hub_mode_rect(0));
    check_stage5_pairing_cleared(&ui, "S03 returning to scan requires deliberate reveal");
    tap_rect(&ui, ptc_ui_qr_code_rect());
    check(ptc_ui_pairing_qr_visible(&ui.model), "S03 touch reveals QR");
    handle_parent_page_input(&ui, HidNpadButton_L);
    check_stage5_pairing_cleared(&ui, "S03 page-tab switch clears sensitive QR and URL");
    tap_rect(&ui, ptc_ui_parent_tab_rect(PTC_UI_PARENT_GRANT));
    check(ui.model.parent_page == PTC_UI_PARENT_GRANT, "S03 returned to pairing page");
    if (ui.waiting) today_receipt(&ui, ui.active_request_id, "status", 120, 69, true);
    ui.model.setup_options_loaded = false;
    check_stage5_pairing_cleared(&ui, "S03 re-entry via page tab is masked");
    tap_rect(&ui, ptc_ui_qr_reveal_rect());
    check(ptc_ui_pairing_qr_visible(&ui.model), "S03 QR revealed before leaving parent area");
    handle_parent_page_input(&ui, HidNpadButton_B);
    check(ui.model.view == PTC_UI_CHILD, "S03 B returns to child");
    check_stage5_pairing_cleared(&ui, "S03 leaving parent discards all QR and URL bytes");
}

static void test_weekly_page_contract(void)
{
    static PtcMemStorage mem;
    UiState ui;
    PtcUiModel *m = &ui.model;
    navigation_fixture(&ui, &mem);
    publish_week(&ui, 120, 90);
    load_rule_drafts(&ui);
    m->parent_page = PTC_UI_PARENT_PLAN;
    m->plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    PtcDayRule original[7];
    memcpy(original, m->current_week, sizeof(original));
    tap_rect(&ui, ptc_ui_weekly_day_rect(1));
    check(m->editor_index == 2 && !m->weekly_dirty && m->overlay == PTC_UI_OVERLAY_NONE,
          "P01 tap selects Tuesday without editing");
    tap_rect(&ui, ptc_ui_weekly_step_rect(1));
    tap_rect(&ui, ptc_ui_weekly_day_rect(2));
    tap_rect(&ui, ptc_ui_weekly_preset_rect(1));
    tap_rect(&ui, ptc_ui_weekly_day_rect(1));
    handle_weekly_page_input(&ui, HidNpadButton_Down);
    handle_weekly_page_input(&ui, HidNpadButton_Y);
    check(ui.waiting, "P01 refresh submitted");
    today_receipt(&ui, ui.active_request_id, "status", 120, 69, true);
    handle_weekly_page_input(&ui, HidNpadButton_B);
    check(m->overlay == PTC_UI_OVERLAY_WEEKLY_LEAVE, "P01 back asks about entire draft");
    handle_overlay_input(&ui, HidNpadButton_B);
    check(m->weekly_dirty && m->editor_index == 2 && m->selected_index == 1 &&
          m->draft_week[2].minutes == 135 && m->draft_week[3].minutes == 60 &&
          ptc_ui_day_rule_effectively_changed(m->current_week[2], m->draft_week[2]) &&
          ptc_ui_day_rule_effectively_changed(m->current_week[3], m->draft_week[3]) &&
          m->overlay == PTC_UI_OVERLAY_NONE,
          "P01 refresh and cancelled leave preserve both markers and cancel navigation");
    check(!ui.pending_leave_parent && ui.pending_parent_page < 0, "P01 B cancels pending navigation");
    handle_weekly_page_input(&ui, HidNpadButton_ZL);
    check(m->weekly_dirty, "P01 ZL no longer silently discards weekly draft");
    tap_rect(&ui, ptc_ui_weekly_discard_rect());
    check(!m->weekly_dirty && same_week(original, m->draft_week), "P01 discard button abandons both days");
    tap_rect(&ui, ptc_ui_weekly_step_rect(1));
    handle_weekly_page_input(&ui, HidNpadButton_X);
    check(m->draft_week[2].mode == PTC_RULE_MODE_UNLIMITED && m->draft_week[2].minutes == 135,
          "P02 unlimited keeps minutes");
    handle_weekly_page_input(&ui, HidNpadButton_X);
    check(m->draft_week[2].mode == PTC_RULE_MODE_LIMIT && m->draft_week[2].minutes == 135,
          "P02 limit restores minutes");
    handle_weekly_page_input(&ui, HidNpadButton_B);
    tap_rect(&ui, ptc_ui_cancel_rect(m->overlay));
    check(m->overlay == PTC_UI_OVERLAY_NONE && m->weekly_dirty, "I01 touch cancels weekly leave");
    handle_weekly_page_input(&ui, HidNpadButton_Plus);
    check(!ui.pending_leave_parent && ui.pending_parent_page < 0, "P01 page save cannot reuse touch-cancelled leave");
    check(ui.waiting && m->weekly_dirty && pending_requests(&mem, "set_weekly_template") == 1,
          "P01 normal save retains draft until readback");
    today_receipt(&ui, ui.active_request_id, "set_weekly_template", 120, 69, false);
    check(!ui.waiting && m->weekly_dirty && m->draft_week[2].minutes == 135 &&
          m->current_week[2].minutes == 120 && m->editor_index == 2 && m->selected_index == 4 &&
          m->plan_page == PTC_UI_PLAN_PAGE_WEEKLY && m->view == PTC_UI_PARENT,
          "P04 failed save preserves Tuesday and save focus");
    handle_weekly_page_input(&ui, HidNpadButton_Plus);
    check(ui.waiting && pending_requests(&mem, "set_weekly_template") == 2, "P01 explicit retry");
    publish_week(&ui, 135, 90);
    today_receipt(&ui, ui.active_request_id, "set_weekly_template", 120, 69, true);
    original[2].minutes = 135;
    check(!m->weekly_dirty && same_week(original, m->draft_week) &&
          same_week(original, m->current_week) && m->plan_page == PTC_UI_PLAN_PAGE_WEEKLY,
          "P01 readback changes Tuesday alone and stays in editor");

    int today = ptc_weekday_from_day_index(m->day_index);
    tap_rect(&ui, ptc_ui_weekly_day_rect((today + 6) % 7));
    tap_rect(&ui, ptc_ui_weekly_preset_rect(1));
    handle_weekly_page_input(&ui, HidNpadButton_Plus);
    check(m->overlay == PTC_UI_OVERLAY_CONFIRM && m->operation == PTC_UI_OPERATION_SAVE_WEEKLY &&
          m->confirm_hold_required && !ui.waiting, "P04 exhausted quota requires hold");
    handle_overlay_input(&ui, HidNpadButton_B);
    tap_rect(&ui, ptc_ui_weekly_preset_rect(2));
    m->played_minutes_available = false;
    handle_weekly_page_input(&ui, HidNpadButton_Plus);
    check(m->overlay == PTC_UI_OVERLAY_CONFIRM && m->confirm_hold_required && !ui.waiting,
          "P04 unknown usage requires hold");
    handle_overlay_input(&ui, HidNpadButton_B);
    tap_rect(&ui, ptc_ui_weekly_day_rect(1));
    tap_rect(&ui, ptc_ui_weekly_bulk_rect());
    tap_rect(&ui, ptc_ui_weekly_bulk_target_rect(1));
    PtcUiRect save = ptc_ui_weekly_save_rect();
    handle_touch(&ui, save.x + save.w - 1, save.y + save.h / 2);
    check(m->overlay == PTC_UI_OVERLAY_WEEKLY_BULK && m->overlay_selection == 1 && !ui.waiting,
          "I01 bulk modal blocks the underlying save button");
    handle_overlay_input(&ui, HidNpadButton_A);
    check(m->draft_week[6].minutes == 135 && m->draft_week[0].minutes == 135 &&
          m->editor_index == 2 && m->weekly_dirty, "P04 copy Tuesday to weekend draft");
    tap_rect(&ui, ptc_ui_weekly_bulk_rect());
    check(m->overlay == PTC_UI_OVERLAY_WEEKLY_BULK && m->overlay_selection == 0, "P04 weekday bulk armed");
    PtcStorage *storage = ui.client.storage;
    check(storage->vtable->write_text_atomic(storage, APP_ROOT "/flags/disable.flag", "test"),
          "P04 disable while bulk is open");
    handle_overlay_input(&ui, HidNpadButton_A);
    check(m->disable_flag_present && m->draft_week[3].minutes == 90 && m->weekly_dirty,
          "P04 disable before bulk confirm blocks copying to weekdays");
    if (m->overlay != PTC_UI_OVERLAY_NONE) handle_overlay_input(&ui, HidNpadButton_B);
    tap_rect(&ui, ptc_ui_weekly_day_rect(2));
    tap_rect(&ui, ptc_ui_weekly_preset_rect(4));
    handle_weekly_page_input(&ui, HidNpadButton_X);
    handle_weekly_page_input(&ui, HidNpadButton_Plus);
    check(m->editor_index == 3 && m->draft_week[3].minutes == 90 && m->draft_week[3].mode == PTC_RULE_MODE_LIMIT &&
          !ui.waiting && pending_requests(&mem, "set_weekly_template") == 2, "P04 inspect only while disabled");
    handle_weekly_page_input(&ui, HidNpadButton_ZL);
    check(m->weekly_dirty, "P04 ZL does not silently discard while read-only");
    tap_rect(&ui, ptc_ui_weekly_discard_rect());
    check(!m->weekly_dirty && same_week(original, m->draft_week), "P04 read-only discard button");
}

static void select_quick_add(UiState *ui, PtcMemStorage *mem, int option)
{
    navigation_fixture(ui, mem);
    for (int i = 0; i < PTC_UI_SETUP_OPTION_COUNT; ++i)
        ui->model.setup_option_versions[i] = ptc_ui_setup_option_revision(i);
    ui->model.selected_index = 1;
    if (option == 1) {
        handle_parent_page_input(ui, HidNpadButton_Right);
        handle_parent_page_input(ui, HidNpadButton_A);
    } else tap_rect(ui, ptc_ui_today_quick_add_rect(option));
    check(ui->waiting && ui->model.quick_add_refresh_pending && ui->pending_quick_add_option == option &&
        !strcmp(ui->active_request_id, ui->quick_add_status_id) && ui->model.overlay == PTC_UI_OVERLAY_NONE &&
        pending_requests(mem, "status") == 1, "A01 selection refreshes before opening a dialog");
    handle_parent_page_input(ui, HidNpadButton_A);
    tap_rect(ui, ptc_ui_today_quick_add_rect((option + 1) % 4));
    check(ui->pending_quick_add_option == option && pending_requests(mem, "") == 1,
        "A03 overlapping input cannot replace the selection or enqueue again");
}

static void test_today_add_inputs(void)
{
    static UiState ui;
    static PtcMemStorage mem;
    PtcUiModel *m = &ui.model;
    const int balances[] = {66, 81, 111};
    for (int i = 0; i < 3; ++i) {
        select_quick_add(&ui, &mem, i);
        today_receipt(&ui, ui.active_request_id, "status", 120, 69, true);
        check(!ui.waiting && !m->quick_add_refresh_pending && m->overlay == PTC_UI_OVERLAY_CONFIRM &&
            m->operation == PTC_UI_OPERATION_ADD_TODAY_MINUTES && m->draft_minutes == ptc_ui_quick_add_option_minutes(i) &&
            ptc_ui_preview_remaining_minutes(m) == balances[i], "A01 fresh preset opens the C01 confirmation");
        tap_rect(&ui, ptc_ui_today_quick_add_rect((i + 1) % 4));
        check(m->overlay == PTC_UI_OVERLAY_CONFIRM && m->today_quick_add_option == i && !ui.waiting,
            "I01 confirmation shields the quick row");
        handle_overlay_input(&ui, HidNpadButton_B);
        check(m->overlay == PTC_UI_OVERLAY_NONE && m->selected_index == 1 && m->today_quick_add_option == i &&
            pending_requests(&mem, "") == 1, "I01 cancel restores the preset without a control request");
    }
    const int values[] = {0, 1, 120, 121};
    for (int i = 0; i < 4; ++i) {
        select_quick_add(&ui, &mem, 3);
        today_receipt(&ui, ui.active_request_id, "status", 120, 69, true);
        check(m->overlay == PTC_UI_OVERLAY_MINUTE_EDITOR && m->numpad_minimum == 1 &&
            m->numpad_maximum == 120, "A01 custom duration bounds");
        /* Raw fields avoid the preset setter's range clamp. */
        strcpy(m->duration_hours_text, values[i] >= 120 ? "2" : "0");
        strcpy(m->duration_minutes_text, values[i] % 60 ? "1" : "0");
        handle_overlay_input(&ui, HidNpadButton_Plus);
        if (i == 1 || i == 2) {
            check(m->overlay == PTC_UI_OVERLAY_CONFIRM && m->draft_minutes == values[i], "A01 valid custom");
            handle_overlay_input(&ui, HidNpadButton_B);
        }
        check(!ui.waiting && m->overlay == PTC_UI_OVERLAY_NONE && m->today_quick_add_option == 3 &&
            pending_requests(&mem, "") == 1, "A01 invalid or cancelled custom never writes");
    }
    select_quick_add(&ui, &mem, 0);
    today_receipt(&ui, ui.active_request_id, "status", 1435, 60, true);
    char expected[192];
    snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_TODAY_ADD_RESULT), 5, 1440u, 1380);
    check(m->overlay == PTC_UI_OVERLAY_CONFIRM && !strcmp(m->overlay_body, expected),
        "A02 capped confirmation shows +5, 1440 total and 1380 left");
    handle_overlay_input(&ui, HidNpadButton_A);
    handle_overlay_input(&ui, HidNpadButton_A);
    check(ui.quota_recheck_pending && pending_requests(&mem, "status") == 2, "A03 one recheck");
    today_receipt(&ui, ui.active_request_id, "status", 1435, 61, true);
    check(!ui.waiting && m->overlay == PTC_UI_OVERLAY_CONFIRM && pending_requests(&mem, "") == 2,
        "A03 changed balance requires reconfirmation");
    handle_overlay_input(&ui, HidNpadButton_A);
    today_receipt(&ui, ui.active_request_id, "status", 1435, 61, true);
    char id[80];
    snprintf(id, sizeof(id), "%s", ui.active_request_id);
    handle_parent_page_input(&ui, HidNpadButton_A);
    tap_rect(&ui, ptc_ui_today_quick_add_rect(0));
    check(ui.waiting && ui.quick_add_submitted && !strcmp(ui.active_request_id, id) &&
        pending_requests(&mem, "add_today_minutes") == 1, "A03 only one write, original ID retained");
    monotonic_offset_ms += REQUEST_TIMEOUT_MS + 1;
    poll_result(&ui, false);
    check(ui.waiting && ui.quick_add_submitted && !strcmp(ui.active_request_id, id) &&
        !strcmp(m->message, ptc_ui_text(PTC_UI_T_TODAY_ADD_UNKNOWN)) &&
        pending_requests(&mem, "add_today_minutes") == 1, "A03 unknown outcome keeps polling only the original ID");
    today_receipt(&ui, id, "add_today_minutes", 1440, 61, true);
    monotonic_offset_ms -= REQUEST_TIMEOUT_MS + 1;
    check(!ui.waiting && !ui.quick_add_submitted && m->forecast[0].minutes == 1440,
        "A03 original write receipt completes the action");
    for (int i = 0; i < 3; ++i) {
        navigation_fixture(&ui, &mem);
        m->daily_buffer_minutes = i ? 10 : 0;
        m->daily_buffer_claimed = i == 2;
        m->daily_buffer_available = i == 1;
        m->selected_index = 5;
        handle_parent_page_input(&ui, HidNpadButton_A);
        tap_rect(&ui, ptc_ui_today_card_rect(5));
        check(!ui.waiting && !pending_requests(&mem, "") && m->message[0] && m->daily_buffer_claimed == (i == 2),
            "A04 disabled, available and claimed parent buffer are read-only");
    }
}

static void test_quick_add_invalidation(void)
{
    static UiState ui;
    static PtcMemStorage mem;
    enum { FAILED, LEAVE, TAB, DAY_CHANGE, WRONG_TYPE };
    for (int scenario = FAILED; scenario <= WRONG_TYPE; ++scenario) {
        select_quick_add(&ui, &mem, 1);
        char id[80];
        snprintf(id, sizeof(id), "%s", ui.active_request_id);
        if (scenario == LEAVE) {
            handle_parent_page_input(&ui, HidNpadButton_B);
            check(ui.model.view == PTC_UI_CHILD && !ui.waiting && !ui.model.quick_add_refresh_pending &&
                !strcmp(ui.model.result_status, "ok") && pending_requests(&mem, "status") == 1,
                "A03 B cancels the precheck and returns to the child page without refreshing again");
        } else if (scenario == TAB) {
            tap_rect(&ui, ptc_ui_parent_tab_rect(1));
            check(ui.model.parent_page == PTC_UI_PARENT_PLAN && !ui.model.quick_add_refresh_pending, "A03 tab detaches");
        } else if (scenario == DAY_CHANGE) fixed_time += 86400;
        today_receipt(&ui, id, scenario == WRONG_TYPE ? "set_today_limit" : "status", 120, 69, scenario != FAILED);
        if (scenario == DAY_CHANGE) fixed_time -= 86400;
        check(!ui.model.quick_add_refresh_pending && ui.pending_today_action == -1 &&
            ui.pending_quick_add_option == -1 && !ui.quick_add_status_id[0] &&
            ui.model.overlay == PTC_UI_OVERLAY_NONE, "A03 failure, late, mismatched or cross-day receipt clears intent");
        ui.model.view = PTC_UI_PARENT;
        ui.model.parent_page = PTC_UI_PARENT_TODAY;
        submit_status(&ui);
        check(ui.waiting && strcmp(id, ui.active_request_id), "A03 independent status has a new ID");
        today_receipt(&ui, ui.active_request_id, "status", 120, 69, true);
        check(!ui.waiting && !ui.model.quick_add_refresh_pending && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
            !pending_requests(&mem, "add_today_minutes"), "A03 later refresh cannot revive discarded selection");
    }
}

static void test_quick_add_cancel_status_reuse(void)
{
    static UiState ui;
    static PtcMemStorage mem;
    const char *const previous_statuses[] = {"ok", "error", ""};
    for (size_t i = 0; i < sizeof(previous_statuses) / sizeof(previous_statuses[0]); ++i) {
        const char *previous_status = previous_statuses[i];
        navigation_fixture(&ui, &mem);
        strcpy(ui.model.result_status, previous_status);
        int64_t captured = ui.model.status_updated_at;
        tap_rect(&ui, ptc_ui_today_quick_add_rect(1));
        check(ui.waiting && ui.model.quick_add_refresh_pending && ui.active_request_id[0] &&
            !ui.model.result_status[0] && pending_requests(&mem, "status") == 1,
            "quick add submits one precheck and temporarily clears the prior status");
        ui.model.waiting = ui.waiting;
        char canceled_id[sizeof(ui.active_request_id)];
        snprintf(canceled_id, sizeof(canceled_id), "%s", ui.active_request_id);

        cancel_today_precheck(&ui);
        check(!ui.waiting && !ui.model.waiting && ui.transport.active == PTC_TRANSPORT_NONE &&
            !ui.active_request_id[0] && !ui.model.quick_add_refresh_pending && ui.pending_today_action == -1 &&
            ui.pending_quick_add_option == -1 && !ui.quick_add_status_id[0] && !ui.quick_add_prev_result_status[0],
            "quick add cancellation clears the active request and pending intent");
        check(!strcmp(ui.model.result_status, previous_status) && !ui.model.message[0],
            "quick add cancellation restores the exact prior status and clears the waiting message");

        today_receipt(&ui, canceled_id, "status", 120, 69, true);
        poll_result(&ui, false);
        check(!ui.waiting && ui.model.overlay == PTC_UI_OVERLAY_NONE &&
            ui.model.operation == PTC_UI_OPERATION_NONE && ui.model.status_updated_at == captured &&
            !strcmp(ui.model.result_status, previous_status) && pending_requests(&mem, "") == 1,
            "late precheck receipt neither applies state nor opens confirmation or submits another request");

        refresh_status_on_navigation(&ui);
        if (!strcmp(previous_status, "ok")) {
            check(!ui.waiting && !ui.active_request_id[0] && !strcmp(ui.model.result_status, "ok") &&
                pending_requests(&mem, "status") == 1, "navigation reuses the restored fresh successful status");
        } else {
            check(ui.waiting && strcmp(ui.active_request_id, canceled_id) && pending_requests(&mem, "status") == 2,
                "navigation requests fresh status after restoring an error or empty status");
        }
    }
}

static void test_child_action_inputs(void)
{
    static UiState ui;
    static PtcMemStorage mem;
    PtcUiRect buffer = ptc_ui_child_buffer_rect();
    for (int route = 0; route < 3; ++route) {
        for (int scenario = 0; scenario < 15; ++scenario) {
            navigation_fixture(&ui, &mem);
            PtcUiModel *m = &ui.model;
            m->view = PTC_UI_CHILD;
            m->status_updated_at = fixed_time - 120;
            m->forecast_available = true;
            m->forecast[0] = (PtcResultForecastDay){.day_index=m->day_index, .mode=PTC_RULE_MODE_LIMIT, .minutes=120};
            m->daily_buffer_available = true;
            m->daily_buffer_minutes = 10;
            m->child_actions_focused = true;
            m->child_action_focus = 1;
            switch (scenario) {
            case 1: --m->status_updated_at; break;
            case 2: --m->day_index; --m->forecast[0].day_index; break;
            case 3: m->home_details_refresh_failed = true; break;
            case 4: m->waiting = true; break;
            case 5: m->status_loaded = false; break;
            case 6: m->recovery_active = true; break;
            case 7: m->apply_pending_confirmation = true; break;
            case 8: m->disable_flag_present = true; break;
            case 9: m->daily_buffer_available = false; break;
            case 10: m->daily_buffer_claimed = true; break;
            case 11: m->temporary_unlocked = true; break;
            case 12: m->dock_restriction_active = true; break;
            case 13: m->quota_refresh_failed = true; break;
            case 14: m->daily_buffer_minutes = 0; break;
            }
            if (route == 2) {
                PtcUiHit hit = ptc_ui_hit_test(m, buffer.x + buffer.w / 2, buffer.y + buffer.h / 2);
                handle_child_hit(&ui, hit);
            } else handle_child_page_input(&ui, route ? HidNpadButton_A : HidNpadButton_X, false, false);
            if (scenario) {
                check(!ui.waiting && !ui.active_request_id[0], "C06 invalid X / focused A / touch never submits");
                continue;
            }
            char path[320], json[1024], id[80];
            snprintf(id, sizeof(id), "%s", ui.active_request_id);
            snprintf(path, sizeof(path), APP_ROOT "/inbox/pending/%s.json", id);
            check(ui.waiting && id[0] && mem.storage.vtable->read_text(&mem.storage, path, json, sizeof(json)) &&
                strstr(json, "claim_daily_buffer"), "C06 inclusive 120 seconds enqueues a buffer request");
            handle_child_page_input(&ui, HidNpadButton_X, false, false);
            check(!strcmp(ui.active_request_id, id), "C06 transport waiting blocks a second claim before model sync");
        }
    }
    navigation_fixture(&ui, &mem);
    ui.model.view = PTC_UI_CHILD;
    code_opens = 0;
    check(handle_child_page_input(&ui, HidNpadButton_A | HidNpadButton_B, true, true) &&
        !code_opens && !pin_opens && !ui.waiting, "I01 custom chord wins over A, B and minus");
    handle_child_page_input(&ui, HidNpadButton_A, false, false);
    check(code_opens == 1, "I01 default A opens code input");
    ui.model.forecast_available = true;
    ui.model.forecast[1].day_index = ui.model.day_index + 1;
    ui.model.child_forecast_focus = 2;
    handle_child_page_input(&ui, HidNpadButton_A, false, false);
    check(code_opens == 1 && ui.model.child_forecast_focus == 2, "I01 focused date A stays on date");
    handle_child_page_input(&ui, HidNpadButton_Plus, false, false);
    check(ui.model.overlay == PTC_UI_OVERLAY_HOME_DETAILS && ui.model.view == PTC_UI_CHILD, "I01 + is read only");
    handle_child_page_input(&ui, HidNpadButton_A, false, false);
    check(code_opens == 1 && !ui.waiting, "I01 details suppress background activation");
    ptc_ui_home_details_back(&ui.model);
    for (int i = 0; i < 2; ++i) {
        handle_child_page_input(&ui, i ? HidNpadButton_ZR : HidNpadButton_ZL, false, false);
        check(ui.model.overlay == PTC_UI_OVERLAY_NONE, "I01 child shoulders no longer open language");
    }
    /* Verify Grant Hub ZL/ZR switches One-Time <-> Recurring Codes */
    ui.model.view = PTC_UI_PARENT;
    ui.model.parent_page = PTC_UI_PARENT_GRANT;
    ui.model.parent_footer_focused = false;
    ui.model.header_language_focused = false;
    ui.model.grant_hub_mode = 0;
    ui.model.grant_last_onetime_mode = 2;
    handle_parent_page_input(&ui, HidNpadButton_ZR);
    check(ui.model.grant_hub_mode == 3 && ui.model.overlay == PTC_UI_OVERLAY_NONE,
          "Grant Hub ZR switches to recurring codes without opening language");
    handle_parent_page_input(&ui, HidNpadButton_ZL);
    check(ui.model.grant_hub_mode == 2 && ui.model.overlay == PTC_UI_OVERLAY_NONE,
          "Grant Hub ZL returns to last one-time mode without opening language");
    ui.model.view = PTC_UI_CHILD;
    check(!handle_child_page_input(&ui, HidNpadButton_B, false, false), "I01 B exits");
    handle_child_page_input(&ui, HidNpadButton_Y, false, false);
    check(ui.waiting && ui.active_request_id[0], "I01 Y refreshes");
    PtcResultState state;
    ptc_result_state_default(&state, ui.model.day_index);
    state.forecast[0] = (PtcResultForecastDay){.day_index=state.day_index, .mode=PTC_RULE_MODE_LIMIT,
        .minutes=120, .rule_source="weekly"};
    state.daily_buffer_available = true;
    state.daily_buffer_minutes = 10;
    state.daily_buffer_reason = "available";
    char result[32768], path[320];
    check(ptc_result_ok_json(result, sizeof(result), ui.active_request_id, "status", NULL, false, &state, fixed_time) == 0,
        "C06 generate fresh eligibility");
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    check(mem.storage.vtable->write_text_atomic(&mem.storage, path, result), "C06 publish status receipt");
    poll_eden_ready_result(&ui);
    check(!ui.waiting && ui.model.daily_buffer_available, "C06 refresh does not auto-claim");
    handle_child_page_input(&ui, HidNpadButton_X, false, false);
    check(ui.waiting, "C06 explicit new X can claim after a successful refresh");
    navigation_fixture(&ui, &mem);
    ui.model.view = PTC_UI_CHILD;
    check(ptc_companion_auth_set_pin(&ui.auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK,
        "I01 parent PIN fixture");
    pin_values[0] = "1234";
    handle_child_page_input(&ui, 0, false, true);
    check(pin_opens == 1 && ui.model.view == PTC_UI_PARENT, "I01 minus release verifies parent PIN");
}

static void test_navigation_status_reuse(void)
{
    static PtcMemStorage mem;
    UiState ui;
    navigation_fixture(&ui, &mem);
    navigation_io = mem.storage.vtable;
    PtcStorageVTable counted = *navigation_io;
    counted.read_text = navigation_read;
    counted.write_text_atomic = navigation_write;
    mem.storage.vtable = &counted;
    navigation_reads = navigation_writes = 0;
    int64_t captured = ui.model.status_updated_at;
    for (int i = 0; i < 50; ++i) {
        ui.model.view = PTC_UI_PARENT;
        request_parent_navigation(&ui, PTC_UI_PARENT_PLAN, false);
        request_parent_navigation(&ui, PTC_UI_PARENT_TODAY, false);
        request_parent_navigation(&ui, -1, true);
        enter_child_area(&ui);
    }
    check(!ui.waiting && !navigation_reads && !navigation_writes &&
        ui.model.status_updated_at == captured && !ui.active_request_id[0],
        "50 page round trips reuse the dated snapshot without file I/O or status requests");
    printf("NRO navigation: 50 round trips, reads=%u, writes=%u, status requests=0\n",
        navigation_reads, navigation_writes);
    ui.model.status_updated_at = fixed_time - 120;
    refresh_status_on_navigation(&ui);
    check(!ui.waiting, "navigation includes the existing 120 second freshness boundary");
    submit_status(&ui);
    check(ui.waiting && navigation_writes > 0, "explicit refresh bypasses a reusable navigation snapshot");
    char pending[80]; snprintf(pending, sizeof(pending), "%s", ui.active_request_id);
    unsigned writes = navigation_writes;
    refresh_status_on_navigation(&ui);
    check(!strcmp(pending, ui.active_request_id) && writes == navigation_writes,
        "navigation does not replace or duplicate an in-flight request");

    for (int scenario = 0; scenario < 8; ++scenario) {
        navigation_fixture(&ui, &mem);
        switch (scenario) {
        case 0: ui.model.status_loaded = false; break;
        case 1: ui.model.status_updated_at = fixed_time - 121; break;
        case 2: ui.model.status_updated_at = fixed_time + 1; break;
        case 3: --ui.model.day_index; break;
        case 4: ui.model.error_code = PTC_ERR_PCTL_READ_FAILED; break;
        case 5: strcpy(ui.model.result_status, "error"); break;
        case 6: ui.model.home_details_refresh_failed = true; break;
        case 7:
            ui.model.usage_present = ui.model.played_minutes_available = true;
            ui.model.usage_captured_at = fixed_time - 121;
            break;
        }
        refresh_status_on_navigation(&ui);
        check(ui.waiting, "missing, stale, failed, cross-day or reversed-clock data requests fresh status");
    }
    navigation_fixture(&ui, &mem);
    ui.status_refresh_pending = true;
    ui.status_refresh_origin = PTC_UI_STATUS_FOCUS;
    refresh_status_on_navigation(&ui);
    check(!ui.waiting && ui.status_refresh_pending, "navigation leaves focus refresh to its original owner");
    trigger_resume_status_refresh(&ui, NULL);
    check(ui.waiting && !ui.status_refresh_pending, "focus refresh still submits with fresh cached data");

    navigation_fixture(&ui, &mem);
    ui.recovering_redemption = true;
    ui.model.status_loaded = false;
    refresh_status_on_navigation(&ui);
    check(!ui.waiting, "navigation does not interrupt unresolved redemption recovery");

    navigation_fixture(&ui, &mem);
    ui.model.status_updated_at = fixed_time - 121;
    mem.fail_writes = true;
    refresh_status_on_navigation(&ui);
    check(!ui.waiting && !strcmp(ui.model.result_status, "error"), "failed refresh submission remains a failure");
    mem.fail_writes = false;
    refresh_status_on_navigation(&ui);
    check(ui.waiting, "next navigation retries fresh status after a submission failure");

    navigation_fixture(&ui, &mem);
    check(ptc_companion_auth_set_pin(&ui.auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK,
        "navigation authentication fixture");
    ui.model.view = PTC_UI_CHILD;
    pin_values[0] = "1234";
    captured = ui.model.status_updated_at;
    enter_parent_area(&ui);
    check(pin_opens == 1 && ui.setup_parent_authorized && ui.model.view == PTC_UI_PARENT &&
        !ui.waiting && ui.model.status_updated_at == captured, "fresh navigation still requires the parent PIN");

    navigation_fixture(&ui, &mem);
    ui.model.parent_page = PTC_UI_PARENT_PLAN;
    ui.model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
    ui.model.weekly_dirty = true;
    request_parent_navigation(&ui, PTC_UI_PARENT_TODAY, false);
    check(ui.model.overlay == PTC_UI_OVERLAY_WEEKLY_LEAVE && ui.model.weekly_dirty && !ui.waiting,
        "snapshot reuse cannot bypass unsaved draft confirmation");
}

static void test_today_detail_refresh(void)
{
    static PtcMemStorage mem;
    UiState ui;
    char text[32768], path[320];
    init(&ui, &mem);
    ui.model.view = PTC_UI_CHILD;
    ui.model.setup_wizard_completed = true;
    ui.model.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
    ui.model.home_details_page = 1; ui.model.home_details_focus = 1;
    ui.model.home_details_data_expanded = true; ui.model.home_details_scroll = 160;
    ui.model.weekly_dirty = ui.model.holiday_dirty = ui.model.bedtime_dirty = ui.model.dock_dirty = ui.model.eye_care_dirty = true;
    ui.model.draft_week[0] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 111};
    ui.model.draft_holiday_enabled = true;
    ui.model.draft_holiday_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 222};
    ui.model.draft_scheduled_override = (PtcScheduledOverride){.enabled = true, .start_day_index = 1, .end_day_index = 3,
        .rule = {PTC_RULE_MODE_LIMIT, 333}};
    ui.model.draft_bedtime_policy.enabled = true;
    ui.model.draft_dock_policy.undocked_daily_minutes = 444;
    ui.model.draft_eye_care_policy = (PtcEyeCarePolicy){true, 55, 11};
    ui.model.draft_autonomy_policy.daily_buffer_minutes = 15;
    submit_status(&ui);
    check(ui.waiting && ui.model.home_details_refresh_failed, "detail refresh suspends cached projection");
    int requests = 0;
    for (int i = 0; i < PTC_MEM_STORAGE_MAX_FILES; ++i) if (mem.files[i].present && strstr(mem.files[i].path, "/inbox/pending/")) {
        PtcRequest parsed;
        check(ptc_request_parse(mem.files[i].text, &parsed) == PTC_ERR_OK && parsed.type == PTC_REQUEST_STATUS,
            "detail refresh submits only status");
        ++requests;
    }
    check(requests == 1, "one status request submitted");
    char first_id[80]; snprintf(first_id, sizeof(first_id), "%s", ui.active_request_id);
    submit_status(&ui);
    check(strcmp(first_id, ui.active_request_id) == 0, "waiting prevents duplicate status request");
    mem.storage.vtable->write_text_atomic(&mem.storage, APP_ROOT "/results/unrelated.json", "{}");
    for (int i = 0; i < 100; ++i) poll_eden_ready_result(&ui);
    check(ui.waiting && ui.model.waiting && ui.elapsed_ms == 0 && ui.transport.elapsed_ms == 0 &&
          strcmp(first_id, ui.active_request_id) == 0,
          "Eden pre-input poll keeps absent exact receipt pending without accelerating timeout or resubmitting");
    PtcResultState state;
    ptc_result_state_default(&state, 1);
    state.played_minutes_available = true; state.played_minutes = 69;
    ptc_result_ok_json(text, sizeof(text), ui.active_request_id, "status", NULL, false, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    poll_eden_ready_result(&ui);
    check(!ui.waiting && !ui.model.home_details_refresh_failed, "successful refresh resumes projection");
    check(!ui.model.waiting, "ready Eden receipt clears the hit-test waiting gate before HID dispatch");
    check(ui.model.played_minutes_available && ui.model.played_minutes == 69,
        "refresh accepts the new reliable consumption reading");
    check(ui.model.overlay == PTC_UI_OVERLAY_HOME_DETAILS && ui.model.home_details_page == 1 &&
        ui.model.home_details_focus == 1 && ui.model.home_details_data_expanded && ui.model.home_details_scroll == 160,
        "refresh preserves page focus expansion and scroll");
    check(ui.model.draft_week[0].minutes == 111 && ui.model.draft_holiday_rule.minutes == 222 &&
        ui.model.draft_scheduled_override.rule.minutes == 333 && ui.model.draft_bedtime_policy.enabled &&
        ui.model.draft_dock_policy.undocked_daily_minutes == 444 && ui.model.draft_eye_care_policy.play_minutes == 55 &&
        ui.model.draft_autonomy_policy.daily_buffer_minutes == 15, "detail refresh preserves all unsaved plan drafts");
    submit_status(&ui);
    state.played_minutes_available = false; state.played_minutes = -1;
    ptc_result_ok_json(text, sizeof(text), ui.active_request_id, "status", NULL, false, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    ptc_ui_home_details_back(&ui.model); ptc_ui_home_details_back(&ui.model);
    monotonic_offset_ms += 100;
    poll_result(&ui, false);
    check(!ui.model.played_minutes_available && ui.model.played_minutes == -1,
        "refreshed unknown consumption does not inherit a cached reading");
    check(ui.model.draft_autonomy_policy.daily_buffer_minutes == 15,
        "leaving details during refresh preserves the unsaved buffer draft");
    check(ptc_ui_open_home_details(&ui.model), "child can reopen details after refresh");
    submit_status(&ui);
    state.day_index = 2;
    ptc_result_ok_json(text, sizeof(text), ui.active_request_id, "status", NULL, false, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    ui.model.played_minutes_available = true; ui.model.played_minutes = 69;
    monotonic_offset_ms += 100;
    poll_result(&ui, false);
    check(ui.model.day_index == 2 && !ui.model.played_minutes_available,
        "next-day refresh never carries yesterday's consumption forward");
    submit_status(&ui);
    ptc_result_error_json(text, sizeof(text), ui.active_request_id, "status", NULL, false, PTC_ERR_PCTL_READ_FAILED, &state, fixed_time);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    poll_eden_ready_result(&ui);
    check(ui.model.view == PTC_UI_CHILD && ui.model.overlay == PTC_UI_OVERLAY_HOME_DETAILS &&
        ui.model.home_details_refresh_failed, "backend failure keeps child detail and invalidates estimates");
    mem.fail_writes = true;
    submit_status(&ui);
    check(!ui.waiting && ui.model.view == PTC_UI_CHILD && ui.model.home_details_refresh_failed,
        "submission failure keeps child details");
}

static void test_theme_draft_commit(void)
{
    static PtcMemStorage mem;
    UiState ui, reopened;
    char text[8192];
    init(&ui, &mem);
    check(ui.theme_preference == PTC_UI_THEME_SYSTEM && ui.theme_style == PTC_UI_THEME_STYLE_SLATE,
          "theme draft fixture starts on defaults");

    open_theme_overlay(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_THEME && ui.model.theme_draft_valid &&
          ui.model.theme_draft_preference == PTC_UI_THEME_SYSTEM &&
          ui.model.theme_draft_style == PTC_UI_THEME_STYLE_SLATE &&
          ui.model.theme_saved_preference == PTC_UI_THEME_SYSTEM &&
          ui.model.theme_saved_style == PTC_UI_THEME_STYLE_SLATE,
          "theme page opens with both radio groups on the saved pair");
    theme_draft_select_mode(&ui, PTC_UI_THEME_LIGHT);
    theme_draft_select_style(&ui, PTC_UI_THEME_STYLE_TEAL);
    check(ui.theme_preference == PTC_UI_THEME_SYSTEM && ui.theme_style == PTC_UI_THEME_STYLE_SLATE,
          "preview never mutates the saved preferences");
    check(!mem.storage.vtable->exists(&mem.storage, CONFIG_PATH),
          "preview writes no config before confirm");
    check(ui.model.overlay_selection == 3 + PTC_UI_THEME_STYLE_TEAL,
          "style radio takes the shared focus index");
    check(commit_theme_draft(&ui), "theme draft commit succeeds");
    check(ui.theme_preference == PTC_UI_THEME_LIGHT && ui.theme_style == PTC_UI_THEME_STYLE_TEAL &&
          !ui.model.theme_draft_valid, "confirm saves theme mode and style together");
    check(mem.storage.vtable->read_text(&mem.storage, CONFIG_PATH, text, sizeof(text)) &&
          strstr(text, "\"theme\":\"light\"") && strstr(text, "\"theme_style\":\"teal\""),
          "confirm persists both preference keys in one write");
    memset(&reopened, 0, sizeof(reopened));
    reopened.client = ui.client;
    load_ui_preferences(&reopened);
    check(reopened.theme_preference == PTC_UI_THEME_LIGHT &&
          reopened.theme_style == PTC_UI_THEME_STYLE_TEAL,
          "reopen restores the committed theme pair");

    open_theme_overlay(&ui);
    tap_rect(&ui, ptc_ui_theme_option_rect(PTC_UI_THEME_DARK));
    check(ui.model.theme_draft_preference == PTC_UI_THEME_DARK && ui.theme_preference == PTC_UI_THEME_LIGHT,
          "S04 touch previews dark without persisting it");
    mem.fail_writes = true;
    check(!commit_theme_draft(&ui), "failed config write reports an unsaved draft");
    mem.fail_writes = false;
    check(ui.theme_preference == PTC_UI_THEME_LIGHT && ui.theme_style == PTC_UI_THEME_STYLE_TEAL &&
          ui.model.theme_draft_valid && ui.model.theme_draft_preference == PTC_UI_THEME_LIGHT &&
          ui.model.theme_draft_style == PTC_UI_THEME_STYLE_TEAL &&
          ui.model.overlay == PTC_UI_OVERLAY_THEME,
          "failed save restores the saved pair and keeps the page open");
    check(mem.storage.vtable->read_text(&mem.storage, CONFIG_PATH, text, sizeof(text)) &&
          strstr(text, "\"theme\":\"light\""),
          "failed save leaves the persisted theme untouched");

    theme_draft_select_style(&ui, PTC_UI_THEME_STYLE_AMETHYST);
    discard_theme_draft(&ui);
    check(!ui.model.theme_draft_valid && ui.theme_style == PTC_UI_THEME_STYLE_TEAL,
          "discard drops the draft and restores the saved appearance");
}

static void test_stage5_language_return(void)
{
    static PtcMemStorage mem;
    UiState ui;
    navigation_fixture(&ui, &mem);
    ui.model.parent_page = PTC_UI_PARENT_SETTINGS;
    ui.model.selected_index = 6;
    handle_parent_page_input(&ui, HidNpadButton_A);
    check(ui.model.overlay == PTC_UI_OVERLAY_LANGUAGE, "S04 pad opens language from Settings");
    PtcUiLanguagePreference original = ui.language_preference;
    mem.fail_writes = true;
    check(!apply_language_preference(&ui, PTC_UI_LANGUAGE_TRADITIONAL) &&
          ui.language_preference == original, "S04 language save failure restores the prior preference");
    mem.fail_writes = false;
    check(apply_language_preference(&ui, PTC_UI_LANGUAGE_TRADITIONAL) && ptc_ui_cancel_overlay(&ui.model) &&
          ui.model.selected_index == 6 && ui.model.parent_page == PTC_UI_PARENT_SETTINGS,
          "I01 saved language returns to the Settings language bar");

    ui.model.header_language_focused = true;
    tap_rect(&ui, ptc_ui_header_language_rect());
    check(ui.model.overlay == PTC_UI_OVERLAY_LANGUAGE && ui.model.header_language_focused,
          "S04 header touch preserves the existing controller focus");
    tap_rect(&ui, ptc_ui_advanced_back_rect());
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.header_language_focused &&
          ui.language_preference == PTC_UI_LANGUAGE_TRADITIONAL, "I01 cancel returns to header without changing language");

    load_ui_preferences(&ui);
    check(ui.language_preference == PTC_UI_LANGUAGE_TRADITIONAL &&
          ptc_ui_language_get_resolved() == PTC_UI_LANGUAGE_TRADITIONAL, "S04 reopening keeps explicitly saved language");
    ptc_ui_language_set_resolved(PTC_UI_LANGUAGE_SIMPLIFIED);
}

static void test_lan_remote_preferences(void)
{
    static PtcMemStorage mem;
    static UiState ui;
    static const uint8_t empty_matrix[PTC_UI_LAN_QR_BUFFER_SIZE];
    init(&ui, &mem);
    ui.model.eden_mode_controls = true;
    ui.model.view = PTC_UI_PARENT;
    ui.model.parent_page = PTC_UI_PARENT_SETTINGS;
    ui.model.selected_index = 5;
    ptc_ui_move_parent_selection(&ui.model, 0, 1);
    open_language_overlay(&ui);
    check(ui.model.selected_index == 6 && ui.model.overlay == PTC_UI_OVERLAY_LANGUAGE,
          "existing language journey opens from card 5");
    ptc_ui_cancel_overlay(&ui.model);
    ptc_ui_move_parent_selection(&ui.model, 0, -1);
    check(ui.model.selected_index == 5, "existing language journey returns to card 5");
    ptc_ui_move_parent_selection(&ui.model, 0, 1);
    ptc_ui_move_parent_selection(&ui.model, 1, 0);
    open_lan_remote_overlay(&ui);
    check(ui.model.selected_index == 7 && ui.model.overlay == PTC_UI_OVERLAY_LAN_REMOTE &&
          !ui.model.lan_enabled && ui.model.lan_port == 8787, "LAN opens with safe defaults");

    PtcStorage *storage = &mem.storage;
    check(storage->vtable->write_text_atomic(storage, CONFIG_PATH, "{\"version\":1,\"device_id\":\"kid-switch\"}") &&
          storage->vtable->write_text_atomic(storage, CREDENTIALS_PATH, "{\"version\":1,"
              "\"grant_secret\":\"test-grant-secret-32-bytes-minimum\","
              "\"remote_secret\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}"),
          "LAN pairing fixture");
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ui.model.lan_enabled && ui.model.lan_boot2_enabled && !ui.model.lan_display_url[0],
          "Eden enables config using its isolated marker and waits for runtime IP");
    check(storage->vtable->write_text_atomic(storage, APP_ROOT "/handover/net-runtime.json",
          "{\"version\":1,\"running\":true,\"ip\":\"192.168.1.25\",\"port\":8787,"
          "\"key_epoch\":1,\"state\":\"listening\",\"updated_at\":1234}"), "LAN runtime fixture");
    handle_lan_remote_input(&ui, HidNpadButton_Y);
    check(!ui.model.lan_qr_visible && !strcmp(ui.model.lan_display_url, "http://192.168.1.25:8787/"),
          "refresh exposes only the display address");
    handle_lan_remote_input(&ui, HidNpadButton_Down);
    handle_lan_remote_input(&ui, HidNpadButton_Down);
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ui.model.lan_qr_visible && ui.model.lan_qr_matrix == ui.lan_qr_matrix && ui.lan_qr_matrix[0],
          "explicit reveal encodes the LAN QR");
    handle_lan_remote_input(&ui, HidNpadButton_Down);
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && ui.model.lan_key_epoch == 1 &&
          !ui.model.lan_qr_visible && !memcmp(ui.lan_qr_matrix, empty_matrix, sizeof(empty_matrix)),
          "rotation hides QR and waits for confirmation");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_LAN_REMOTE && ui.model.lan_key_epoch == 1 &&
          ui.model.overlay_selection == PTC_UI_LAN_REMOTE_ROTATE, "cancel preserves the key epoch and focus");
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ptc_ui_take_confirmed_operation(&ui.model) == PTC_UI_OPERATION_ROTATE_LAN_SECRET,
          "LAN confirmation delivers the rotation operation");
    confirm_lan_remote_rotation(&ui);
    check(ui.model.overlay == PTC_UI_OVERLAY_LAN_REMOTE && ui.model.lan_key_epoch == 2 &&
          !ui.model.lan_display_url[0], "confirmed rotation requires a matching runtime epoch");
    handle_lan_remote_input(&ui, HidNpadButton_Up);
    handle_lan_remote_input(&ui, HidNpadButton_Up);
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ui.model.lan_port == 8788, "port action advances the preset");
    handle_lan_remote_input(&ui, HidNpadButton_Up);
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(!ui.model.lan_enabled && !ui.model.lan_boot2_enabled, "turning LAN off clears the autostart marker");
    handle_lan_remote_input(&ui, HidNpadButton_B);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.selected_index == 7,
          "LAN Back returns to the LAN shortcut");

    /* First-time setup step 2 LAN remote card (default off + PIN boundary + save marks option resolved). */
    init(&ui, &mem);
    check(ptc_companion_auth_set_pin(&ui.auth, "1234", fixed_time, switch_random, NULL) == PTC_AUTH_OK,
          "Step 2 LAN PIN fixture");
    ui.model.eden_mode_controls = true;
    ui.model.view = PTC_UI_SETUP;
    ui.model.setup_step = PTC_UI_SETUP_PARENT;
    ui.model.setup_focus = 6;
    check(!ui.model.lan_enabled && !ui.model.lan_boot2_enabled, "first-time setup defaults LAN remote to off");
    PtcUiRect lan_card = ptc_ui_setup_lan_remote_rect();
    check(ptc_ui_hit_test(&ui.model, lan_card.x + lan_card.w / 2, lan_card.y + lan_card.h / 2).kind ==
          PTC_UI_HIT_SETUP_LAN_REMOTE, "Step 2 LAN remote card resolves hit target");
    handle_setup_input(&ui, HidNpadButton_Down, 0);
    check(ui.model.setup_focus == 7, "Down from notifications reaches Step 2 LAN remote focus");
    handle_setup_input(&ui, HidNpadButton_Left, 0);
    check(ui.model.setup_focus == 3, "Left from LAN remote returns to shortcut focus");
    ui.model.setup_focus = 7;
    ui.setup_parent_authorized = false;
    pin_values[0] = NULL; pin_cursor = 0;
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE, "canceled PIN blocks Step 2 LAN remote entry");
    ui.setup_parent_authorized = true;
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(ui.model.overlay == PTC_UI_OVERLAY_LAN_REMOTE && ui.model.view == PTC_UI_SETUP,
          "authorized parent opens LAN overlay from Step 2");
    handle_lan_remote_input(&ui, HidNpadButton_Down);
    handle_lan_remote_input(&ui, HidNpadButton_A);
    check(ui.model.lan_port == 8788 &&
          ui.model.setup_option_versions[PTC_UI_SETUP_OPTION_LAN_REMOTE] ==
          ptc_ui_setup_option_revision(PTC_UI_SETUP_OPTION_LAN_REMOTE),
          "saving LAN settings in Step 2 marks setup option completed");
    handle_lan_remote_input(&ui, HidNpadButton_B);
    check(ui.model.overlay == PTC_UI_OVERLAY_NONE && ui.model.view == PTC_UI_SETUP &&
          ui.model.setup_step == PTC_UI_SETUP_PARENT && !ui.model.lan_enabled && !ui.model.lan_boot2_enabled,
          "closing LAN overlay returns to Step 2 with default off preserved");
}

int main(void)
{
    test_notification_preferences();
    test_incremental_setup_options();
    test_notification_environment_and_preview();
    test_block_section_navigation();
    test_weekly_page_contract();
    static PtcMemStorage mem;
    UiState ui, reopened;
    char text[8192];
    test_eden_request_release_boundary();
    test_update_badge_entry();
    test_grant_hub_pairing_authentication();
    test_stage5_pairing_navigation();
    test_stage5_redemption_requests();
    test_lan_remote_preferences();
    init(&ui, &mem);
    ui.model.view = PTC_UI_PARENT;
    ui.model.setup_step = 0;
    snprintf(ui.model.setup_phase, sizeof(ui.model.setup_phase), "pending");
    ptc_ui_return_from_parent(&ui.model);
    check(ui.model.view == PTC_UI_SETUP && ui.model.setup_step == PTC_UI_SETUP_PREPARE,
          "unfinished wizard returns from support at an actionable preparation step");
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(ui.model.setup_step == PTC_UI_SETUP_PARENT,
          "continue advances the returned wizard through its real input handler");
    init(&ui, &mem);
    check(ui.language_preference == PTC_UI_LANGUAGE_SYSTEM, "new installation follows system");
    ui.model.overlay = PTC_UI_OVERLAY_CALENDAR_MANAGER;
    snprintf(ui.model.overlay_title, sizeof(ui.model.overlay_title), "Calendar manager");
    open_confirm_overlay(&ui, PTC_UI_OPERATION_IMPORT_CALENDAR, "Import", "Preview checked");
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && !ui.model.confirm_hold_required,
          "calendar import opens the real ordinary confirmation");
    ptc_ui_cancel_overlay(&ui.model);
    check(ui.model.overlay == PTC_UI_OVERLAY_CALENDAR_MANAGER &&
          strcmp(ui.model.overlay_title, "Calendar manager") == 0,
          "cancel confirmation restores calendar manager and title");
    open_danger_confirm_overlay(&ui, PTC_UI_OPERATION_ACTIVATE_CALENDAR, "Apply", "May restrict");
    check(ui.model.overlay == PTC_UI_OVERLAY_CONFIRM && ui.model.confirm_hold_required,
          "calendar activation uses the real hold confirmation");
    ptc_ui_cancel_overlay(&ui.model);
    ptc_ui_cancel_overlay(&ui.model);

    sound_count = 0;
    handle_setup_input(&ui, HidNpadButton_Down, 0);
    handle_setup_input(&ui, HidNpadButton_Down, 0);
    check(sound_count == 2 && last_sound == PTC_SE_FOCUS, "setup focus plays once per move");
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(sound_count == 3 && last_sound == PTC_SE_POPUP, "setup help plays one opening sound");
    check(ui.model.setup_focus == 2 && ui.model.overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP &&
          ui.model.setup_step == PTC_UI_SETUP_PREPARE && !ui.waiting && !ui.active_request_id[0],
          "controller opens parental control help without advancing or submitting setup");
    ptc_ui_cancel_overlay(&ui.model);
    setup_action(&ui, PTC_UI_HIT_SETUP_PCTL_HELP, 0);
    check(sound_count == 4 && last_sound == PTC_SE_POPUP &&
          ui.model.overlay == PTC_UI_OVERLAY_SETUP_PCTL_HELP,
          "touch action shares the setup help opening sound");
    ptc_ui_cancel_overlay(&ui.model);
    handle_setup_input(&ui, HidNpadButton_Down, 0);
    handle_setup_input(&ui, HidNpadButton_A, 0);
    check(ui.model.setup_focus == 3 && ui.model.setup_time_help,
          "clock help remains reachable after adding parental control help");
    ui.model.setup_focus = 0;

    refresh_language(&ui);
    for (int i = 0; i < 4; ++i) {
        check(apply_language_preference(&ui, (PtcUiLanguagePreference)i), "language preference saves");
        check(ptc_ui_language_get_resolved() == (i == 0 ? PTC_UI_LANGUAGE_ENGLISH : (PtcUiLanguagePreference)i),
              "selected language immediately resolves");
    }
    check(glyph_refreshes > 0, "language changes clear font cache");
    mem.fail_writes = true;
    check(!apply_language_preference(&ui, PTC_UI_LANGUAGE_TRADITIONAL), "language save failure reported");
    check(ui.language_preference == PTC_UI_LANGUAGE_TRADITIONAL &&
          ptc_ui_language_get_resolved() == PTC_UI_LANGUAGE_TRADITIONAL, "unsaved language remains for session");
    setup_primary(&ui);
    check(ui.model.setup_step == PTC_UI_SETUP_PARENT && ui.model.overlay == PTC_UI_OVERLAY_NONE,
          "progress and PIN write failures do not block next step or open error modal");
    setup_primary(&ui);
    check(ui.model.setup_step == PTC_UI_SETUP_CONFIRM, "PIN not ready does not block confirmation");
    finish_setup(&ui, false);
    check(ui.model.setup_wizard_completed && ui.model.view == PTC_UI_PARENT && ui.model.parent_support_only &&
          ui.model.parent_page == PTC_UI_PARENT_SUPPORT && ui.model.selected_index == 4,
          "failed persistence still opens read-only support focused on diagnostics");
    ptc_ui_setup_sync(&ui.model);
    check(ui.model.view == PTC_UI_PARENT, "status sync cannot reopen completed guide");
    mem.fail_writes = false;
    snprintf(ui.model.setup_phase, sizeof(ui.model.setup_phase), "pending");
    snprintf(ui.model.setup_last_error, sizeof(ui.model.setup_last_error), "pctl_read_failed");
    snprintf(ui.model.disable_reason, sizeof(ui.model.disable_reason), "startup_transaction_restored");
    export_diagnostics(&ui);
    check(ui.model.diagnostic_status == PTC_UI_DIAGNOSTIC_SUCCESS, "diagnostic export works without backend or PIN");
    check(mem.storage.vtable->read_text(&mem.storage, ui.model.diagnostic_path, text, sizeof(text)) &&
          strstr(text, "onboarding") && strstr(text, "language_save") && strstr(text, "progress_save") &&
          strstr(text, "pin_setup") && strstr(text, "\"status_loaded\":false") && !strstr(text, "pin_hash"),
          "export captures safe setup failures and missing status");
    cJSON *diagnostic = cJSON_Parse(text);
    cJSON *runtime = cJSON_GetObjectItemCaseSensitive(diagnostic, "runtime_snapshot");
    check(runtime && !strcmp(cJSON_GetObjectItemCaseSensitive(runtime, "setup_phase")->valuestring, "pending") &&
          !strcmp(cJSON_GetObjectItemCaseSensitive(runtime, "setup_last_error")->valuestring, "pctl_read_failed") &&
          !strcmp(cJSON_GetObjectItemCaseSensitive(runtime, "disable_reason")->valuestring, "startup_transaction_restored"),
          "diagnostic round trip retains actual cached disable reason and setup failure");
    cJSON_Delete(diagnostic);
    check(save_ui_preferences(&ui), "completion marker eventually saves");
    memset(&reopened, 0, sizeof(reopened));
    reopened.client = ui.client;
    load_ui_preferences(&reopened);
    check(reopened.model.setup_wizard_completed && reopened.model.setup_step == 0, "reopen preserves skipped guide completion");
    mem.storage.vtable->write_text_atomic(&mem.storage, CONFIG_PATH,
        "{\"version\":1,\"setup_wizard_version\":4,\"setup_wizard_step\":0,\"ui_language\":\"en\"}");
    load_ui_preferences(&reopened);
    snprintf(reopened.model.setup_phase, sizeof(reopened.model.setup_phase), "protection");
    ptc_ui_setup_sync(&reopened.model);
    check(reopened.model.setup_wizard_completed && reopened.model.setup_step == 0,
          "legacy completion survives protection and unavailable backend");
    init(&ui, &mem);
    setup_primary(&ui);
    check(ui.model.setup_pin_ready && ptc_companion_auth_state(&ui.auth) == PTC_AUTH_OK, "default PIN is created");
    pin_values[0] = "1234"; pin_values[1] = "5678"; pin_cursor = 0;
    setup_pin(&ui);
    check(ui.model.setup_step == PTC_UI_SETUP_PARENT && ui.model.overlay == PTC_UI_OVERLAY_NONE,
          "mismatched PINs remain inline");
    check(ptc_companion_auth_verify_pin(&ui.auth, "110", fixed_time, NULL) == PTC_AUTH_OK, "mismatched PINs preserve old PIN");
    setup_primary(&ui);
    setup_primary(&ui);
    char request_id[80];
    snprintf(request_id, sizeof(request_id), "%s", ui.active_request_id);
    check(ui.waiting && ui.model.setup_activation_pending, "activation submits once");
    setup_primary(&ui);
    check(strcmp(request_id, ui.active_request_id) == 0, "repeat activation does not submit again");
    for (int i = 0; i < 100; ++i) poll_result(&ui, false);
    check(ui.elapsed_ms == 0 && ui.transport.elapsed_ms == 0,
          "same-tick polling does not accelerate activation timeout");
    monotonic_offset_ms += REQUEST_TIMEOUT_MS;
    poll_result(&ui, false);
    check(ui.waiting && ui.model.setup_activation_pending && ui.model.setup_wizard_completed &&
          ui.model.parent_page == PTC_UI_PARENT_SUPPORT, "activation timeout enters support while retaining pending result");
    export_diagnostics(&ui);
    check(ui.model.diagnostic_status == PTC_UI_DIAGNOSTIC_SUCCESS, "export is available during activation");
    char path[240];
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", request_id);
    snprintf(text, sizeof(text), "{\"version\":1,\"request_id\":\"%s\",\"type\":\"complete_setup\",\"status\":\"ok\","
        "\"state\":{\"day_index\":1,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
        "\"remaining_available\":true,\"remaining_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},"
        "\"setup\":{\"phase\":\"active\"},\"completed_at\":1800000000}", request_id);
    check(mem.storage.vtable->write_text_atomic(&mem.storage, path, text), "late activation result seeded");
    {
        cJSON *wrong_type = cJSON_Parse(text);
        cJSON_DeleteItemFromObject(wrong_type, "type");
        cJSON_AddStringToObject(wrong_type, "type", "status");
        char *wrong_text = cJSON_PrintUnformatted(wrong_type);
        mem.storage.vtable->write_text_atomic(&mem.storage, path, wrong_text);
        free(wrong_text);
        cJSON_Delete(wrong_type);
        monotonic_offset_ms += 1000;
        poll_result(&ui, false);
        check(ui.waiting && ui.model.setup_activation_pending && strcmp(ui.active_request_id, request_id) == 0,
              "unrelated result type retains original activation request");
        mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    }
    monotonic_offset_ms += 1000;
    poll_result(&ui, false);
    check(!ui.waiting && !ui.model.setup_activation_pending && strcmp(ui.model.setup_phase, "active") == 0 &&
          ui.model.parent_page == PTC_UI_PARENT_SUPPORT && ui.model.diagnostic_status == PTC_UI_DIAGNOSTIC_SUCCESS,
          "late result is read using original request and preserves diagnostic view");
    check(strcmp(request_id, ui.active_request_id) == 0, "late result never resubmits activation");
    init(&ui, &mem);
    setup_primary(&ui); setup_primary(&ui); setup_primary(&ui);
    snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
    snprintf(text, sizeof(text), "{\"version\":1,\"request_id\":\"%s\",\"type\":\"complete_setup\",\"status\":\"error\","
        "\"error\":{\"code\":401,\"reason\":\"pctl_read_failed\",\"message\":\"PCTL read failed\"},"
        "\"state\":{\"day_index\":1,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
        "\"remaining_available\":false,\"remaining_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},"
        "\"setup\":{\"phase\":\"failed\"},\"completed_at\":1800000000}", ui.active_request_id);
    mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
    monotonic_offset_ms += 100;
    poll_result(&ui, false);
    check(!ui.waiting && !ui.model.setup_activation_pending && ui.model.error_code == 401 &&
          ui.model.setup_wizard_completed && ui.model.parent_page == PTC_UI_PARENT_SUPPORT &&
          strcmp(ui.model.setup_phase, "active") != 0, "activation failure finishes guide without claiming active controls");
    init(&ui, &mem);
    setup_primary(&ui); setup_primary(&ui);
    ui.setup_parent_authorized = false;
    pin_values[0] = "999"; pin_cursor = 0;
    setup_primary(&ui);
    check(!ui.waiting && ui.model.parent_support_only && ui.model.parent_page == PTC_UI_PARENT_SUPPORT &&
          ui.active_request_id[0] == '\0', "failed authentication cannot submit activation but opens support");
    export_diagnostics(&ui);
    check(ui.model.diagnostic_status == PTC_UI_DIAGNOSTIC_SUCCESS,
          "authentication failure still permits redacted diagnostics");
    init(&ui, &mem);
    setup_primary(&ui); setup_primary(&ui); setup_primary(&ui);
    {
        PtcResultState state;
        ptc_result_state_default(&state, 1);
        ptc_result_ok_json(text, sizeof(text), ui.active_request_id, "complete_setup", NULL, false, &state, fixed_time);
        snprintf(path, sizeof(path), APP_ROOT "/results/%s.json", ui.active_request_id);
        mem.storage.vtable->write_text_atomic(&mem.storage, path, text);
        snprintf(ui.model.setup_phase, sizeof(ui.model.setup_phase), "active");
        monotonic_offset_ms += 100;
        poll_result(&ui, false);
        check(!ui.waiting && ui.model.parent_page == PTC_UI_PARENT_SUPPORT && ui.model.setup_phase[0] == '\0',
              "missing activation evidence cannot reuse an old active phase");
    }
    ui.minus_pending = true;
    system_focus_state = 0;
    applet_hook(AppletHookType_OnFocusState, &ui);
    check(!ui.minus_pending, "losing focus discards a pending standalone Minus press");
    ui.minus_pending = true;
    system_focus_state = AppletFocusState_InFocus;
    applet_hook(AppletHookType_OnFocusState, &ui);
    check(!ui.minus_pending && ui.status_refresh_pending,
          "returning to focus refreshes status without replaying Minus");
    check(ui.status_refresh_origin == PTC_UI_STATUS_FOCUS,
          "focus refresh retains its own provenance");
    ui.minus_pending = true;
    applet_hook(AppletHookType_OnResume, &ui);
    check(!ui.minus_pending, "resume discards a pending standalone Minus press");
    check(ui.status_refresh_origin == PTC_UI_STATUS_RESUME_AND_FOCUS,
          "coalesced focus and resume are not reported as a Y press");
    ui.waiting = true;
    trigger_resume_status_refresh(&ui, NULL);
    check(ui.status_refresh_pending && ui.status_refresh_origin == PTC_UI_STATUS_RESUME_AND_FOCUS,
          "deferred refresh keeps its provenance while another request waits");
    ui.waiting = false;
    trigger_resume_status_refresh(&ui, NULL);
    check(!ui.status_refresh_pending && ui.status_refresh_origin == PTC_UI_STATUS_OTHER && ui.waiting,
          "resume dispatch consumes its cause once without changing status submission");
    test_config_backup_ui();
    test_bedtime_legacy_optional_windows();
    test_today_detail_refresh();
    test_child_action_inputs();
    test_today_add_inputs();
    test_quick_add_invalidation();
    test_quick_add_cancel_status_reuse();
    test_navigation_status_reuse();
    test_parent_pin_error();
    test_theme_draft_commit();
    test_stage5_language_return();
    {
        PtcUiModel model = {0};
        char text[8192], small[8];
        PtcEdenInputObservation input = {0};
        cJSON *json;
        check(ptc_eden_plan_request_recordable(PTC_REQUEST_SET_BEDTIME_POLICY) &&
              ptc_eden_plan_request_recordable(PTC_REQUEST_IMPORT_HOLIDAY_CALENDAR) &&
              ptc_eden_plan_request_recordable(PTC_REQUEST_ACTIVATE_HOLIDAY_CALENDAR) &&
              !ptc_eden_plan_request_recordable(PTC_REQUEST_OFFLINE_CODE) &&
              !ptc_eden_plan_request_recordable(PTC_REQUEST_STATUS),
              "plan raw evidence whitelist excludes codes and unrelated requests");
        ptc_eden_sample_input(&input, true);
        check(input.sequence == 1 && input.active, "Eden observes a sampled active input without exporting its value");
        ptc_eden_sample_input(&input, false);
        check(input.sequence == 2 && !input.active, "Eden observes a later neutral release");
        input.sequence = UINT64_MAX;
        ptc_eden_sample_input(&input, true);
        check(input.sequence == UINT64_MAX, "Eden input sequence saturates instead of wrapping");
        model.view = PTC_UI_SETUP;
        model.overlay = PTC_UI_OVERLAY_PIN;
        snprintf(model.pin_text, sizeof(model.pin_text), "987654");
        snprintf(model.numpad_text, sizeof(model.numpad_text), "87654321");
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "Eden observation formats a PIN dialog");
        json = cJSON_Parse(text);
        check(json && cJSON_GetObjectItemCaseSensitive(json, "pin_length")->valueint == 6,
              "Eden observation exposes length for bounded input assertions");
        check(!strstr(text, "987654") && !strstr(text, "87654321"), "Eden observation excludes sensitive text");
        check(cJSON_GetObjectItemCaseSensitive(json, "dock_editor_minutes")->valueint == -1,
              "non-TV observer never exports another numeric entry buffer");
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "overlay_animating")),
              "new PIN dialog remains animating until its opening frames complete");
        cJSON_Delete(json);
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "stable PIN observation formats");
        json = cJSON_Parse(text);
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "overlay_animating")),
              "completed opening frames are stable rather than perpetually animating");
        cJSON_Delete(json);
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.closing_overlay = PTC_UI_OVERLAY_PIN;
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "closing PIN observation formats");
        json = cJSON_Parse(text);
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "overlay_animating")),
              "closing overlay still blocks dependent input");
        cJSON_Delete(json);
        model.closing_overlay = PTC_UI_OVERLAY_NONE;
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "plain page observation formats");
        json = cJSON_Parse(text);
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "overlay_animating")),
              "plain page remains stable with saturated opening frames");
        check(cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(json, "setup_review_active")) &&
              cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(json, "notification_preview")),
              "setup review and notification observations use typed projections");
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "quick_add_refresh_pending")) &&
              cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "header_language_focused")) &&
              cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(json, "today_quick_add_option")),
              "Eden exposes typed today focus and pending status");
        for (int i = 0; i < 4; ++i) {
            char key[24];
            snprintf(key, sizeof(key), "quick_add_%d", i);
            cJSON *target = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json, "targets"), key);
            PtcUiRect r = ptc_ui_today_quick_add_rect(i);
            check(cJSON_GetArraySize(target) == 2 && cJSON_GetArrayItem(target, 0)->valueint == r.x + r.w / 2 &&
                cJSON_GetArrayItem(target, 1)->valueint == r.y + r.h / 2, "Eden quick-add target uses production geometry");
        }
        check(cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(json, "plan_page")) &&
              cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(json, "daily_buffer_claimed")),
              "journey observation exposes typed navigation and business projections");
        {
            cJSON *targets = cJSON_GetObjectItemCaseSensitive(json, "targets");
            cJSON *target = cJSON_GetObjectItemCaseSensitive(targets, "dock_7");
            PtcUiRect rect = ptc_ui_dock_field_rect(7);
            check(cJSON_IsArray(target) && cJSON_GetArrayItem(target, 0)->valueint == rect.x + rect.w / 2 &&
                  cJSON_GetArrayItem(target, 1)->valueint == rect.y + rect.h / 2,
                  "Eden mode input target is derived from production layout");
        }
        cJSON_Delete(json);
        {
            PtcEdenInputObservation input = {.sequence = UINT64_MAX, .active = true};
            check(ptc_eden_format_input(text, sizeof(text), &input, 123, 999),
                  "independent HID observation formats before UI presentation");
            json = cJSON_Parse(text);
            check(json && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "input_active")) &&
                  cJSON_GetObjectItemCaseSensitive(json, "input_sampling_version")->valueint == 2 &&
                  cJSON_GetObjectItemCaseSensitive(json, "input_stream_version")->valueint == 1 &&
                  strcmp(cJSON_GetObjectItemCaseSensitive(json, "instance")->valuestring, "7b") == 0 &&
                  strcmp(cJSON_GetObjectItemCaseSensitive(json, "tick")->valuestring, "999") == 0,
                  "independent HID observation preserves typed edge and instance without UI data");
            check(!strstr(text, "ui") && !strstr(text, "pin") && !strstr(text, "mask"),
                  "independent HID observation excludes UI and input contents");
            cJSON_Delete(json);
            input.active = false;
            check(ptc_eden_format_input(text, sizeof(text), &input, 123, 1000) && strstr(text, "\"input_active\":false"),
                  "independent HID observation formats release");
            check(!ptc_eden_format_input(small, sizeof(small), &input, 1, 1) && !small[0] &&
                  !ptc_eden_format_input(text, sizeof(text), NULL, 1, 1) && !text[0],
                  "independent HID observation rejects truncation and missing sample");
            input.active = true;
            check(ptc_eden_format_progress(text, sizeof(text), &input, PTC_EDEN_TRACE_PRESENT_BEGIN, -1,
                    123, 7, 999), "Eden progress trace formats numeric-only stage data");
            json = cJSON_Parse(text);
            check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "input_active")) &&
                  cJSON_GetObjectItemCaseSensitive(json, "stage")->valueint == PTC_EDEN_TRACE_PRESENT_BEGIN &&
                  cJSON_GetObjectItemCaseSensitive(json, "detail")->valueint == -1 &&
                  strcmp(cJSON_GetObjectItemCaseSensitive(json, "tick")->valuestring, "999") == 0,
                  "Eden progress trace retains types and signed diagnostic result");
            cJSON_Delete(json);
            check(!ptc_eden_format_progress(small, sizeof(small), &input, PTC_EDEN_TRACE_INPUT, 0, 1, 1, 1) && !small[0],
                  "Eden progress trace rejects truncated records");
            check(!ptc_eden_format_progress(text, sizeof(text), &input, 17, 0, 1, 1, 1) && !text[0],
                  "Eden progress trace rejects unknown stage");
        }
        model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.disable_flag_present = true;
        model.recovery_active = false;
        model.diagnostic_status = PTC_UI_DIAGNOSTIC_SUCCESS;
        model.temporary_unlocked_available = true;
        model.temporary_unlocked = true;
        model.update_hub_tab = 1;
        model.software_info_qr_tab = 1;
        model.software_info_repo_source = 1;
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "support observation formats");
        json = cJSON_Parse(text);
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "disable_flag_present")) &&
              cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(json, "recovery_active")) &&
              cJSON_GetObjectItemCaseSensitive(json, "diagnostic_status")->valueint == PTC_UI_DIAGNOSTIC_SUCCESS &&
              cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "temporary_unlocked")) &&
              cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "parent_footer_status_visible")) &&
              cJSON_GetObjectItemCaseSensitive(json, "update_hub_tab")->valueint == 1 &&
              cJSON_GetObjectItemCaseSensitive(json, "software_info_qr_tab")->valueint == 1 &&
              cJSON_GetObjectItemCaseSensitive(json, "software_info_repo_source")->valueint == 1,
              "support observation exposes typed recovery, temporary unlock, version hub and diagnostic state");
        {
            cJSON *targets = cJSON_GetObjectItemCaseSensitive(json, "targets");
            cJSON *target = cJSON_GetObjectItemCaseSensitive(targets, "card_3");
            PtcUiRect rect = ptc_ui_support_card_rect(3);
            check(cJSON_GetArrayItem(target, 0)->valueint == rect.x + rect.w / 2 &&
                  cJSON_GetArrayItem(target, 1)->valueint == rect.y + rect.h / 2,
                  "support recovery target uses its own production layout");
            cJSON *footer_target = cJSON_GetObjectItemCaseSensitive(targets, "parent_status_footer");
            PtcUiRect footer_rect = ptc_ui_parent_status_footer_rect(&model);
            check(cJSON_GetArrayItem(footer_target, 0)->valueint == footer_rect.x + footer_rect.w / 2 &&
                  cJSON_GetArrayItem(footer_target, 1)->valueint == footer_rect.y + footer_rect.h / 2,
                  "parent status footer target uses its own production layout");
        }
        model.temporary_unlocked_available = false;
        model.temporary_unlocked = false;
        model.update_hub_tab = 0;
        model.software_info_qr_tab = 0;
        model.software_info_repo_source = 0;
        cJSON_Delete(json);
        model.bedtime_section = PTC_UI_BEDTIME_SCHEDULED;
        model.bedtime_dirty = true;
        model.draft_bedtime_policy.scheduled_override.present = true;
        model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
        model.draft_bedtime_policy.scheduled_override.rule.window.start_minute = 1380;
        model.forecast[0].rule_source = "statutory_holiday";
        model.forecast[1].rule_source = "987654-sensitive-unknown";
        model.forecast[0].minutes = 90;
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "plan observations fit bounded output");
        json = cJSON_Parse(text);
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "bedtime_dirty")) &&
              cJSON_GetObjectItemCaseSensitive(json, "bedtime_section")->valueint == 2 &&
              cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "bedtime_draft_present")),
              "plan observations expose typed partition and draft state");
        {
            cJSON *forecast = cJSON_GetObjectItemCaseSensitive(json, "forecast");
            cJSON *windows = cJSON_GetObjectItemCaseSensitive(json, "bedtime_windows");
            cJSON *target = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json, "targets"), "bedtime_field_3");
            PtcUiRect rect = ptc_ui_bedtime_field_rect(PTC_UI_BEDTIME_SCHEDULED, 3);
            check(cJSON_GetArraySize(forecast) == 7 && cJSON_GetArrayItem(cJSON_GetArrayItem(forecast, 0), 3)->valueint == 3 &&
                  cJSON_GetArrayItem(cJSON_GetArrayItem(forecast, 1), 3)->valueint == -1 && !strstr(text, "sensitive-unknown"),
                  "forecast source whitelist rejects unknown strings without exporting text");
            check(cJSON_GetArraySize(windows) == 10 && cJSON_GetArrayItem(cJSON_GetArrayItem(windows, 9), 1)->valueint == 1380,
                  "draft windows include specified-date custom minutes");
            check(cJSON_GetArrayItem(target, 0)->valueint == rect.x + rect.w / 2 &&
                  cJSON_GetArrayItem(target, 1)->valueint == rect.y + rect.h / 2,
                  "specified-date target uses production geometry");
        }
        cJSON_Delete(json);
        model.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
        model.notification_preview = 1;
        model.reason_notifications_enabled = true;
        model.reason_external_notifications = -1;
        snprintf(model.reason_test_message, sizeof(model.reason_test_message), "%s", ptc_ui_text(PTC_UI_T_NOTICE_TEST_SENT));
        check(ptc_eden_format_ui(&model, text, sizeof(text)), "notification observations fit bounded output");
        json = cJSON_Parse(text);
        check(cJSON_GetObjectItemCaseSensitive(json, "notification_preview")->valueint == 1 &&
              cJSON_GetObjectItemCaseSensitive(json, "notification_feedback")->valueint == 3 &&
              cJSON_GetObjectItemCaseSensitive(json, "reason_external_notifications")->valueint == -1 &&
              cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "reason_notifications_enabled")),
              "notification feedback keeps unknown environment and fixed result identity");
        cJSON *notice_targets = cJSON_GetObjectItemCaseSensitive(json, "targets");
        cJSON *preview_target = cJSON_GetObjectItemCaseSensitive(notice_targets, "notice_preview_1");
        PtcUiRect preview_tab = ptc_ui_notification_preview_tab_rect(1);
        check(cJSON_GetArrayItem(preview_target, 0)->valueint == preview_tab.x + preview_tab.w / 2 &&
              cJSON_GetArrayItem(preview_target, 1)->valueint == preview_tab.y + preview_tab.h / 2,
              "notification touch observation uses production geometry");
        cJSON_Delete(json);
        snprintf(model.reason_test_message, sizeof(model.reason_test_message), "%s", "unrecognized-private-feedback");
        check(ptc_eden_format_ui(&model, text, sizeof(text)) && !strstr(text, "unrecognized-private-feedback") &&
              ptc_eden_notification_feedback(&model) == 0, "unknown notification feedback is never exported as text");
        check(!ptc_eden_format_ui(&model, small, sizeof(small)) && small[0] == '\0',
              "Eden observation never publishes truncated JSON");
        check(!ptc_eden_format_ui(NULL, text, sizeof(text)), "Eden observation rejects missing model");
    }
    {
        UiState *notes = calloc(1, sizeof(*notes));
        check(notes != NULL, "update reading fixture allocation");
        if (notes) {
            notes->model.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
            notes->model.view = PTC_UI_PARENT;
            notes->model.parent_support_only = true;
            strcpy(notes->model.update_notes, "Read-only release notes");
            sound_count = 0;
            online_update_action(notes, 8);
            check(sound_count == 1 && last_sound == PTC_SE_POPUP, "update notes play one opening sound");
            check(notes->model.update_notes_open, "read-only parent may read complete update notes");
            handle_online_update_input(notes, HidNpadButton_ZR);
            check(sound_count == 2 && last_sound == PTC_SE_STEP, "update notes play one page sound");
            check(notes->model.update_notes_page == 1 && !notes->exit_requested, "reading next page does not execute an install action");
            handle_online_update_input(notes, HidNpadButton_B);
            check(sound_count == 3 && last_sound == PTC_SE_CANCEL, "update notes play one closing sound");
            check(!notes->model.update_notes_open && notes->model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE, "reading back returns to update details");
            handle_online_update_input(notes, HidNpadButton_X);
            check(sound_count == 4 && last_sound == PTC_SE_POPUP && notes->model.update_notes_open,
                  "controller X shortcut shares the update notes opening sound");
            handle_online_update_input(notes, HidNpadButton_X);
            check(sound_count == 5 && last_sound == PTC_SE_CANCEL && !notes->model.update_notes_open,
                  "controller X shortcut plays the closing sound once");
            notes->model.update_notes[0] = '\0';
            handle_online_update_input(notes, HidNpadButton_X);
            check(sound_count == 6 && last_sound == PTC_SE_ERROR &&
                  strcmp(notes->model.message, ptc_ui_text(PTC_UI_T_UPDATE_NOTES_EMPTY)) == 0,
                  "pressing X without notes gives clear feedback instead of silent ignore");
            sound_count = 5;
            notes->model.update_busy = true;
            online_update_action(notes, 8);
            check(!notes->model.update_notes_open, "worker completion owns notes until join");
            notes->model.update_status = PTC_UPDATE_INSTALLING;
            handle_online_update_input(notes, HidNpadButton_B);
            check(notes->model.overlay == PTC_UI_OVERLAY_ONLINE_UPDATE,
                  "busy install lock blocks B exit");
            notes->model.view = PTC_UI_CHILD; notes->model.update_busy = false; notes->model.update_status = PTC_UPDATE_IDLE;
            open_online_update(notes);
            online_update_action(notes, 8);
            check(!notes->model.update_notes_open, "child cannot enter update reading or actions");
            check(sound_count == 5, "blocked update notes actions are silent");
            free(notes);
        }
    }
    {
        static PtcMemStorage upgrade_mem;
        UiState upgrade_ui;
        char res_path[240];
        char res_json[1024];
        const int64_t t0 = fixed_time;
        init(&upgrade_ui, &upgrade_mem);
        upgrade_ui.model.view = PTC_UI_PARENT;
        upgrade_ui.model.parent_page = PTC_UI_PARENT_SUPPORT;
        upgrade_ui.model.setup_wizard_completed = true;
        upgrade_ui.model.disable_flag_present = true;
        snprintf(upgrade_ui.model.setup_phase, sizeof(upgrade_ui.model.setup_phase), "protection");
        snprintf(upgrade_ui.model.disable_reason, sizeof(upgrade_ui.model.disable_reason), "runtime_fingerprint_changed");

        start_reconfirm_activation(&upgrade_ui, true);
        check(upgrade_ui.waiting &&
              upgrade_ui.model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
              upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_ACTIVATING &&
              ptc_ui_upgrade_flow_blocks_input(&upgrade_ui.model) &&
              upgrade_ui.active_request_id[0] != '\0',
              "reconfirm activation opens busy modal and submits complete_setup");

        snprintf(res_path, sizeof(res_path), APP_ROOT "/results/%s.json", upgrade_ui.active_request_id);
        snprintf(res_json, sizeof(res_json),
                 "{\"version\":1,\"request_id\":\"%s\",\"type\":\"complete_setup\",\"status\":\"ok\","
                 "\"state\":{\"day_index\":2500,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
                 "\"remaining_available\":true,\"remaining_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},"
                 "\"setup\":{\"phase\":\"released\",\"activate_after\":%" PRId64 "},\"completed_at\":%" PRId64 "}",
                 upgrade_ui.active_request_id, t0 + 5, t0);
        upgrade_mem.storage.vtable->write_text_atomic(&upgrade_mem.storage, res_path, res_json);
        monotonic_offset_ms += 100;
        poll_result(&upgrade_ui, false);
        check(!upgrade_ui.waiting &&
              upgrade_ui.model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
              upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_GRACE_WAIT &&
              ptc_ui_upgrade_flow_blocks_input(&upgrade_ui.model) &&
              ptc_ui_setup_activating_grace(&upgrade_ui.model),
              "released complete_setup receipt enters locked grace-wait stage");

        fixed_time = t0 + 3;
        refresh_setup_activation(&upgrade_ui);
        check(!upgrade_ui.waiting && upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_GRACE_WAIT,
              "grace wait does not prematurely poll status before activate_after");

        fixed_time = t0 + 5;
        refresh_setup_activation(&upgrade_ui);
        check(upgrade_ui.waiting && upgrade_ui.active_request_id[0] != '\0',
              "grace wait polls status once activate_after is reached");

        snprintf(res_path, sizeof(res_path), APP_ROOT "/results/%s.json", upgrade_ui.active_request_id);
        snprintf(res_json, sizeof(res_json),
                 "{\"version\":1,\"request_id\":\"%s\",\"type\":\"status\",\"status\":\"ok\","
                 "\"state\":{\"day_index\":2500,\"limited_today\":1,\"blocked_today\":0,\"unrestricted_today\":0,"
                 "\"remaining_available\":true,\"remaining_minutes\":60,\"play_timer_enabled\":1,\"restricted_now\":0},"
                 "\"setup\":{\"phase\":\"active\",\"activate_after\":0},\"completed_at\":%" PRId64 "}",
                 upgrade_ui.active_request_id, t0 + 5);
        upgrade_mem.storage.vtable->write_text_atomic(&upgrade_mem.storage, res_path, res_json);
        monotonic_offset_ms += 100;
        poll_result(&upgrade_ui, false);
        check(!upgrade_ui.waiting &&
              upgrade_ui.model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
              upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_DONE &&
              !ptc_ui_upgrade_flow_blocks_input(&upgrade_ui.model) &&
              strcmp(upgrade_ui.model.setup_phase, "active") == 0,
              "active status transitions grace-wait modal to unlocked done stage");

        /* Bounded grace timeout never deadlocks the modal. */
        init(&upgrade_ui, &upgrade_mem);
        upgrade_ui.model.view = PTC_UI_PARENT;
        upgrade_ui.model.setup_wizard_completed = true;
        snprintf(upgrade_ui.model.setup_phase, sizeof(upgrade_ui.model.setup_phase), "released");
        upgrade_ui.model.setup_activate_after = t0 + 5;
        upgrade_ui.upgrade_grace_started_at = t0;
        ptc_ui_upgrade_flow_open(&upgrade_ui.model, PTC_UI_UPGRADE_FLOW_GRACE_WAIT, false, true, "");
        fixed_time = t0 + 21;
        refresh_setup_activation(&upgrade_ui);
        check(upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_FAILED &&
              !ptc_ui_upgrade_flow_blocks_input(&upgrade_ui.model) &&
              strcmp(upgrade_ui.model.upgrade_flow_detail, ptc_ui_text(PTC_UI_T_UPGRADE_FLOW_GRACE_TIMEOUT)) == 0,
              "grace-wait timeout escapes locked modal into actionable failed state");

        /* Activation error receipt transitions ACTIVATING to FAILED. */
        fixed_time = t0;
        init(&upgrade_ui, &upgrade_mem);
        upgrade_ui.model.view = PTC_UI_PARENT;
        upgrade_ui.model.setup_wizard_completed = true;
        start_reconfirm_activation(&upgrade_ui, false);
        snprintf(res_path, sizeof(res_path), APP_ROOT "/results/%s.json", upgrade_ui.active_request_id);
        snprintf(res_json, sizeof(res_json),
                 "{\"version\":1,\"request_id\":\"%s\",\"type\":\"complete_setup\",\"status\":\"error\","
                 "\"error\":{\"code\":401,\"reason\":\"pctl_read_failed\",\"message\":\"PCTL read failed\"},"
                 "\"state\":{\"day_index\":2500,\"limited_today\":-1,\"blocked_today\":-1,\"unrestricted_today\":-1,"
                 "\"remaining_available\":false,\"remaining_minutes\":-1,\"play_timer_enabled\":-1,\"restricted_now\":-1},"
                 "\"setup\":{\"phase\":\"failed\"},\"completed_at\":%" PRId64 "}",
                 upgrade_ui.active_request_id, t0);
        upgrade_mem.storage.vtable->write_text_atomic(&upgrade_mem.storage, res_path, res_json);
        monotonic_offset_ms += 100;
        poll_result(&upgrade_ui, false);
        check(!upgrade_ui.waiting &&
              upgrade_ui.model.overlay == PTC_UI_OVERLAY_UPGRADE_FLOW &&
              upgrade_ui.model.upgrade_flow_stage == PTC_UI_UPGRADE_FLOW_FAILED &&
              !ptc_ui_upgrade_flow_blocks_input(&upgrade_ui.model),
              "complete_setup error transitions modal to unlocked failed stage");

        /* Suspended transport (e.g. after hot-reload failure) must not trap B-back in an error loop. */
        navigation_fixture(&upgrade_ui, &upgrade_mem);
        for (int opt = 0; opt < PTC_UI_SETUP_OPTION_COUNT; ++opt)
            upgrade_ui.model.setup_option_versions[opt] = ptc_ui_setup_option_revision(opt);
        upgrade_ui.model.parent_page = PTC_UI_PARENT_SUPPORT;
        upgrade_ui.model.status_loaded = false;
        upgrade_ui.model.result_status[0] = '\0';
        ptc_companion_transport_set_suspended(&upgrade_ui.transport, true);
        request_parent_navigation(&upgrade_ui, -1, true);
        check(upgrade_ui.model.view == PTC_UI_CHILD && !upgrade_ui.waiting &&
              upgrade_ui.active_request_id[0] == '\0',
              "leaving parent area while transport is suspended lands on child view without error loop");

        /* Explicit refresh while suspended enters PTC_UI_ERROR, and B-back returns cleanly to child view. */
        submit_status(&upgrade_ui);
        check(upgrade_ui.model.view == PTC_UI_ERROR && !upgrade_ui.waiting,
              "explicit refresh while suspended enters error view");
        enter_child_area(&upgrade_ui);
        check(upgrade_ui.model.view == PTC_UI_CHILD && !upgrade_ui.waiting,
              "returning from error view while suspended stays on child view without re-triggering refresh");

        /* Persistent storage write failure also must not trap B-back in an error loop. */
        ptc_companion_transport_set_suspended(&upgrade_ui.transport, false);
        upgrade_mem.fail_writes = true;
        submit_status(&upgrade_ui);
        check(upgrade_ui.model.view == PTC_UI_ERROR && !upgrade_ui.waiting,
              "persistent write failure enters error view on explicit refresh");
        enter_child_area(&upgrade_ui);
        check(upgrade_ui.model.view == PTC_UI_CHILD && !upgrade_ui.waiting,
              "returning from error view under persistent write failure stays on child view");
        upgrade_mem.fail_writes = false;
        refresh_status_on_navigation(&upgrade_ui);
        check(upgrade_ui.waiting && upgrade_ui.active_request_id[0] != '\0',
              "subsequent navigation resumes refresh once transport and storage recover");
    }
    {
        static PtcMemStorage upd_mem;
        UiState upd_ui, reloaded_ui;
        init(&upd_ui, &upd_mem);
        load_ui_preferences(&upd_ui);
        check(upd_ui.model.update_check_on_startup,
              "update_check_on_startup defaults to true when config.json is absent");
        upd_mem.storage.vtable->write_text_atomic(&upd_mem.storage, APP_ROOT "/config.json",
            "{\"version\":1,\"device_id\":\"switch-01\"}");
        load_ui_preferences(&upd_ui);
        check(upd_ui.model.update_check_on_startup,
              "update_check_on_startup defaults to true when field is missing");

        upd_ui.model.view = PTC_UI_PARENT;
        upd_ui.model.overlay = PTC_UI_OVERLAY_SOFTWARE_INFO;
        toggle_update_check_on_startup(&upd_ui);
        check(!upd_ui.model.update_check_on_startup,
              "parent can disable startup update check directly");
        /* Reload from the same mem storage instance without resetting upd_mem. */
        memset(&reloaded_ui, 0, sizeof(reloaded_ui));
        reloaded_ui.pending_parent_page = reloaded_ui.pending_bedtime_section = -1;
        ptc_companion_file_client_init(&reloaded_ui.client, APP_ROOT, &upd_mem.storage);
        reloaded_ui.model.update_check_on_startup = true;
        load_ui_preferences(&reloaded_ui);
        check(!reloaded_ui.model.update_check_on_startup,
              "disabled update_check_on_startup persists across preference reload");

        upd_ui.model.parent_support_only = true;
        toggle_update_check_on_startup(&upd_ui);
        check(!upd_ui.model.update_check_on_startup,
              "read-only support cannot toggle startup update check");
        upd_ui.model.parent_support_only = false;

        upd_ui.model.update_busy = true;
        toggle_update_check_on_startup(&upd_ui);
        check(!upd_ui.model.update_check_on_startup &&
              strcmp(upd_ui.model.message, ptc_ui_text(PTC_UI_T_UPDATE_BUSY)) == 0,
              "busy updater blocks toggling startup update check");
        upd_ui.model.update_busy = false;

        upd_ui.model.view = PTC_UI_CHILD;
        toggle_update_check_on_startup(&upd_ui);
        check(!upd_ui.model.update_check_on_startup,
              "child view cannot toggle startup update check");
        upd_ui.model.view = PTC_UI_PARENT;

        upd_mem.fail_writes = true;
        sound_count = 0;
        toggle_update_check_on_startup(&upd_ui);
        check(!upd_ui.model.update_check_on_startup && sound_count == 1 && last_sound == PTC_SE_ERROR,
              "storage write failure rolls back update_check_on_startup toggle");
        upd_mem.fail_writes = false;

        toggle_update_check_on_startup(&upd_ui);
        check(upd_ui.model.update_check_on_startup,
              "parent can re-enable startup update check");
        (void)reloaded_ui;
    }
    {
        /* Unified NS shortcuts (L/R tabs, ZL/ZR page/day) + no accidental L/R exit + history file loading. */
        static PtcMemStorage hist_mem;
        UiState hist_ui;
        char *activity_buf = (char *)calloc(PTC_ACTIVITY_HISTORY_FILE_SIZE, 1);
        char *redemption_buf = (char *)calloc(PTC_REDEMPTION_HISTORY_FILE_SIZE, 1);
        check(activity_buf && redemption_buf, "allocate history load fixture buffers");
        if (activity_buf && redemption_buf) {
            size_t a_used = 0, r_used = 0;
            init(&hist_ui, &hist_mem);
            hist_ui.model.day_index = 2380;
            hist_ui.model.view = PTC_UI_PARENT;
            for (int i = 0; i < 15; ++i) {
                char row[256];
                int n = snprintf(row, sizeof(row),
                    "{\"version\":1,\"occurred_at\":%d,\"day_index\":2380,\"action\":\"today_add\",\"minutes\":5,\"effective_minutes\":5}\n",
                    1000 + i);
                if (n > 0 && a_used + (size_t)n + 1u <= PTC_ACTIVITY_HISTORY_FILE_SIZE) {
                    memcpy(activity_buf + a_used, row, (size_t)n);
                    a_used += (size_t)n;
                }
                n = snprintf(row, sizeof(row),
                    "{\"version\":1,\"redeemed_at\":%d,\"day_index\":2380,\"token_version\":2,"
                    "\"grant_minutes\":15,\"effective_add_minutes\":15,"
                    "\"remaining_after_available\":true,\"remaining_after_minutes\":45}\n",
                    2000 + i);
                if (n > 0 && r_used + (size_t)n + 1u <= PTC_REDEMPTION_HISTORY_FILE_SIZE) {
                    memcpy(redemption_buf + r_used, row, (size_t)n);
                    r_used += (size_t)n;
                }
            }
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, ACTIVITY_HISTORY_PATH, activity_buf);
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, REDEMPTION_HISTORY_PATH, redemption_buf);
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, DAILY_SUMMARY_HISTORY_PATH,
                "{\"version\":1,\"day_index\":2379,\"direct_source\":true,\"total_ns\":1800000000000,\"observed_at\":100,\"captured_at\":100,\"consumed_minutes\":30,\"consumed_available\":true,\"limited\":true,\"configured_minutes\":60,\"remaining_available\":true,\"remaining_minutes\":30,\"granted_minutes\":0,\"rule_source\":\"weekly\"}\n");
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, DAILY_SUMMARY_CURRENT_PATH,
                "{\"version\":1,\"day_index\":2380,\"direct_source\":true,\"total_ns\":2400000000000,\"observed_at\":200,\"captured_at\":200,\"consumed_minutes\":40,\"consumed_available\":true,\"limited\":true,\"configured_minutes\":60,\"remaining_available\":true,\"remaining_minutes\":20,\"granted_minutes\":0,\"rule_source\":\"weekly\"}\n");
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, DAILY_TIMELINE_HISTORY_PATH,
                "{\"version\":1,\"day_index\":2379,\"total_s\":1800,\"unattributed_s\":0,\"captured_at\":100,\"updated_at\":100,\"slots\":[[20,1800]]}\n");
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, DAILY_TIMELINE_CURRENT_PATH,
                "{\"version\":1,\"day_index\":2380,\"total_s\":2400,\"unattributed_s\":120,\"captured_at\":200,\"updated_at\":200,\"slots\":[[32,1200],[33,1080]]}\n");

            open_activity_history(&hist_ui);
            check(hist_ui.model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY &&
                  hist_ui.model.activity_overlay_tab == 0 &&
                  hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN &&
                  hist_ui.model.usage_history_range == 0 &&
                  hist_ui.model.usage_history_available &&
                  hist_ui.model.usage_days[0].timeline_available &&
                  hist_ui.model.usage_days[0].slot_seconds[32] == 1200 &&
                  hist_ui.model.usage_days[1].timeline_available &&
                  hist_ui.model.usage_days[1].slot_seconds[20] == 1800,
                  "open_activity_history loads merged summaries and timelines on tab 0");

            /* Usage tab: D-pad Up to RANGE -> Left/Right/A toggle 7/30d */
            handle_overlay_input(&hist_ui, HidNpadButton_Up);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_RANGE &&
                  hist_ui.model.activity_focus_index == 0,
                  "usage tab Up moves focus to range pills");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            check(hist_ui.model.activity_focus_index == 1 &&
                  hist_ui.model.usage_history_range == 1,
                  "usage range Right switches to 30-day range");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.usage_history_range == 0 &&
                  hist_ui.model.activity_focus_index == 0,
                  "usage range A toggles back to 7-day range");

            /* Usage tab: Up to TABS -> Right/A switches to activity log */
            handle_overlay_input(&hist_ui, HidNpadButton_Up);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TABS &&
                  hist_ui.model.activity_focus_index == 0,
                  "usage range Up moves focus to top tabs");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            check(hist_ui.model.activity_focus_index == 1,
                  "tabs Right focuses activity log tab");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.activity_overlay_tab == 1 &&
                  hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FILTER &&
                  hist_ui.model.activity_focus_index == hist_ui.model.activity_history_filter,
                  "tabs A switches to activity log and focuses active filter pill");

            /* Log tab: Left/Right cycle all 5 filter categories immediately */
            hist_ui.model.activity_history_filter = 0;
            hist_ui.model.activity_focus_index = 0;
            for (int f = 1; f <= PTC_UI_ACTIVITY_FILTER_COUNT; ++f) {
                handle_overlay_input(&hist_ui, HidNpadButton_Right);
                check(hist_ui.model.activity_history_filter == (f % PTC_UI_ACTIVITY_FILTER_COUNT) &&
                      hist_ui.model.activity_focus_index == hist_ui.model.activity_history_filter &&
                      hist_ui.model.activity_history_page == 0,
                      "activity log Right switches filter category live");
            }
            handle_overlay_input(&hist_ui, HidNpadButton_Left);
            check(hist_ui.model.activity_history_filter == PTC_UI_ACTIVITY_FILTER_COUNT - 1,
                  "activity log Left wraps to last filter category");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            check(hist_ui.model.activity_history_filter == 0,
                  "activity log Right wraps back to All filter");

            /* Log tab: Down into LIST -> open/close detail -> Down to FOOTER -> paginate via A on Next/Prev */
            handle_overlay_input(&hist_ui, HidNpadButton_Down);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_LIST &&
                  hist_ui.model.activity_focus_index == 0,
                  "activity log Down moves focus to first list row");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.activity_detail_open, "activity log A opens detail modal");
            handle_overlay_input(&hist_ui, HidNpadButton_B);
            check(!hist_ui.model.activity_detail_open &&
                  hist_ui.model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY,
                  "activity detail B closes modal without exiting history overlay");
            {
                int visible_rows = ptc_ui_activity_visible_count(&hist_ui.model);
                for (int r = 0; r < visible_rows; ++r) {
                    handle_overlay_input(&hist_ui, HidNpadButton_Down);
                }
            }
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER &&
                  hist_ui.model.activity_focus_index == 1,
                  "activity log Down moves focus to footer buttons");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            check(hist_ui.model.activity_focus_index == 2, "log footer Right moves to next page button");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.activity_history_page == 1, "log footer A advances page");
            handle_overlay_input(&hist_ui, HidNpadButton_Left);
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.activity_history_page == 0, "log footer A returns to previous page");
            handle_overlay_input(&hist_ui, HidNpadButton_L);
            check(hist_ui.model.activity_overlay_tab == 0 &&
                  hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN,
                  "activity overlay L returns to usage tab main chart focus");

            /* Usage tab: Down into TIMELINE -> step slots -> Down to FOOTER -> prev/next/toggle range via A */
            handle_overlay_input(&hist_ui, HidNpadButton_Down);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE &&
                  hist_ui.model.usage_timeline_selected_slot == 32,
                  "usage tab Down enters timeline at first active slot");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            check(hist_ui.model.usage_timeline_selected_slot == 33, "timeline Right steps to next slot");
            handle_overlay_input(&hist_ui, HidNpadButton_Left);
            check(hist_ui.model.usage_timeline_selected_slot == 32, "timeline Left returns to previous slot");
            handle_overlay_input(&hist_ui, HidNpadButton_Down);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_FOOTER &&
                  hist_ui.model.activity_focus_index == 1,
                  "usage tab Down moves focus to footer buttons");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.usage_history_selected_offset == 1, "usage footer A moves to older day");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.usage_history_selected_offset == 0, "usage footer A moves back to today");
            handle_overlay_input(&hist_ui, HidNpadButton_Right);
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.usage_history_range == 1, "usage footer A toggles to 30-day range");
            handle_overlay_input(&hist_ui, HidNpadButton_A);
            check(hist_ui.model.usage_history_range == 0, "usage footer A toggles back to 7-day range");
            handle_overlay_input(&hist_ui, HidNpadButton_Up);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_TIMELINE,
                  "usage footer Up returns focus to timeline");
            handle_overlay_input(&hist_ui, HidNpadButton_Up);
            check(hist_ui.model.activity_focus_zone == PTC_UI_ACTIVITY_FOCUS_MAIN,
                  "usage timeline Up returns focus to main chart");

            /* Usage tab: ZL/ZR step days, Y toggles 7/30 range, L/R switch tabs */
            handle_overlay_input(&hist_ui, HidNpadButton_ZL);
            check(hist_ui.model.usage_history_selected_offset == 1, "usage tab ZL moves to older day");
            handle_overlay_input(&hist_ui, HidNpadButton_ZR);
            check(hist_ui.model.usage_history_selected_offset == 0, "usage tab ZR moves back to today");
            handle_overlay_input(&hist_ui, HidNpadButton_Y);
            check(hist_ui.model.usage_history_range == 1, "usage tab Y toggles to 30-day range");
            handle_overlay_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.activity_overlay_tab == 1, "activity overlay R switches to log tab");
            /* Log tab: ZL/ZR paginate, Y cycles 5 filters */
            handle_overlay_input(&hist_ui, HidNpadButton_ZR);
            check(hist_ui.model.activity_history_page == 1, "activity log ZR advances page");
            handle_overlay_input(&hist_ui, HidNpadButton_ZL);
            check(hist_ui.model.activity_history_page == 0, "activity log ZL returns to previous page");
            for (int f = 1; f <= PTC_UI_ACTIVITY_FILTER_COUNT; ++f) {
                handle_overlay_input(&hist_ui, HidNpadButton_Y);
                check(hist_ui.model.activity_history_filter == (f % PTC_UI_ACTIVITY_FILTER_COUNT),
                      "activity log Y cycles through all filter categories");
            }
            handle_overlay_input(&hist_ui, HidNpadButton_L);
            check(hist_ui.model.activity_overlay_tab == 0, "activity overlay L switches back to usage tab");

            /* Redemption history: loads records and paginates with ZL/ZR */
            open_redemption_history(&hist_ui);
            check(hist_ui.model.overlay == PTC_UI_OVERLAY_REDEMPTION_HISTORY &&
                  hist_ui.model.redemption_history_available &&
                  hist_ui.model.redemption_history_count == 15,
                  "open_redemption_history loads records");
            handle_overlay_input(&hist_ui, HidNpadButton_ZR);
            check(hist_ui.model.redemption_history_page == 1, "redemption history ZR advances page");
            handle_overlay_input(&hist_ui, HidNpadButton_ZL);
            check(hist_ui.model.redemption_history_page == 0, "redemption history ZL returns page");

            /* Corrupt timeline degrades cleanly without crashing */
            hist_mem.storage.vtable->write_text_atomic(&hist_mem.storage, DAILY_TIMELINE_CURRENT_PATH, "not-json\n");
            open_activity_history(&hist_ui);
            check(hist_ui.model.overlay == PTC_UI_OVERLAY_ACTIVITY_HISTORY &&
                  !hist_ui.model.usage_days[0].timeline_available,
                  "corrupt current timeline degrades cleanly");

            /* Config backup overlay: L/R switch tabs */
            hist_ui.model.overlay = PTC_UI_OVERLAY_CONFIG_BACKUP;
            hist_ui.model.config_backup_tab = 0;
            handle_overlay_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.config_backup_tab == 1, "config backup R switches to tab 1");
            handle_overlay_input(&hist_ui, HidNpadButton_L);
            check(hist_ui.model.config_backup_tab == 0, "config backup L switches to tab 0");

            /* Support guide & 7-day forecast: ZL/ZR navigate, L/R do not */
            hist_ui.model.overlay = PTC_UI_OVERLAY_SUPPORT_GUIDE;
            hist_ui.model.support_guide_page = 0;
            handle_overlay_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.support_guide_page == 0, "support guide R no longer flips page");
            handle_overlay_input(&hist_ui, HidNpadButton_ZR);
            check(hist_ui.model.support_guide_page == 1, "support guide ZR advances page");
            handle_overlay_input(&hist_ui, HidNpadButton_L);
            check(hist_ui.model.support_guide_page == 1, "support guide L no longer flips page");
            handle_overlay_input(&hist_ui, HidNpadButton_ZL);
            check(hist_ui.model.support_guide_page == 0, "support guide ZL goes back page");

            hist_ui.model.overlay = PTC_UI_OVERLAY_DAY_DECISION;
            hist_ui.model.forecast_detail_day_offset = 0;
            handle_overlay_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.forecast_detail_day_offset == 0, "forecast detail R no longer steps day");
            handle_overlay_input(&hist_ui, HidNpadButton_ZR);
            check(hist_ui.model.forecast_detail_day_offset == 1, "forecast detail ZR advances day");
            handle_overlay_input(&hist_ui, HidNpadButton_L);
            check(hist_ui.model.forecast_detail_day_offset == 1, "forecast detail L no longer steps day");
            handle_overlay_input(&hist_ui, HidNpadButton_ZL);
            check(hist_ui.model.forecast_detail_day_offset == 0, "forecast detail ZL steps back day");

            /* Weekly & eye care subpages: L/R must not exit or discard dirty drafts */
            hist_ui.model.overlay = PTC_UI_OVERLAY_NONE;
            hist_ui.model.parent_page = PTC_UI_PARENT_PLAN;
            hist_ui.model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
            hist_ui.model.weekly_dirty = true;
            handle_weekly_page_input(&hist_ui, HidNpadButton_L);
            handle_weekly_page_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.plan_page == PTC_UI_PLAN_PAGE_WEEKLY && hist_ui.model.weekly_dirty,
                  "weekly subpage L/R do not exit or discard draft");

            hist_ui.model.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE;
            hist_ui.model.eye_care_dirty = true;
            hist_ui.model.draft_eye_care_policy.play_minutes = 55;
            hist_ui.model.eye_care_policy.play_minutes = 30;
            handle_eye_care_page_input(&hist_ui, HidNpadButton_L);
            handle_eye_care_page_input(&hist_ui, HidNpadButton_R);
            check(hist_ui.model.plan_page == PTC_UI_PLAN_PAGE_EYE_CARE &&
                  hist_ui.model.eye_care_dirty &&
                  hist_ui.model.draft_eye_care_policy.play_minutes == 55,
                  "eye care subpage L/R do not exit or discard draft");

            /* Inline numpad date picker & numeric fields must never invoke swkbd */
            {
                int prev_swkbd = keyboard_input_calls;
                hist_ui.model.overlay = PTC_UI_OVERLAY_NONE;
                hist_ui.model.status_loaded = true;
                hist_ui.model.day_index = 2380;
                hist_ui.model.grant_date_mode = 0;
                hist_ui.model.grant_target_day_index = 2380;
                select_grant_local_date_mode(&hist_ui, 2);
                check(keyboard_input_calls == prev_swkbd, "grant custom date does not invoke swkbd");
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_NUMPAD &&
                      hist_ui.model.numpad_purpose == PTC_UI_NUMPAD_GRANT_DATE,
                      "grant custom date opens inline date numpad");
                check(strcmp(hist_ui.model.numpad_text, "20260708") == 0,
                      "grant custom date pre-fills current date");
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                check(strcmp(hist_ui.model.numpad_text, "20260709") == 0,
                      "R button steps grant date +1 day");
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_NONE &&
                      hist_ui.model.grant_date_mode == 2 &&
                      hist_ui.model.grant_target_day_index == 2381,
                      "confirming grant date sets mode=2 and target day");

                hist_ui.model.overlay = PTC_UI_OVERLAY_SCHEDULED;
                hist_ui.model.draft_scheduled_override.start_day_index = 2380;
                hist_ui.model.draft_scheduled_override.end_day_index = 2382;
                open_date_range_start_numpad(&hist_ui, PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE);
                handle_overlay_input(&hist_ui, HidNpadButton_B);
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_SCHEDULED &&
                      hist_ui.model.draft_scheduled_override.start_day_index == 2380,
                      "canceling date start returns to scheduled overlay unchanged");
                open_date_range_start_numpad(&hist_ui, PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE);
                handle_overlay_input(&hist_ui, HidNpadButton_ZR);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_SCHEDULED &&
                      hist_ui.model.draft_scheduled_override.start_day_index == 2387 &&
                      hist_ui.model.draft_scheduled_override.end_day_index == 2389,
                      "confirming date start shifts range and returns to scheduled overlay");
                open_date_range_span_numpad(&hist_ui, PTC_UI_DATE_TARGET_SCHEDULED_OVERRIDE);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_SCHEDULED &&
                      hist_ui.model.draft_scheduled_override.end_day_index == 2390,
                      "confirming date span updates end day");

                hist_ui.model.overlay = PTC_UI_OVERLAY_NONE;
                hist_ui.model.bedtime_section = PTC_UI_BEDTIME_SCHEDULED;
                hist_ui.model.bedtime_dirty = false;
                hist_ui.model.bedtime_policy.scheduled_override.present = true;
                hist_ui.model.bedtime_policy.scheduled_override.start_day_index = 2380;
                hist_ui.model.bedtime_policy.scheduled_override.end_day_index = 2380;
                hist_ui.model.draft_bedtime_policy = hist_ui.model.bedtime_policy;
                open_date_range_start_numpad(&hist_ui, PTC_UI_DATE_TARGET_BEDTIME_SCHEDULED);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.bedtime_dirty &&
                      hist_ui.model.draft_bedtime_policy.scheduled_override.start_day_index == 2381,
                      "bedtime scheduled date start marks bedtime dirty");

                hist_ui.model.bedtime_section = PTC_UI_BEDTIME_SCHOOL;
                hist_ui.model.school_dirty = false;
                hist_ui.model.draft_school_policy.date_start = 2380;
                hist_ui.model.draft_school_policy.date_end = 2380;
                open_date_range_span_numpad(&hist_ui, PTC_UI_DATE_TARGET_SCHOOL_DATE);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.school_dirty &&
                      hist_ui.model.draft_school_policy.date_end == 2381,
                      "school date span marks school dirty");

                hist_ui.model.overlay = PTC_UI_OVERLAY_PASSCODE_EDITOR;
                snprintf(hist_ui.model.passcode_draft.code, sizeof(hist_ui.model.passcode_draft.code), "11223344");
                hist_ui.model.passcode_draft.minutes = 30;
                hist_ui.model.passcode_draft.max_uses = 1;
                hist_ui.model.passcode_draft.period_kind = PTC_PASSCODE_PERIOD_INTERVAL;
                hist_ui.model.passcode_draft.interval_days = 3;
                handle_passcode_editor_field(&hist_ui, 1);
                check(hist_ui.model.overlay == PTC_UI_OVERLAY_NUMPAD &&
                      hist_ui.model.numpad_purpose == PTC_UI_NUMPAD_PASSCODE_CODE,
                      "passcode code uses inline numpad");
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                handle_passcode_editor_field(&hist_ui, 2);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.passcode_draft.minutes == 35 &&
                      hist_ui.model.overlay == PTC_UI_OVERLAY_PASSCODE_EDITOR,
                      "passcode minutes updated via inline numpad");
                handle_passcode_editor_field(&hist_ui, 9);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.passcode_draft.max_uses == 2,
                      "passcode max_uses updated via inline numpad");
                handle_passcode_editor_field(&hist_ui, 10);
                handle_overlay_input(&hist_ui, HidNpadButton_R);
                handle_overlay_input(&hist_ui, HidNpadButton_Plus);
                check(hist_ui.model.passcode_draft.interval_days == 4,
                      "passcode interval_days updated via inline numpad");
                check(keyboard_input_calls == prev_swkbd,
                      "all passcode numeric fields avoid swkbd");
            }
        }
        free(activity_buf);
        free(redemption_buf);
    }
    printf("%s: NRO setup integration\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
