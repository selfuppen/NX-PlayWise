#include "ui_input_state.h"
#include "ptc_audio.h"
#include "../pin_stick_input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/time/ptc_time.h"
#include "../../common/token/passcode.h"

const char *ptc_ui_shortcut_common_label(int index)
{
    const char *labels[] = {
        "L + R", ptc_ui_text(PTC_UI_T_L_R_UP), ptc_ui_text(PTC_UI_T_L_R_DOWN), ptc_ui_text(PTC_UI_T_L_R_LEFT), ptc_ui_text(PTC_UI_T_L_R_RIGHT), "L + R + Plus(+)", "L + R + Minus(-)",
        "ZL + ZR", ptc_ui_text(PTC_UI_T_ZL_ZR_UP), ptc_ui_text(PTC_UI_T_ZL_ZR_DOWN), ptc_ui_text(PTC_UI_T_ZL_ZR_LEFT), ptc_ui_text(PTC_UI_T_ZL_ZR_RIGHT), "ZL + ZR + Plus(+)", "ZL + ZR + Minus(-)"
    };
    if (index < 0 || index >= PTC_UI_SHORTCUT_PRESET_COUNT) {
        return ptc_ui_text(PTC_UI_T_NOT_SELECTED);
    }
    return labels[index];
}

bool ptc_ui_shortcut_mask_held(uint64_t configured_mask, uint64_t buttons)
{
    return configured_mask != 0 && (buttons & configured_mask) == configured_mask;
}

bool ptc_ui_shortcut_chord_blocking(
    uint64_t configured_mask, uint64_t modifier_mask, uint64_t buttons)
{
    uint64_t chord_modifiers;
    uint64_t overlap;
    if (configured_mask == 0) return false;
    if ((buttons & configured_mask) == configured_mask) return true;
    /* Chords with a shoulder prefix (L+R / ZL+ZR) only suppress ordinary child
     * inputs once a prefix shoulder is held, so standalone directions/Plus still work. */
    chord_modifiers = configured_mask & modifier_mask;
    if (chord_modifiers != 0) {
        return (buttons & chord_modifiers) != 0;
    }
    /* Legacy custom masks without shoulders block only when multiple chord members are held. */
    overlap = buttons & configured_mask;
    return (overlap & (overlap - 1)) != 0;
}

uint64_t ptc_ui_stick_direction_mask(
    int x, int y, int deadzone,
    uint64_t left_bit, uint64_t right_bit, uint64_t up_bit, uint64_t down_bit)
{
    long long ax = x < 0 ? -(long long)x : (long long)x;
    long long ay = y < 0 ? -(long long)y : (long long)y;
    long long limit = deadzone < 0 ? 0 : (long long)deadzone;
    if (ax <= limit && ay <= limit) return 0;
    /* Emit only the dominant cardinal axis so slight diagonal stick tilt does
     * not get swallowed by single-branch horizontal handlers. */
    if (ax > ay) return x > 0 ? right_bit : left_bit;
    return y > 0 ? up_bit : down_bit;
}

bool ptc_ui_shortcut_hold_update(PtcUiShortcutHoldState *state, bool combo_held, int required_samples)
{
    if (!state || required_samples <= 0) return false;
    if (!combo_held) {
        state->held_samples = 0;
        state->latched = false;
        return false;
    }
    if (state->latched) return false;
    if (state->held_samples < required_samples) ++state->held_samples;
    if (state->held_samples < required_samples) return false;
    state->latched = true;
    return true;
}

bool ptc_ui_single_button_release_update(
    bool *pending, uint64_t button, uint64_t down, uint64_t held, bool eligible)
{
    if (!pending || button == 0) return false;
    /* A chord must never fall back to the standalone action when its members
     * are released in different frames, even if the modifier is released first. */
    if (!eligible || (held & ~button) != 0) {
        *pending = false;
        return false;
    }
    if ((down & button) != 0 && (held & button) != 0) *pending = true;
    if (*pending && (held & button) == 0) {
        *pending = false;
        return true;
    }
    return false;
}

bool ptc_ui_confirm_hold_update(PtcUiConfirmHoldState *state, bool held, int64_t now_ms, int required_ms)
{
    int64_t elapsed;
    if (!state || required_ms <= 0) return false;
    if (!held) {
        state->started_ms = 0;
        state->holding = false;
        state->completed = false;
        return false;
    }
    if (state->completed) return false;
    if (!state->holding) {
        state->started_ms = now_ms;
        state->holding = true;
        return false;
    }
    if (now_ms < state->started_ms) {
        /* A monotonic clock should not move backwards. Restart safely if the
         * platform clock is replaced or reset while the button is held. */
        state->started_ms = now_ms;
        return false;
    }
    elapsed = now_ms - state->started_ms;
    if (elapsed < required_ms) return false;
    state->completed = true;
    return true;
}

