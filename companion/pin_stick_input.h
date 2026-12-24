#ifndef PTC_COMPANION_PIN_STICK_INPUT_H
#define PTC_COMPANION_PIN_STICK_INPUT_H

#include <stdbool.h>
#include <string.h>

/* Engage/release hysteresis avoids mid-travel misreads and boundary jitter. */
#define PTC_PIN_STICK_ENGAGE_THRESHOLD 21000
#define PTC_PIN_STICK_RELEASE_THRESHOLD 11000
#define PTC_PIN_STICK_SNAPBACK_GUARD_MS 80

/* Cardinal sectors span +/-18 deg (36 deg, tan(18 deg) ~= 0.3249);
   diagonal sectors span 54 deg (18..72 deg) to compensate for circular stick gates. */
#define PTC_PIN_STICK_CARDINAL_TAN_NUM 325
#define PTC_PIN_STICK_CARDINAL_TAN_DEN 1000

typedef struct {
    bool wait_neutral;
    bool active;
    int peak_x;
    int peak_y;
    long long peak_radius_sq;
    int last_commit_x;
    int last_commit_y;
    int snapback_guard_ms;
} PtcPinStickState;

static inline int ptc_pin_stick_digit_from_vector(int x, int y, int deadzone)
{
    int abs_x = x < 0 ? -x : x;
    int abs_y = y < 0 ? -y : y;
    long long radius_sq;
    if (deadzone < 0) deadzone = 0;
    radius_sq = (long long)x * x + (long long)y * y;
    if (radius_sq < (long long)deadzone * deadzone) return -1;
    if ((long long)abs_x * PTC_PIN_STICK_CARDINAL_TAN_DEN <
        (long long)abs_y * PTC_PIN_STICK_CARDINAL_TAN_NUM) {
        return y > 0 ? 1 : 5;
    }
    if ((long long)abs_y * PTC_PIN_STICK_CARDINAL_TAN_DEN <
        (long long)abs_x * PTC_PIN_STICK_CARDINAL_TAN_NUM) {
        return x > 0 ? 3 : 7;
    }
    if (x > 0 && y > 0) return 2;
    if (x > 0 && y < 0) return 4;
    if (x < 0 && y < 0) return 6;
    if (x < 0 && y > 0) return 8;
    return y > 0 ? 1 : 5;
}

static inline void ptc_pin_stick_init(PtcPinStickState *state)
{
    if (!state) return;
    memset(state, 0, sizeof(*state));
}

static inline void ptc_pin_stick_latch_current(PtcPinStickState *state, int x, int y)
{
    long long radius_sq;
    long long release_sq;
    if (!state) return;
    ptc_pin_stick_init(state);
    radius_sq = (long long)x * x + (long long)y * y;
    release_sq = (long long)PTC_PIN_STICK_RELEASE_THRESHOLD * PTC_PIN_STICK_RELEASE_THRESHOLD;
    if (radius_sq >= release_sq) {
        state->wait_neutral = true;
    }
}

/* Tracks each stroke to its peak radius and commits on return below RELEASE.
   Returns 1..8 on commit, or -1 when no digit was committed on this sample. */
static inline int ptc_pin_stick_update(PtcPinStickState *state, int x, int y, int elapsed_ms)
{
    long long radius_sq;
    long long engage_sq;
    long long release_sq;
    if (!state) return -1;
    if (elapsed_ms > 0 && state->snapback_guard_ms > 0) {
        state->snapback_guard_ms = elapsed_ms >= state->snapback_guard_ms
            ? 0
            : (state->snapback_guard_ms - elapsed_ms);
    }
    radius_sq = (long long)x * x + (long long)y * y;
    engage_sq = (long long)PTC_PIN_STICK_ENGAGE_THRESHOLD * PTC_PIN_STICK_ENGAGE_THRESHOLD;
    release_sq = (long long)PTC_PIN_STICK_RELEASE_THRESHOLD * PTC_PIN_STICK_RELEASE_THRESHOLD;
    if (state->wait_neutral) {
        if (radius_sq < release_sq) {
            state->wait_neutral = false;
        }
        return -1;
    }
    if (!state->active) {
        if (radius_sq >= engage_sq) {
            if (state->snapback_guard_ms > 0) {
                long long dot = (long long)x * state->last_commit_x +
                    (long long)y * state->last_commit_y;
                if (dot < 0) {
                    state->wait_neutral = true;
                    return -1;
                }
            }
            state->active = true;
            state->peak_x = x;
            state->peak_y = y;
            state->peak_radius_sq = radius_sq;
        }
        return -1;
    }
    if (radius_sq >= release_sq) {
        if (radius_sq >= state->peak_radius_sq) {
            state->peak_x = x;
            state->peak_y = y;
            state->peak_radius_sq = radius_sq;
        }
        return -1;
    }
    {
        int digit = ptc_pin_stick_digit_from_vector(
            state->peak_x, state->peak_y, PTC_PIN_STICK_ENGAGE_THRESHOLD);
        state->active = false;
        state->last_commit_x = state->peak_x;
        state->last_commit_y = state->peak_y;
        state->peak_x = 0;
        state->peak_y = 0;
        state->peak_radius_sq = 0;
        state->snapback_guard_ms = digit >= 0 ? PTC_PIN_STICK_SNAPBACK_GUARD_MS : 0;
        return digit;
    }
}

#endif
