#include "nro_app_internal.h"
#include "eden_observe.h"
#include "../pin_stick_input.h"

static bool keyboard_input_initial(
    const char *header,
    const char *guide,
    char *out,
    size_t out_size,
    bool password,
    bool numeric,
    bool download_code,
    const char *initial)
{
    SwkbdConfig keyboard;
    Result result;
    if (!out || out_size == 0) {
        return false;
    }
    if (!initial) out[0] = '\0';
    result = swkbdCreate(&keyboard, 0);
    if (R_FAILED(result)) {
        return false;
    }
    if (password) {
        swkbdConfigMakePresetPassword(&keyboard);
    } else if (download_code) {
        swkbdConfigMakePresetDownloadCode(&keyboard);
    } else {
        swkbdConfigMakePresetDefault(&keyboard);
    }
    if (numeric) swkbdConfigSetType(&keyboard, SwkbdType_NumPad);
    swkbdConfigSetStringLenMin(&keyboard, 1);
    swkbdConfigSetStringLenMax(&keyboard, (u32)(out_size - 1));
    swkbdConfigSetHeaderText(&keyboard, header);
    swkbdConfigSetGuideText(&keyboard, guide);
    if (initial && initial[0]) swkbdConfigSetInitialText(&keyboard, initial);
    swkbdConfigSetOkButtonText(&keyboard, ptc_ui_text(PTC_UI_T_CONFIRM_2));
    result = swkbdShow(&keyboard, out, out_size);
    swkbdClose(&keyboard);
    return R_SUCCEEDED(result) && out[0] != '\0';
}

bool keyboard_input(
    const char *header,
    const char *guide,
    char *out,
    size_t out_size,
    bool password,
    bool numeric,
    bool download_code)
{
    return keyboard_input_initial(header, guide, out, out_size, password, numeric, download_code, NULL);
}

static bool date_range_ptrs(UiState *ui, PtcUiDateRangeTarget target, uint16_t **out_start, uint16_t **out_end)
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
    uint16_t *start = NULL;
    uint16_t *end = NULL;
    uint16_t today;
    uint16_t init_day;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint32_t duration;
    uint16_t max_start;
    char initial[16];
    if (!date_range_ptrs(ui, target, &start, &end)) return;
    today = ui->model.day_index > 0 ? ui->model.day_index : 1u;
    init_day = *start >= today ? *start : today;
    if (!ui->model.status_loaded ||
        !ptc_date_from_day_index(init_day, &year, &month, &day)) {
        snprintf(ui->model.message, sizeof(ui->model.message),
                 "%s", ptc_ui_text(PTC_UI_T_THE_HOST_DATE_HAS_NOT_BEEN_LOADED));
        return;
    }
    if (target == PTC_UI_DATE_TARGET_PASSCODE && ui->model.passcode_validity_preset == 0) {
        max_start = UINT16_MAX;
    } else {
        duration = *end >= *start ? (uint32_t)*end - *start + 1u : 1u;
        max_start = duration <= UINT16_MAX ? (uint16_t)(UINT16_MAX - duration + 1u) : today;
    }
    snprintf(initial, sizeof(initial), "%04u%02u%02u",
             (unsigned)(year % 10000u), (unsigned)(month % 100u), (unsigned)(day % 100u));
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_DATE_START, ui->model.overlay,
                       ptc_ui_text(PTC_UI_T_FORMAT_YYYYMMDD),
                       ptc_ui_text(PTC_UI_T_TODAY_OR_FUTURE_DATE_ONLY_8_DIGITS),
                       8, today, max_start, init_day);
    ui->model.numpad_date_target = target;
    ptc_ui_numpad_set_initial_text(&ui->model, initial, true);
}

void open_date_range_span_numpad(UiState *ui, PtcUiDateRangeTarget target)
{
    uint16_t *start = NULL;
    uint16_t *end = NULL;
    uint16_t s;
    uint32_t duration;
    uint16_t max_days;
    char initial[4];
    if (!date_range_ptrs(ui, target, &start, &end)) return;
    s = *start > 0 ? *start : (ui->model.day_index > 0 ? ui->model.day_index : 1u);
    if (target == PTC_UI_DATE_TARGET_PASSCODE && *end < *start) {
        *end = *start;
    }
    duration = *end >= *start ? (uint32_t)*end - *start + 1u : 1u;
    if (duration < 1u) duration = 1u;
    if (duration > 366u) duration = 366u;
    max_days = (UINT16_MAX - (uint32_t)s + 1u) < 366u
        ? (uint16_t)(UINT16_MAX - (uint32_t)s + 1u) : 366u;
    if (max_days < 1u) max_days = 1u;
    snprintf(initial, sizeof(initial), "%u", (unsigned)duration);
    ptc_ui_numpad_open(&ui->model, PTC_UI_NUMPAD_DATE_SPAN, ui->model.overlay,
                       ptc_ui_text(PTC_UI_T_ENTER_THE_DURATION_IN_DAYS),
                       ptc_ui_text(PTC_UI_T_RANGE_1_TO_366_DAYS),
                       3, 1, max_days, (uint16_t)duration);
    ui->model.numpad_date_target = target;
    ptc_ui_numpad_set_initial_text(&ui->model, initial, true);
}