bool ptc_ui_touch_after_entry_allowed(bool *ignore_until_release, bool touch_active)
{
    if (!ignore_until_release) return false;
    if (*ignore_until_release) {
        if (!touch_active) *ignore_until_release = false;
        return false;
    }
    return true;
}

uint16_t ptc_ui_confirm_hold_progress(const PtcUiConfirmHoldState *state, int64_t now_ms, int required_ms)
{
    int64_t elapsed;
    int64_t progress;
    if (!state || required_ms <= 0 || !state->holding) return 0;
    if (state->completed) return 1000;
    if (now_ms < state->started_ms) return 0;
    elapsed = now_ms - state->started_ms;
    progress = elapsed * 1000 / required_ms;
    return (uint16_t)(progress > 1000 ? 1000 : progress);
}

bool ptc_ui_overlay_primary_uses_plus(PtcUiOverlay overlay)
{
    switch (overlay) {
    case PTC_UI_OVERLAY_MINUTES:
    case PTC_UI_OVERLAY_WEEKLY:
    case PTC_UI_OVERLAY_NUMPAD:
    case PTC_UI_OVERLAY_CREDENTIAL:
    case PTC_UI_OVERLAY_WEEKLY_LEAVE:
    case PTC_UI_OVERLAY_SHORTCUT_MANAGER:
    case PTC_UI_OVERLAY_WEEKLY_BULK:
    case PTC_UI_OVERLAY_MINUTE_EDITOR:
    case PTC_UI_OVERLAY_SCHEDULED:
    case PTC_UI_OVERLAY_AUTONOMY:
    case PTC_UI_OVERLAY_EYE_CARE:
    case PTC_UI_OVERLAY_BEDTIME:
    case PTC_UI_OVERLAY_BEDTIME_WINDOW:
    case PTC_UI_OVERLAY_BEDTIME_SPECIAL:
        return true;
    default:
        return false;
    }
}

uint16_t ptc_ui_adjust_minutes(uint16_t value, int delta, uint16_t minimum, uint16_t maximum)
{
    int adjusted = (int)value + delta;
    if (adjusted < (int)minimum) {
        adjusted = minimum;
    }
    if (adjusted > (int)maximum) {
        adjusted = maximum;
    }
    if (adjusted < 0) {
        adjusted += 1440;
    }
    return (uint16_t)adjusted;
}

bool ptc_ui_parse_minutes(const char *text, uint16_t minimum, uint16_t maximum, uint16_t *out)
{
    unsigned long value;
    const char *p;
    if (!text || !out || !text[0]) {
        return false;
    }
    for (p = text; *p; ++p) {
        if (*p < '0' || *p > '9') {
            return false;
        }
    }
    value = strtoul(text, NULL, 10);
    if (value < minimum || value > maximum) {
        return false;
    }
    *out = (uint16_t)value;
    return true;
}

uint16_t ptc_ui_clamp_persisted_rule_minutes(int value)
{
    if (value < 1) return 1;
    if (value > 1440) return 1440;
    return (uint16_t)value;
}

static bool parse_fixed_digits(const char *text, size_t length, unsigned long *out)
{
    size_t index;
    if (!text || !out || strlen(text) != length) return false;
    for (index = 0; index < length; ++index) {
        if (text[index] < '0' || text[index] > '9') return false;
    }
    *out = strtoul(text, NULL, 10);
    return true;
}

bool ptc_ui_parse_date_yyyymmdd(const char *text, uint16_t today_day_index, uint16_t *out_day_index)
{
    unsigned long value;
    uint16_t day_index;
    if (!out_day_index || !parse_fixed_digits(text, 8, &value) ||
        !ptc_day_index_from_date((uint16_t)(value / 10000UL),
                                 (uint8_t)((value / 100UL) % 100UL),
                                 (uint8_t)(value % 100UL), &day_index) ||
        day_index < today_day_index) {
        return false;
    }
    *out_day_index = day_index;
    return true;
}

bool ptc_ui_parse_time_hhmm(const char *text, uint16_t *out_minute_of_day)
{
    unsigned long value;
    unsigned long hours;
    unsigned long minutes;
    if (!out_minute_of_day || !parse_fixed_digits(text, 4, &value)) return false;
    hours = value / 100UL;
    minutes = value % 100UL;
    if (hours > 23UL || minutes > 59UL) return false;
    *out_minute_of_day = (uint16_t)(hours * 60UL + minutes);
    return true;
}

bool ptc_ui_parse_span_days(const char *text, uint16_t *out_days)
{
    return ptc_ui_parse_minutes(text, 1, 366, out_days);
}

