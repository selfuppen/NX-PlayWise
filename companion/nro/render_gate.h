#ifndef PTC_NRO_RENDER_GATE_H
#define PTC_NRO_RENDER_GATE_H

#include "ui_model.h"
#include "ui_theme.h"
#include <string.h>

typedef struct {
    int64_t wall_second;
    uint64_t buttons, left_direction, right_direction;
    int touch_count, touch_x, touch_y;
    int language;
    bool docked;
} PtcRenderSample;

typedef struct {
    PtcUiModel model;
    PtcUiThemeView theme;
    PtcRenderSample sample;
    bool presented;
} PtcRenderGate;

static inline bool ptc_render_gate_should_draw(const PtcRenderGate *gate, const PtcUiModel *model,
    const PtcUiThemeView *theme, const PtcRenderSample *sample, bool input_edge,
    bool model_animating, bool graphics_animating)
{
    const PtcRenderSample *previous = &gate->sample;
    return !gate->presented || input_edge || model_animating || graphics_animating ||
        model->duration_scroll_anim_ticks > 0 || model->confirm_hold_progress > 0 ||
        sample->wall_second <= 0 || sample->wall_second != previous->wall_second ||
        sample->buttons != previous->buttons || sample->left_direction != previous->left_direction ||
        sample->right_direction != previous->right_direction || sample->touch_count != previous->touch_count ||
        sample->touch_x != previous->touch_x || sample->touch_y != previous->touch_y ||
        sample->language != previous->language || sample->docked != previous->docked ||
        memcmp(&gate->model, model, sizeof(*model)) != 0 || memcmp(&gate->theme, theme, sizeof(*theme)) != 0;
}

static inline void ptc_render_gate_presented(PtcRenderGate *gate, const PtcUiModel *model,
    const PtcUiThemeView *theme, const PtcRenderSample *sample)
{
    memcpy(&gate->model, model, sizeof(*model));
    memcpy(&gate->theme, theme, sizeof(*theme));
    gate->sample = *sample;
    gate->presented = true;
}

#endif