static bool pin_keyboard_fallback(UiState *ui)
{
    char value[PTC_UI_PIN_MAX_DIGITS + 1];
    if (!ui) return false;
    snprintf(value, sizeof(value), "%s", ui->model.pin_text);
    ui->model.pin_keyboard_mode = true;
    if (keyboard_input_initial(ui->model.pin_title, ui->model.pin_guide,
                                value, sizeof(value), true, true, false,
                                ui->model.pin_text)) {
        snprintf(ui->model.pin_text, sizeof(ui->model.pin_text), "%s", value);
        ui->model.pin_error[0] = '\0';
        ui->model.pin_keyboard_mode = false;
        return true;
    }
    ui->model.pin_keyboard_mode = false;
    return false;
}

static void pin_latch_current_sticks(PtcPinStickState *left_state,
                                     PtcPinStickState *right_state)
{
    HidAnalogStickState current_left;
    HidAnalogStickState current_right;
    padUpdate(g_active_pad);
    current_left = padGetStickPos(g_active_pad, 0);
    current_right = padGetStickPos(g_active_pad, 1);
    ptc_pin_stick_latch_current(left_state, current_left.x, current_left.y);
    ptc_pin_stick_latch_current(right_state, current_right.x, current_right.y);
}

bool pin_input(UiState *ui, const char *title, const char *guide,
                      char *out, size_t out_size)
{
    PtcPinStickState left_stick_state;
    PtcPinStickState right_stick_state;
    HidAnalogStickState initial_left;
    HidAnalogStickState initial_right;
    int plus_samples = 0;
    int touch_plus_samples = 0;
    bool plus_was_held = false;
    bool plus_keyboard = false;
    bool touch_was_active = false;
    bool touch_plus_was_held = false;
    bool ignore_touch_until_release = false;
    int touch_x = -1;
    int touch_y = -1;
    int draw_elapsed_ms = DRAW_INTERVAL_MS;
    int audio_elapsed_ms = 0;
    HidTouchScreenState initial_touch;
    if (!ui || !out || out_size == 0 || !g_active_pad) return false;
    out[0] = '\0';
    ptc_ui_pin_open(&ui->model, title, guide);
    initial_left = padGetStickPos(g_active_pad, 0);
    initial_right = padGetStickPos(g_active_pad, 1);
    ptc_pin_stick_latch_current(&left_stick_state, initial_left.x, initial_left.y);
    ptc_pin_stick_latch_current(&right_stick_state, initial_right.x, initial_right.y);
    /* A touch that opened this PIN flow belongs to the previous page.  Do not
     * reinterpret it as a PIN digit, cancel, confirm, or keyboard action. */
    ignore_touch_until_release =
        hidGetTouchScreenStates(&initial_touch, 1) && initial_touch.count > 0;
    touch_was_active = ignore_touch_until_release;
    int64_t loop_at_ms = ptc_ui_anim_now_ms();
    while (appletMainLoop() && !ui->exit_requested) {
        u64 buttons_down;
        u64 buttons_held;
        HidAnalogStickState left;
        HidAnalogStickState right;
        bool touch_active;
        bool touch_allowed;
        HidTouchScreenState touch;
        int left_digit;
        int right_digit;
        int digit;
        int elapsed_ms = ptc_loop_elapsed_ms(&loop_at_ms, ptc_ui_anim_now_ms());
        padUpdate(g_active_pad);
        buttons_down = padGetButtonsDown(g_active_pad);
        buttons_held = padGetButtons(g_active_pad);
        left = padGetStickPos(g_active_pad, 0);
        right = padGetStickPos(g_active_pad, 1);
        touch_active = hidGetTouchScreenStates(&touch, 1) && touch.count > 0;
        if (input_owner_blocks(ui, buttons_down || buttons_held || touch_active ||
                abs(left.x) > STICK_DEADZONE || abs(left.y) > STICK_DEADZONE ||
                abs(right.x) > STICK_DEADZONE || abs(right.y) > STICK_DEADZONE)) {
            buttons_down = buttons_held = 0;
            memset(&left, 0, sizeof(left));
            memset(&right, 0, sizeof(right));
            touch_active = touch_was_active = touch_plus_was_held = false;
            ignore_touch_until_release = true;
            ptc_pin_stick_init(&left_stick_state);
            ptc_pin_stick_init(&right_stick_state);
            plus_samples = touch_plus_samples = 0;
            plus_was_held = plus_keyboard = false;
        }
#ifdef PLAYWISE_EDEN
        ptc_eden_observe_input(buttons_held != 0 || touch_active);
#endif
        left_digit = ptc_pin_stick_update(&left_stick_state, left.x, left.y, elapsed_ms);
        right_digit = ptc_pin_stick_update(&right_stick_state, right.x, right.y, elapsed_ms);
        if (left_digit >= 0) {
            ptc_ui_pin_append(&ui->model, left_digit);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        } else if (right_digit >= 0 && !left_stick_state.active) {
            ptc_ui_pin_append(&ui->model, right_digit);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        }
        digit = -1;
        if (buttons_down & HidNpadButton_Up) digit = ptc_ui_pin_digit_from_button(0);
        else if (buttons_down & HidNpadButton_Right) digit = ptc_ui_pin_digit_from_button(1);
        else if (buttons_down & HidNpadButton_Down) digit = ptc_ui_pin_digit_from_button(2);
        else if (buttons_down & HidNpadButton_Left) digit = ptc_ui_pin_digit_from_button(3);
        if (digit >= 0) {
            ptc_ui_pin_append(&ui->model, digit);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        }
        if (buttons_down & HidNpadButton_X) {
            ptc_ui_pin_append(&ui->model, 0);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        }
        if (buttons_down & HidNpadButton_Y) {
            ptc_ui_pin_append(&ui->model, 9);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        }
        if (buttons_down & HidNpadButton_ZL) {
            ptc_ui_pin_backspace(&ui->model);
            ptc_audio_play(PTC_SE_KEYSTROKE);
        }
        if (buttons_down & HidNpadButton_B) {
            ptc_audio_play(PTC_SE_CANCEL);
            ptc_ui_pin_finish(&ui->model);
            return false;
        }

        if (buttons_held & HidNpadButton_Plus) {
            if (!plus_was_held) plus_samples = 0;
            if (plus_samples < PIN_KEYBOARD_HOLD_TICKS) ++plus_samples;
            if (plus_samples >= PIN_KEYBOARD_HOLD_TICKS && !plus_keyboard) {
                plus_keyboard = true;
                (void)pin_keyboard_fallback(ui);
                pin_latch_current_sticks(&left_stick_state, &right_stick_state);
                loop_at_ms = ptc_ui_anim_now_ms();
                /* The system keyboard may leave a finger down on the PIN workbench. */
                ignore_touch_until_release = true;
                touch_plus_was_held = false;
                touch_plus_samples = 0;
            }
        } else {
            if (plus_was_held && !plus_keyboard) {
                if (ptc_ui_pin_validate(&ui->model)) {
                    ptc_audio_play(PTC_SE_CONFIRM);
                    snprintf(out, out_size, "%s", ui->model.pin_text);
                    ptc_ui_pin_finish(&ui->model);
                    return true;
                } else {
                    ptc_audio_play(PTC_SE_ERROR);
                }
            }
            plus_samples = 0;
            plus_keyboard = false;
        }
        plus_was_held = (buttons_held & HidNpadButton_Plus) != 0;

        touch_allowed = ptc_ui_touch_after_entry_allowed(&ignore_touch_until_release, touch_active);
        if (!touch_allowed) {
            if (!touch_active) touch_was_active = false;
        } else if (touch_active) {
            touch_x = (int)touch.touches[0].x;
            touch_y = (int)touch.touches[0].y;
            PtcUiRect confirm = ptc_ui_pin_confirm_rect();
            if ((touch_plus_was_held || !touch_was_active) &&
                ptc_ui_rect_contains(confirm, touch_x, touch_y)) {
                if (!touch_plus_was_held) ptc_ui_note_touch(confirm);
                touch_plus_was_held = true;
                if (++touch_plus_samples >= PIN_KEYBOARD_HOLD_TICKS) {
                    (void)pin_keyboard_fallback(ui);
                    pin_latch_current_sticks(&left_stick_state, &right_stick_state);
                    loop_at_ms = ptc_ui_anim_now_ms();
                    touch_plus_samples = 0;
                    touch_plus_was_held = false;
                    ignore_touch_until_release = true;
                }
            } else {
                if (touch_plus_was_held) {
                    /* A drag out cancels this gesture, including a later drag back in. */
                    touch_plus_samples = 0;
                    touch_plus_was_held = false;
                } else if (!touch_was_active) {
                    PtcUiHit hit = ptc_ui_hit_test(&ui->model, touch_x, touch_y);
                    if (hit.kind == PTC_UI_HIT_PIN_KEY) {
                        ptc_audio_play(PTC_SE_KEYSTROKE);
                        ptc_ui_pin_append(&ui->model, hit.index);
                        ptc_ui_note_touch(ptc_ui_pin_key_rect(hit.index));
                    } else if (hit.kind == PTC_UI_HIT_PIN_BACKSPACE) {
                        ptc_audio_play(PTC_SE_KEYSTROKE);
                        ptc_ui_pin_backspace(&ui->model);
                    } else if (hit.kind == PTC_UI_HIT_PIN_CANCEL) {
                        ptc_audio_play(PTC_SE_CANCEL);
                        ptc_ui_pin_finish(&ui->model);
                        return false;
                    } else if (hit.kind == PTC_UI_HIT_PIN_KEYBOARD) {
                        ptc_ui_note_touch(ptc_ui_pin_keyboard_rect());
                        ptc_audio_play(PTC_SE_POPUP);
                        (void)pin_keyboard_fallback(ui);
                        pin_latch_current_sticks(&left_stick_state, &right_stick_state);
                        loop_at_ms = ptc_ui_anim_now_ms();
                        ignore_touch_until_release = true;
                    }
                }
            }
        } else if (touch_plus_was_held) {
            if (ptc_ui_pin_validate(&ui->model)) {
                ptc_audio_play(PTC_SE_CONFIRM);
                snprintf(out, out_size, "%s", ui->model.pin_text);
                ptc_ui_pin_finish(&ui->model);
                return true;
            }
            ptc_audio_play(PTC_SE_ERROR);
            touch_plus_samples = 0;
            touch_plus_was_held = false;
        }
        if (touch_allowed) touch_was_active = touch_active;
        audio_elapsed_ms = ptc_loop_add_ms(audio_elapsed_ms, elapsed_ms);
        if (audio_elapsed_ms >= BACKGROUND_POLL_INTERVAL_MS) {
            ptc_audio_poll();
            audio_elapsed_ms = 0;
        }
        draw_elapsed_ms = ptc_loop_add_ms(draw_elapsed_ms, elapsed_ms);
        if (draw_elapsed_ms >= (ui->animating ? DRAW_INTERVAL_FAST_MS : DRAW_INTERVAL_MS)) {
            ui->animating = update_animations(&ui->model);
            draw(ui);
            draw_elapsed_ms = 0;
        }
        svcSleepThread(INPUT_LOOP_SLEEP_NS);
    }
    ptc_ui_pin_finish(&ui->model);
    return false;
}