bool ptc_ui_grant_minutes_legal(uint16_t minutes, uint16_t maximum)
{
    if (minutes == 0 || minutes > maximum) return false;
    if (minutes <= 4) return true;
    if (minutes <= 120) return minutes % 5 == 0;
    return minutes == 150 || minutes == 180 || minutes == 210 || minutes == 240;
}

static bool duration_purpose(PtcUiNumpadPurpose purpose)
{
    return purpose == PTC_UI_NUMPAD_MINUTES ||
        purpose == PTC_UI_NUMPAD_WEEKLY_MINUTES ||
        purpose == PTC_UI_NUMPAD_HOLIDAY_MINUTES ||
        purpose == PTC_UI_NUMPAD_MAKEUP_MINUTES ||
        purpose == PTC_UI_NUMPAD_SCHEDULED_MINUTES ||
        purpose == PTC_UI_NUMPAD_GRANT_MINUTES ||
        purpose == PTC_UI_NUMPAD_BEDTIME_TIME || purpose == PTC_UI_NUMPAD_SCHOOL_TIME ||
        purpose == PTC_UI_NUMPAD_EYE_CARE_PLAY ||
        purpose == PTC_UI_NUMPAD_EYE_CARE_REST || purpose == PTC_UI_NUMPAD_DOCK_MINUTES;
}

