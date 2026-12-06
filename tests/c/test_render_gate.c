#include "../../companion/nro/render_gate.h"
#include <assert.h>
#include <stdio.h>

static PtcRenderGate gate;
static PtcUiModel model;
static PtcUiThemeView theme;

static bool sample_frame(const PtcRenderSample *sample, bool edge, bool animation, bool graphics_animation)
{
    if (!ptc_render_gate_should_draw(&gate, &model, &theme, sample, edge, animation, graphics_animation))
        return false;
    ptc_render_gate_presented(&gate, &model, &theme, sample);
    return true;
}

static void test_idle_minute(void)
{
    unsigned frames = 0, legacy_frames = 0;
    PtcRenderSample sample = {0};
    for (unsigned ms = 20; ms <= 60000; ms += 20) {
        sample.wall_second = 1700000000 + ms / 1000;
        frames += sample_frame(&sample, false, false, false);
        legacy_frames += ms % 40 == 0;
    }
    assert(frames == 61 && legacy_frames == 1500);
    printf("Host NRO idle logical frames: samples=3000 baseline=%u on_demand=%u\n", legacy_frames, frames);
}

static void test_immediate_changes(void)
{
    PtcRenderSample sample = gate.sample;
    assert(!sample_frame(&sample, false, false, false));
    assert(sample_frame(&sample, true, false, false)); /* Edge with no held key. */
    sample.buttons = 1;
    assert(sample_frame(&sample, false, false, false));
    sample.buttons = 0;
    assert(sample_frame(&sample, false, false, false));
    sample.left_direction = 1;
    assert(sample_frame(&sample, false, false, false));
    sample.right_direction = 1;
    assert(sample_frame(&sample, false, false, false));
    sample.touch_count = 1;
    assert(sample_frame(&sample, false, false, false));
    sample.touch_x = 42;
    assert(sample_frame(&sample, false, false, false));
    sample.touch_count = 0;
    assert(sample_frame(&sample, false, false, false));
    assert(!sample_frame(&sample, false, false, false));

    model.waiting = true;
    assert(sample_frame(&sample, false, false, false));
    strcpy(model.request_id, "1000-0001");
    assert(sample_frame(&sample, false, false, false));
    model.update_progress_stage++;
    assert(sample_frame(&sample, false, false, false));
    model.update_exit_pending = true;
    assert(sample_frame(&sample, false, false, false));
    theme.system_theme_available = true;
    assert(sample_frame(&sample, false, false, false));
    sample.language++;
    assert(sample_frame(&sample, false, false, false));
    sample.docked = true;
    assert(sample_frame(&sample, false, false, false));
    assert(!sample_frame(&sample, false, false, false));
}

static void test_animation_and_clock(void)
{
    PtcRenderSample sample = gate.sample;
    for (unsigned ms = 0; ms < 320; ms += 20)
        assert(sample_frame(&sample, false, false, true));
    assert(!sample_frame(&sample, false, false, false));

    model.overlay = PTC_UI_OVERLAY_CONFIRM;
    for (unsigned ms = 0; ms < PTC_UI_OVERLAY_OPEN_TOTAL_MS; ms += 20)
        assert(sample_frame(&sample, false, true, false));
    model.overlay = PTC_UI_OVERLAY_NONE;
    for (unsigned ms = 0; ms < PTC_UI_OVERLAY_CLOSE_TOTAL_MS; ms += 20)
        assert(sample_frame(&sample, false, true, false));
    assert(!sample_frame(&sample, false, false, false));

    model.duration_scroll_anim_ticks = 5;
    while (model.duration_scroll_anim_ticks > 0) {
        assert(sample_frame(&sample, false, false, false));
        --model.duration_scroll_anim_ticks;
    }
    assert(sample_frame(&sample, false, false, false)); /* Settled endpoint. */
    model.confirm_hold_progress = 1;
    assert(sample_frame(&sample, false, false, false));
    assert(sample_frame(&sample, false, false, false));
    model.confirm_hold_progress = 0;
    assert(sample_frame(&sample, false, false, false));
    assert(!sample_frame(&sample, false, false, false));

    sample.wall_second -= 60;
    assert(sample_frame(&sample, false, false, false));
    assert(!sample_frame(&sample, false, false, false));
    sample.wall_second = -1;
    assert(sample_frame(&sample, false, false, false));
    assert(sample_frame(&sample, false, false, false));
    sample.wall_second = 1700000001;
    assert(sample_frame(&sample, false, false, false));
    assert(!sample_frame(&sample, false, false, false));
}

int main(void)
{
    test_idle_minute();
    test_immediate_changes();
    test_animation_and_clock();
    puts("PASS: NRO render gate");
    return 0;
}