void edit_overlay_minutes(UiState *ui)
{
    char guide[96];
    snprintf(guide, sizeof(guide), ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY_TOTAL_RANGE),
             (unsigned int)ui->model.minimum_minutes, (unsigned int)ui->model.maximum_minutes);
    ptc_ui_numpad_open(
        &ui->model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_MINUTES,
        ui->model.overlay_title, guide, 4,
        ui->model.minimum_minutes, ui->model.maximum_minutes, ui->model.draft_minutes);
}

void edit_weekly_minutes(UiState *ui)
{
    const char *WEEKDAYS[] = {ptc_ui_text(PTC_UI_T_SUNDAY), ptc_ui_text(PTC_UI_T_MONDAY), ptc_ui_text(PTC_UI_T_TUESDAY), ptc_ui_text(PTC_UI_T_WEDNESDAY), ptc_ui_text(PTC_UI_T_THURSDAY), ptc_ui_text(PTC_UI_T_FRIDAY), ptc_ui_text(PTC_UI_T_SATURDAY)};
    PtcDayRule *day;
    if (weekly_editing_blocked(ui)) {
        return;
    }
    day = &ui->model.draft_week[ui->model.editor_index];
    if (day->mode == PTC_RULE_MODE_LIMIT) {
        char title[64];
        char guide[128];
        snprintf(title, sizeof(title), ptc_ui_text(PTC_UI_T_SET_WEEKLY_QUOTA_FOR_S), WEEKDAYS[ui->model.editor_index]);
        snprintf(guide, sizeof(guide), "%s", ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY_TOTALING_1));
        ptc_ui_numpad_open(
            &ui->model, PTC_UI_NUMPAD_WEEKLY_MINUTES, PTC_UI_OVERLAY_NONE,
            title, guide, 4, 1, 1440, day->minutes);
    }
}