static bool parse_duration_component(const char *text, unsigned int maximum, unsigned int *out)
{
    const char *p;
    unsigned long value;
    if (!text || !text[0] || !out) return false;
    for (p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    value = strtoul(text, NULL, 10);
    if (value > maximum) return false;
    *out = (unsigned int)value;
    return true;
}

bool ptc_ui_duration_value(const PtcUiModel *model, uint16_t *out_value)
{
    unsigned int hours;
    unsigned int minutes;
    unsigned int total;
    if (!model || !out_value || !duration_purpose(model->numpad_purpose) ||
        !parse_duration_component(model->duration_hours_text,
                                  model->numpad_purpose == PTC_UI_NUMPAD_BEDTIME_TIME ? 23 : 24,
                                  &hours) ||
        !parse_duration_component(model->duration_minutes_text, 59, &minutes)) {
        return false;
    }
    total = hours * 60U + minutes;
    if (total < model->numpad_minimum || total > model->numpad_maximum) return false;
    *out_value = (uint16_t)total;
    return true;
}

static void set_duration_value(PtcUiModel *model, uint16_t value)
{
    if (!model) return;
    snprintf(model->duration_hours_text, sizeof(model->duration_hours_text), "%u",
             (unsigned int)(value / 60U));
    snprintf(model->duration_minutes_text, sizeof(model->duration_minutes_text), "%u",
             (unsigned int)(value % 60U));
    model->numpad_current = value;
}

void ptc_ui_duration_select_field(PtcUiModel *model, PtcUiDurationField field)
{
    if (!model || !duration_purpose(model->numpad_purpose) ||
        (field != PTC_UI_DURATION_HOURS && field != PTC_UI_DURATION_MINUTES)) return;
    model->duration_field = field;
    model->numpad_error[0] = '\0';
}

void ptc_ui_duration_toggle_field(PtcUiModel *model)
{
    if (!model || !duration_purpose(model->numpad_purpose)) return;
    ptc_ui_duration_select_field(model, model->duration_field == PTC_UI_DURATION_HOURS
        ? PTC_UI_DURATION_MINUTES : PTC_UI_DURATION_HOURS);
}

bool ptc_ui_duration_step_field(PtcUiModel *model, int step)
{
    unsigned int hours = 0;
    unsigned int minutes = 0;
    int total;
    int direction;

    if (!model || !duration_purpose(model->numpad_purpose) || step == 0) return false;

    if (!parse_duration_component(model->duration_hours_text, 24, &hours) ||
        !parse_duration_component(model->duration_minutes_text, 59, &minutes)) {
        hours = model->numpad_current / 60U;
        minutes = model->numpad_current % 60U;
    }

    total = (int)(hours * 60U + minutes);
    direction = step > 0 ? 1 : -1;
    total += model->duration_field == PTC_UI_DURATION_HOURS ? direction * 60 : step;
    if (model->numpad_purpose == PTC_UI_NUMPAD_BEDTIME_TIME) {
        total %= 1440;
        if (total < 0) total += 1440;
    } else if (total < (int)model->numpad_minimum) {
        total = (int)model->numpad_minimum;
    } else if (total > (int)model->numpad_maximum) {
        total = (int)model->numpad_maximum;
    }
    if (model->numpad_purpose == PTC_UI_NUMPAD_GRANT_MINUTES &&
        !ptc_ui_grant_minutes_legal((uint16_t)total, model->numpad_maximum)) {
        int candidate = total;
        while (candidate >= (int)model->numpad_minimum &&
               candidate <= (int)model->numpad_maximum &&
               !ptc_ui_grant_minutes_legal((uint16_t)candidate, model->numpad_maximum)) {
            candidate += direction;
        }
        if (candidate < (int)model->numpad_minimum || candidate > (int)model->numpad_maximum) {
            candidate = (int)model->numpad_current;
        }
        total = candidate;
    }
    set_duration_value(model, (uint16_t)total);
    model->duration_hours_replace_on_input = false;
    model->duration_minutes_replace_on_input = false;
    model->numpad_error[0] = '\0';
    return true;
}

int ptc_ui_value_repeat_update(
    PtcUiValueRepeatState *state,
    int direction,
    bool hour_field,
    int64_t now_ms)
{
    int64_t elapsed;
    int magnitude;
    int interval_ms;

    if (!state) return 0;
    if (direction == 0) {
        memset(state, 0, sizeof(*state));
        return 0;
    }
    direction = direction > 0 ? 1 : -1;
    if (state->direction != direction || now_ms < state->started_ms) {
        state->direction = direction;
        state->started_ms = now_ms;
        state->next_step_ms = now_ms + 300;
        return direction;
    }
    if (now_ms < state->next_step_ms) return 0;

    elapsed = now_ms - state->started_ms;
    if (elapsed >= 1400) {
        magnitude = hour_field ? 1 : 15;
        interval_ms = 33;
    } else if (elapsed >= 700) {
        magnitude = hour_field ? 1 : 5;
        interval_ms = 67;
    } else {
        magnitude = 1;
        interval_ms = 100;
    }
    state->next_step_ms = now_ms + interval_ms;
    return direction * magnitude;
}

void ptc_ui_numpad_open(
    PtcUiModel *model,
    PtcUiNumpadPurpose purpose,
    PtcUiOverlay return_overlay,
    const char *title,
    const char *guide,
    uint8_t max_digits,
    uint16_t minimum,
    uint16_t maximum,
    uint16_t current)
{
    if (!model || purpose == PTC_UI_NUMPAD_NONE || max_digits == 0 || max_digits > 8) {
        return;
    }
    model->overlay = PTC_UI_OVERLAY_NUMPAD;
    model->numpad_purpose = purpose;
    model->numpad_return_overlay = return_overlay;
    model->numpad_text[0] = '\0';
    model->numpad_cursor = 0;
    model->numpad_max_digits = max_digits;
    model->numpad_minimum = minimum;
    model->numpad_maximum = maximum;
    model->numpad_current = current;
    model->numpad_replace_on_input = false;
    model->duration_scroll_dir = 0;
    model->duration_scroll_anim_ticks = 0;
    model->duration_step_feedback = 1;
    model->confirm_hold_required = false;
    if (duration_purpose(purpose)) {
        set_duration_value(model, current);
        model->duration_field = PTC_UI_DURATION_MINUTES;
        model->duration_hours_replace_on_input = true;
        model->duration_minutes_replace_on_input = true;
        model->overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
    }
    model->numpad_error[0] = '\0';
    snprintf(model->numpad_title, sizeof(model->numpad_title), "%s", title ? title : ptc_ui_text(PTC_UI_T_DIGITAL_INPUT));
    snprintf(model->numpad_guide, sizeof(model->numpad_guide), "%s", guide ? guide : ptc_ui_text(PTC_UI_T_USE_THE_ARROW_KEYS_OR_JOYSTICK_TO));
    ptc_audio_play(PTC_SE_POPUP);
}

bool ptc_ui_numpad_is_date(PtcUiNumpadPurpose purpose)
{
    return purpose == PTC_UI_NUMPAD_GRANT_DATE ||
        purpose == PTC_UI_NUMPAD_DATE_START;
}

bool ptc_ui_numpad_is_integer(PtcUiNumpadPurpose purpose)
{
    return purpose == PTC_UI_NUMPAD_DATE_SPAN ||
        purpose == PTC_UI_NUMPAD_PASSCODE_MINUTES ||
        purpose == PTC_UI_NUMPAD_PASSCODE_MAX_USES ||
        purpose == PTC_UI_NUMPAD_PASSCODE_INTERVAL;
}

int ptc_ui_numpad_quick_delta(PtcUiNumpadPurpose purpose, int index)
{
    static const int DATE_OR_DAY_DELTAS[4] = {-7, -1, 1, 7};
    static const int MINUTE_DELTAS[4] = {-15, -5, 5, 15};
    static const int USES_DELTAS[4] = {-5, -1, 1, 5};
    if (index < 0 || index >= 4) return 0;
    if (ptc_ui_numpad_is_date(purpose) ||
        purpose == PTC_UI_NUMPAD_DATE_SPAN ||
        purpose == PTC_UI_NUMPAD_PASSCODE_INTERVAL) {
        return DATE_OR_DAY_DELTAS[index];
    }
    if (purpose == PTC_UI_NUMPAD_PASSCODE_MINUTES) return MINUTE_DELTAS[index];
    if (purpose == PTC_UI_NUMPAD_PASSCODE_MAX_USES) return USES_DELTAS[index];
    return 0;
}

void ptc_ui_numpad_set_initial_text(PtcUiModel *model, const char *initial, bool replace_on_input)
{
    size_t max_len;
    size_t len;
    if (!model) return;
    max_len = model->numpad_max_digits;
    if (max_len >= sizeof(model->numpad_text)) max_len = sizeof(model->numpad_text) - 1u;
    if (initial && initial[0]) {
        len = strlen(initial);
        if (len > max_len) len = max_len;
        memcpy(model->numpad_text, initial, len);
        model->numpad_text[len] = '\0';
    } else {
        model->numpad_text[0] = '\0';
    }
    model->numpad_replace_on_input = replace_on_input && model->numpad_text[0] != '\0';
    model->numpad_error[0] = '\0';
}

void ptc_ui_numpad_step_value(PtcUiModel *model, int delta)
{
    if (!model || model->overlay != PTC_UI_OVERLAY_NUMPAD || delta == 0) return;
    if (ptc_ui_numpad_is_date(model->numpad_purpose)) {
        uint16_t cur = model->numpad_current;
        uint16_t parsed;
        uint16_t year;
        uint8_t month;
        uint8_t day;
        int min_v = (int)model->numpad_minimum;
        int max_v = model->numpad_maximum > 0 ? (int)model->numpad_maximum : (int)UINT16_MAX;
        int next;
        if (ptc_ui_parse_date_yyyymmdd(model->numpad_text, 0, &parsed)) cur = parsed;
        if (cur < min_v) cur = (uint16_t)min_v;
        if (max_v < min_v) max_v = min_v;
        next = (int)cur + delta;
        if (next < min_v) next = min_v;
        if (next > max_v) next = max_v;
        if (ptc_date_from_day_index((uint16_t)next, &year, &month, &day)) {
            char tmp[16];
            snprintf(tmp, sizeof(tmp), "%04u%02u%02u",
                     (unsigned)(year % 10000u), (unsigned)(month % 100u), (unsigned)(day % 100u));
            snprintf(model->numpad_text, sizeof(model->numpad_text), "%.8s", tmp);
            model->numpad_current = (uint16_t)next;
            model->numpad_replace_on_input = true;
            model->numpad_error[0] = '\0';
        }
    } else if (ptc_ui_numpad_is_integer(model->numpad_purpose)) {
        uint16_t cur = model->numpad_current;
        uint16_t parsed;
        int min_v = (int)model->numpad_minimum;
        int max_v = model->numpad_maximum > 0 ? (int)model->numpad_maximum : (int)UINT16_MAX;
        int next;
        if (ptc_ui_parse_minutes(model->numpad_text, 0, UINT16_MAX, &parsed)) cur = parsed;
        if (max_v < min_v) max_v = min_v;
        next = (int)cur + delta;
        if (next < min_v) next = min_v;
        if (next > max_v) next = max_v;
        snprintf(model->numpad_text, sizeof(model->numpad_text), "%u", (unsigned)next);
        model->numpad_current = (uint16_t)next;
        model->numpad_replace_on_input = true;
        model->numpad_error[0] = '\0';
    }
}

void ptc_ui_numpad_move(PtcUiModel *model, int horizontal, int vertical)
{
    int row;
    int column;
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return;
    }
    row = model->numpad_cursor / 3;
    column = model->numpad_cursor % 3;
    if (horizontal != 0) {
        column = (column + (horizontal > 0 ? 1 : 2)) % 3;
    }
    if (vertical != 0) {
        row = (row + (vertical > 0 ? 1 : 3)) % 4;
    }
    model->numpad_cursor = row * 3 + column;
}

void ptc_ui_numpad_backspace(PtcUiModel *model)
{
    char *text;
    bool *replace;
    size_t length;
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return;
    }
    if (duration_purpose(model->numpad_purpose)) {
        text = model->duration_field == PTC_UI_DURATION_HOURS
            ? model->duration_hours_text : model->duration_minutes_text;
        replace = model->duration_field == PTC_UI_DURATION_HOURS
            ? &model->duration_hours_replace_on_input : &model->duration_minutes_replace_on_input;
    } else {
        text = model->numpad_text;
        replace = &model->numpad_replace_on_input;
    }
    if (*replace) {
        text[0] = '\0';
        *replace = false;
        return;
    }
    length = strlen(text);
    if (length > 0) {
        text[length - 1] = '\0';
    }
    model->numpad_error[0] = '\0';
}

void ptc_ui_numpad_clear(PtcUiModel *model)
{
    char *text;
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return;
    }
    if (duration_purpose(model->numpad_purpose)) {
        text = model->duration_field == PTC_UI_DURATION_HOURS
            ? model->duration_hours_text : model->duration_minutes_text;
        text[0] = '\0';
        if (model->duration_field == PTC_UI_DURATION_HOURS) model->duration_hours_replace_on_input = false;
        else model->duration_minutes_replace_on_input = false;
    } else {
        model->numpad_text[0] = '\0';
        model->numpad_replace_on_input = false;
    }
    model->numpad_error[0] = '\0';
}

void ptc_ui_numpad_adjust(PtcUiModel *model, int delta)
{
    uint16_t value;
    int direction;
    if (!model || !duration_purpose(model->numpad_purpose)) {
        return;
    }
    value = model->numpad_current;
    if (ptc_ui_duration_value(model, &value)) {
        /* A quick adjustment commits any complete value already typed. */
    }
    if (model->numpad_purpose == PTC_UI_NUMPAD_BEDTIME_TIME) {
        int wrapped = ((int)value + delta) % 1440;
        if (wrapped < 0) wrapped += 1440;
        value = (uint16_t)wrapped;
    } else {
        value = ptc_ui_adjust_minutes(
            value, delta, model->numpad_minimum, model->numpad_maximum);
    }
    if (model->numpad_purpose == PTC_UI_NUMPAD_GRANT_MINUTES &&
        !ptc_ui_grant_minutes_legal(value, model->numpad_maximum)) {
        int candidate = value;
        direction = delta > 0 ? 1 : -1;
        while (candidate >= (int)model->numpad_minimum &&
               candidate <= (int)model->numpad_maximum &&
               !ptc_ui_grant_minutes_legal((uint16_t)candidate, model->numpad_maximum)) {
            candidate += direction;
        }
        if (candidate >= (int)model->numpad_minimum && candidate <= (int)model->numpad_maximum)
            value = (uint16_t)candidate;
        else value = model->numpad_current;
    }
    set_duration_value(model, value);
    model->duration_hours_replace_on_input = false;
    model->duration_minutes_replace_on_input = false;
    model->numpad_error[0] = '\0';
}

void ptc_ui_duration_set_minutes(PtcUiModel *model, uint16_t minutes)
{
    if (!model || !duration_purpose(model->numpad_purpose)) return;
    if (minutes < model->numpad_minimum) minutes = model->numpad_minimum;
    if (minutes > model->numpad_maximum) minutes = model->numpad_maximum;
    set_duration_value(model, minutes);
    model->duration_hours_replace_on_input = true;
    model->duration_minutes_replace_on_input = true;
    model->numpad_error[0] = '\0';
}

void ptc_ui_numpad_activate(PtcUiModel *model)
{
    char *text;
    bool *replace;
    size_t capacity;
    size_t length;
    int digit;
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return;
    }
    if (model->numpad_cursor == 9) {
        ptc_ui_numpad_backspace(model);
        return;
    }
    if (model->numpad_cursor == 11) {
        ptc_ui_numpad_clear(model);
        return;
    }
    if (duration_purpose(model->numpad_purpose)) {
        text = model->duration_field == PTC_UI_DURATION_HOURS
            ? model->duration_hours_text : model->duration_minutes_text;
        replace = model->duration_field == PTC_UI_DURATION_HOURS
            ? &model->duration_hours_replace_on_input : &model->duration_minutes_replace_on_input;
        capacity = model->duration_field == PTC_UI_DURATION_HOURS
            ? sizeof(model->duration_hours_text) : sizeof(model->duration_minutes_text);
    } else {
        text = model->numpad_text;
        replace = &model->numpad_replace_on_input;
        capacity = sizeof(model->numpad_text);
    }
    if (*replace) {
        text[0] = '\0';
        *replace = false;
    }
    length = strlen(text);
    if ((duration_purpose(model->numpad_purpose) && length >= 2U) ||
        length + 1 >= capacity ||
        (!duration_purpose(model->numpad_purpose) && length >= model->numpad_max_digits)) {
        snprintf(model->numpad_error, sizeof(model->numpad_error), ptc_ui_text(PTC_UI_T_THIS_FIELD_ACCEPTS_AT_MOST_U_DIGITS),
                 duration_purpose(model->numpad_purpose) ? 2U : (unsigned int)model->numpad_max_digits);
        return;
    }
    digit = model->numpad_cursor == 10 ? 0 : model->numpad_cursor + 1;
    text[length] = (char)('0' + digit);
    text[length + 1] = '\0';
    model->numpad_error[0] = '\0';
}

bool ptc_ui_numpad_validate(PtcUiModel *model, uint16_t *out_value)
{
    uint16_t value = 0;
    size_t length;
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return false;
    }
    length = strlen(model->numpad_text);
    if (model->numpad_purpose == PTC_UI_NUMPAD_OFFLINE_CODE) {
        if (length != 8) {
            snprintf(model->numpad_error, sizeof(model->numpad_error), "%s", ptc_ui_text(PTC_UI_T_THE_ADDITIONAL_TIME_CODE_MUST_BE_8));
            return false;
        }
        return true;
    }
    if (ptc_ui_numpad_is_date(model->numpad_purpose)) {
        if (!ptc_ui_parse_date_yyyymmdd(model->numpad_text, model->numpad_minimum, &value)) {
            snprintf(model->numpad_error, sizeof(model->numpad_error), "%s",
                     ptc_ui_text(model->numpad_purpose == PTC_UI_NUMPAD_GRANT_DATE
                         ? PTC_UI_T_GRANT_LOCAL_DATE_INVALID
                         : PTC_UI_T_INVALID_DATE_PLEASE_ENTER_TODAY_S_OR));
            return false;
        }
        if (model->numpad_maximum > 0 && value > model->numpad_maximum) {
            snprintf(model->numpad_error, sizeof(model->numpad_error), "%s",
                     ptc_ui_text(PTC_UI_T_THIS_START_DATE_WOULD_PUT_THE_END));
            return false;
        }
    } else if (model->numpad_purpose == PTC_UI_NUMPAD_PASSCODE_CODE) {
        if (!ptc_passcode_code_valid(model->numpad_text)) {
            snprintf(model->numpad_error, sizeof(model->numpad_error), "%s",
                     ptc_ui_text(PTC_UI_T_PASSCODE_CODE_INVALID));
            return false;
        }
    } else if (ptc_ui_numpad_is_integer(model->numpad_purpose)) {
        if (!ptc_ui_parse_minutes(model->numpad_text, model->numpad_minimum, model->numpad_maximum, &value)) {
            PtcUiTextId err = PTC_UI_T_THE_DURATION_MUST_BE_1_TO_366;
            if (model->numpad_purpose == PTC_UI_NUMPAD_DATE_SPAN) {
                uint16_t raw = 0;
                if (model->numpad_maximum < 366u &&
                    ptc_ui_parse_minutes(model->numpad_text, (uint16_t)(model->numpad_maximum + 1u), 366u, &raw)) {
                    err = PTC_UI_T_DURATION_OF_DAYS_OUTSIDE_OF_AVAILABLE_DATE;
                } else {
                    err = PTC_UI_T_THE_DURATION_MUST_BE_1_TO_366;
                }
            } else if (model->numpad_purpose == PTC_UI_NUMPAD_PASSCODE_MINUTES) {
                err = PTC_UI_T_PASSCODE_MINUTES_INVALID;
            } else if (model->numpad_purpose == PTC_UI_NUMPAD_PASSCODE_MAX_USES) {
                err = PTC_UI_T_PASSCODE_MAX_USES_INVALID;
            } else if (model->numpad_purpose == PTC_UI_NUMPAD_PASSCODE_INTERVAL) {
                err = PTC_UI_T_PASSCODE_INTERVAL_INVALID;
            }
            snprintf(model->numpad_error, sizeof(model->numpad_error), "%s", ptc_ui_text(err));
            return false;
        }
    } else if (duration_purpose(model->numpad_purpose)) {
        if (!ptc_ui_duration_value(model, &value)) {
            if (model->numpad_purpose == PTC_UI_NUMPAD_BEDTIME_TIME) {
                snprintf(model->numpad_error, sizeof(model->numpad_error),
                         "%s", ptc_ui_text(PTC_UI_T_PLEASE_ENTER_THE_VALID_TIME_HOURS_0));
            } else {
                snprintf(model->numpad_error, sizeof(model->numpad_error), ptc_ui_text(PTC_UI_T_ENTER_A_COMPLETE_DURATION_U_TO_U),
                         (unsigned int)model->numpad_minimum, (unsigned int)model->numpad_maximum);
            }
            return false;
        }
        if (model->numpad_purpose == PTC_UI_NUMPAD_GRANT_MINUTES &&
            !ptc_ui_grant_minutes_legal(value, model->numpad_maximum)) {
            snprintf(model->numpad_error, sizeof(model->numpad_error),
                     "%s", ptc_ui_text(PTC_UI_T_SUPPORTS_5_MINUTE_INTERVALS_OF_1_4));
            return false;
        }
    } else {
        return false;
    }
    if (out_value) {
        *out_value = value;
    }
    model->numpad_error[0] = '\0';
    return true;
}

void ptc_ui_numpad_finish(PtcUiModel *model)
{
    if (!model || (model->overlay != PTC_UI_OVERLAY_NUMPAD &&
                   model->overlay != PTC_UI_OVERLAY_MINUTE_EDITOR)) {
        return;
    }
    model->overlay = model->numpad_return_overlay;
    model->numpad_replace_on_input = false;
    model->duration_hours_replace_on_input = false;
    model->duration_minutes_replace_on_input = false;
    model->duration_step_feedback = 1;
    model->numpad_return_overlay = PTC_UI_OVERLAY_NONE;
    model->numpad_date_target = PTC_UI_DATE_TARGET_NONE;
    model->numpad_error[0] = '\0';
}

void ptc_ui_pin_open(PtcUiModel *model, const char *title, const char *guide)
{
    if (!model) return;
    if (model->overlay != PTC_UI_OVERLAY_NONE && model->confirm_return_overlay == PTC_UI_OVERLAY_NONE) {
        model->confirm_return_overlay = model->overlay;
    }
    model->overlay = PTC_UI_OVERLAY_PIN;
    model->pin_text[0] = '\0';
    model->pin_error[0] = '\0';
    model->pin_keyboard_mode = false;
    model->pin_focus = 1;
    snprintf(model->pin_title, sizeof(model->pin_title), "%s", title ? title : ptc_ui_text(PTC_UI_T_PLAYWISE_PIN));
    snprintf(model->pin_guide, sizeof(model->pin_guide), "%s", guide ? guide : ptc_ui_text(PTC_UI_T_JOYSTICK_DIRECTION_INPUT_X_0_Y_9));
}

bool ptc_ui_pin_append(PtcUiModel *model, int digit)
{
    size_t length;
    if (!model || model->overlay != PTC_UI_OVERLAY_PIN || digit < 0 || digit > 9) return false;
    length = strlen(model->pin_text);
    if (length >= PTC_UI_PIN_MAX_DIGITS) {
        snprintf(model->pin_error, sizeof(model->pin_error), ptc_ui_text(PTC_UI_T_ENTER_AT_MOST_U_DIGITS), PTC_UI_PIN_MAX_DIGITS);
        return false;
    }
    model->pin_text[length] = (char)('0' + digit);
    model->pin_text[length + 1] = '\0';
    model->pin_error[0] = '\0';
    return true;
}

bool ptc_ui_pin_backspace(PtcUiModel *model)
{
    size_t length;
    if (!model || model->overlay != PTC_UI_OVERLAY_PIN) return false;
    length = strlen(model->pin_text);
    if (length == 0) return false;
    model->pin_text[length - 1] = '\0';
    model->pin_error[0] = '\0';
    return true;
}

bool ptc_ui_pin_validate(PtcUiModel *model)
{
    size_t length;
    if (!model || model->overlay != PTC_UI_OVERLAY_PIN) return false;
    length = strlen(model->pin_text);
    if (length == 0 || length > PTC_UI_PIN_MAX_DIGITS) {
        snprintf(model->pin_error, sizeof(model->pin_error), ptc_ui_text(PTC_UI_T_ENTER_1_TO_U_DIGITS), PTC_UI_PIN_MAX_DIGITS);
        return false;
    }
    model->pin_error[0] = '\0';
    return true;
}

void ptc_ui_pin_finish(PtcUiModel *model)
{
    if (!model || model->overlay != PTC_UI_OVERLAY_PIN) return;
    model->overlay = PTC_UI_OVERLAY_NONE;
    model->confirm_return_overlay = PTC_UI_OVERLAY_NONE;
    model->pin_text[0] = '\0';
    model->pin_error[0] = '\0';
    model->pin_keyboard_mode = false;
    model->pin_focus = 0;
}

int ptc_ui_pin_digit_from_vector(int x, int y, int deadzone)
{
    return ptc_pin_stick_digit_from_vector(x, y, deadzone);
}

int ptc_ui_pin_digit_from_button(int direction)
{
    switch (direction) {
    case 0: return 1;
    case 1: return 3;
    case 2: return 5;
    case 3: return 7;
    default: return -1;
    }
}

void ptc_ui_pin_format_mask(const PtcUiModel *model, char *out, size_t out_size)
{
    size_t length;
    size_t i;
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!model) return;
    length = strlen(model->pin_text);
    if (length > PTC_UI_PIN_MAX_DIGITS) length = PTC_UI_PIN_MAX_DIGITS;
    for (i = 0; i < length && i + 1 < out_size; ++i) out[i] = '*';
    out[i < out_size ? i : out_size - 1] = '\0';
}
