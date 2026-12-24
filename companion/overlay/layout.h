#ifndef PTC_COMPANION_OVERLAY_LAYOUT_H
#define PTC_COMPANION_OVERLAY_LAYOUT_H

#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "bridge.h"
#include "input_model.h"
#include "../policy_status.h"
#include "../../common/protocol/error_code.h"
#ifdef __cplusplus
}
#endif

typedef struct {
    int x;
    int y;
    int w;
    int h;
} PtcOverlayRect;

typedef enum {
    PTC_OVERLAY_PREVIEW_NEUTRAL = 0,
    PTC_OVERLAY_PREVIEW_WARNING = 1,
    PTC_OVERLAY_PREVIEW_DANGER = 2
} PtcOverlayPreviewVisualLevel;

enum {
    PTC_OVERLAY_CONTENT_X = 16,
    PTC_OVERLAY_CONTENT_Y = 12,
    PTC_OVERLAY_CONTENT_W = 416,
    PTC_OVERLAY_CONTENT_H = 635,
    PTC_OVERLAY_PARENT_CONTENT_Y = 12,
    /* Unified fixed footer rail: content bottom 639, viewport bottom 579,
       Tesla safe line 647. Pages whose bottom hints live in the Tesla host
       footer extend their viewport directly to 639 (FULL_VIEWPORT_BOTTOM). */
    PTC_OVERLAY_RAIL_H = 52,
    PTC_OVERLAY_RAIL_Y = PTC_OVERLAY_CONTENT_H - 8 - PTC_OVERLAY_RAIL_H,
    PTC_OVERLAY_RAIL_BOTTOM = PTC_OVERLAY_CONTENT_H - 8,
    PTC_OVERLAY_VIEWPORT_BOTTOM = PTC_OVERLAY_RAIL_Y - 8,
    PTC_OVERLAY_FULL_VIEWPORT_BOTTOM = PTC_OVERLAY_CONTENT_H - 8,
    /* libtesla maps touch x < 150, y > 647 directly to HidNpadButton_B.
       Keep the B-hint inside x < 150 and start the action hint at >= 152. */
    PTC_OVERLAY_FOOTER_SAFE_X = 152,
    /* Top path bar (方案 A): 22px breadcrumb replaces the old page title. */
    PTC_OVERLAY_HEADER_H = 44,
    PTC_OVERLAY_PATH_X = 16,
    PTC_OVERLAY_PATH_Y = 8,
    PTC_OVERLAY_PARENT_CARD_COMPACT_H = 40,
    PTC_OVERLAY_PARENT_CARD_MIN_H = 54,
    PTC_OVERLAY_SLOT_Y = 112,
    PTC_OVERLAY_SLOT_W = 44,
    PTC_OVERLAY_SLOT_H = 64,
    PTC_OVERLAY_SLOT_GAP = 5,
    PTC_OVERLAY_SLOT_GROUP_GAP = 14,
    PTC_OVERLAY_KEYPAD_Y = 264,
    PTC_OVERLAY_KEYPAD_H = 286,
    PTC_OVERLAY_CODE_TOGGLE_Y = 222,
    PTC_OVERLAY_CODE_TOGGLE_H = 34,
    PTC_OVERLAY_KEY_ROW_STEP = 74,
    PTC_OVERLAY_KEY_W = 124,
    PTC_OVERLAY_KEY_H = 64,
    PTC_OVERLAY_SUBMIT_Y = PTC_OVERLAY_RAIL_Y,
    PTC_OVERLAY_SUBMIT_H = PTC_OVERLAY_RAIL_H,
    /* Unified Typography Scale (掌机模式全局字体尺寸统一分级契约) */
    PTC_OVERLAY_FONT_HERO = 56,
    PTC_OVERLAY_FONT_DISPLAY = 44,
    PTC_OVERLAY_FONT_CODE = 40,
    PTC_OVERLAY_FONT_KEYPAD = 36,
    PTC_OVERLAY_FONT_TITLE_LG = 44,
    PTC_OVERLAY_FONT_TITLE = 34,
    PTC_OVERLAY_FONT_BTN = 30,
    PTC_OVERLAY_FONT_BODY_LG = 32,
    PTC_OVERLAY_FONT_BODY = 28,
    PTC_OVERLAY_FONT_SECONDARY = 24,
    PTC_OVERLAY_FONT_CAPTION = 22
};

/* Measured once by the shared renderer; input consumes these exact rectangles. */
typedef struct {
    PtcOverlayRect viewport;
    PtcOverlayRect primary;
    PtcOverlayRect secondary;
    PtcOverlayRect refresh;
    PtcOverlayRect redeem;
    PtcOverlayRect status;
    PtcOverlayRect buffer;
    PtcOverlayRect parent;
    PtcOverlayRect backspace;
    PtcOverlayRect actions[PTC_OVERLAY_PARENT_ACTION_COUNT];
    PtcOverlayRect pin_keys[16];
    int scroll_max;
} PtcOverlayPageLayout;

static inline int ptc_overlay_scroll_max(int content_height, int viewport_height)
{
    return content_height > viewport_height ? content_height - viewport_height : 0;
}

static inline PtcOverlayRect ptc_overlay_code_mask_rect(int cx, int cy, int cw)
{
    const int gap = 10;
    const int w = (cw - 8 - gap) / 2;
    return (PtcOverlayRect){cx + 4, cy + PTC_OVERLAY_CODE_TOGGLE_Y, w, PTC_OVERLAY_CODE_TOGGLE_H};
}

static inline PtcOverlayRect ptc_overlay_code_stick_rect(int cx, int cy, int cw)
{
    const int gap = 10;
    const int w = (cw - 8 - gap) / 2;
    return (PtcOverlayRect){cx + 4 + w + gap, cy + PTC_OVERLAY_CODE_TOGGLE_Y, cw - 8 - w - gap, PTC_OVERLAY_CODE_TOGGLE_H};
}

static inline int ptc_overlay_scroll_to_rect(PtcOverlayRect viewport, PtcOverlayRect item,
                                            int offset, int maximum)
{
    if (item.y < viewport.y + offset) offset = item.y - viewport.y;
    if (item.y + item.h > viewport.y + viewport.h + offset)
        offset = item.y + item.h - viewport.y - viewport.h;
    return offset < 0 ? 0 : offset > maximum ? maximum : offset;
}

static inline int ptc_overlay_snap_parent_scroll(const PtcOverlayPageLayout *layout, int offset)
{
    if (offset <= 0 || offset >= layout->scroll_max) return offset;
    int top = layout->viewport.y + offset;
    for (int i = 0; i < PTC_OVERLAY_PARENT_ACTION_COUNT; ++i) {
        PtcOverlayRect item = layout->actions[i];
        int before = top - item.y;
        int after = item.h - before;
        if (before <= 0 || after <= 0) continue;
        if (after < before && offset + after <= layout->scroll_max) return offset + after;
        int start = offset - before;
        return start < 0 ? 0 : start;
    }
    return offset;
}

/* Keep the focused parent card completely inside the viewport while avoiding
   slicing a leading card in half whenever slack allows snapping to a boundary. */
static inline int ptc_overlay_scroll_to_parent_action(const PtcOverlayPageLayout *layout,
                                                      int action, int current_offset)
{
    if (action < 0 || action >= PTC_OVERLAY_PARENT_ACTION_COUNT) return current_offset;
    PtcOverlayRect item = layout->actions[action];
    int offset = ptc_overlay_scroll_to_rect(layout->viewport, item, current_offset, layout->scroll_max);
    int snapped = ptc_overlay_snap_parent_scroll(layout, offset);
    if (item.y >= layout->viewport.y + snapped &&
        item.y + item.h <= layout->viewport.y + layout->viewport.h + snapped) {
        return snapped;
    }
    int top = layout->viewport.y + offset;
    for (int i = 0; i < PTC_OVERLAY_PARENT_ACTION_COUNT; ++i) {
        PtcOverlayRect card = layout->actions[i];
        if (card.h > 0 && top > card.y && top < card.y + card.h) {
            int forward = card.y + card.h - layout->viewport.y;
            if (forward <= layout->scroll_max &&
                item.y >= layout->viewport.y + forward &&
                item.y + item.h <= layout->viewport.y + layout->viewport.h + forward) {
                return forward;
            }
            break;
        }
    }
    return offset;
}

static inline bool ptc_overlay_scrolled_hit(PtcOverlayRect viewport, PtcOverlayRect item,
                                           int offset, int x, int y)
{
    return x >= viewport.x && x < viewport.x + viewport.w &&
        y >= viewport.y && y < viewport.y + viewport.h &&
        x >= item.x && x < item.x + item.w &&
        y + offset >= item.y && y + offset < item.y + item.h;
}

typedef struct {
    bool active;
    bool dragged;
    bool scrollable;
    int page;
    int start_x;
    int start_y;
    int last_y;
} PtcOverlayGesture;

typedef struct {
    bool clicked;
    int x;
    int y;
    int scroll_delta;
} PtcOverlayGestureEvent;

static inline PtcOverlayGestureEvent ptc_overlay_gesture_update(PtcOverlayGesture *gesture,
    bool down, int x, int y, int page, PtcOverlayRect viewport)
{
    PtcOverlayGestureEvent event = {false, 0, 0, 0};
    if (down && !gesture->active) {
        gesture->active = true;
        gesture->dragged = false;
        gesture->page = page;
        gesture->start_x = x;
        gesture->start_y = gesture->last_y = y;
        gesture->scrollable = x >= viewport.x && x < viewport.x + viewport.w &&
            y >= viewport.y && y < viewport.y + viewport.h;
    } else if (down) {
        int dx = x - gesture->start_x;
        int dy = y - gesture->start_y;
        if (dx > 10 || dx < -10 || dy > 10 || dy < -10 || page != gesture->page)
            gesture->dragged = true;
        if (gesture->dragged && gesture->scrollable && page == gesture->page)
            event.scroll_delta = gesture->last_y - y;
        gesture->last_y = y;
    } else if (gesture->active) {
        if (!gesture->dragged && page == gesture->page) {
            event.clicked = true;
            event.x = gesture->start_x;
            event.y = gesture->start_y;
        }
        gesture->active = false;
    }
    return event;
}

static inline PtcOverlayRect ptc_overlay_rect(int x, int y, int w, int h)
{
    PtcOverlayRect rect = {x, y, w, h};
    return rect;
}

static inline PtcOverlayRect ptc_overlay_code_slot_rect(int x, int y, int width, unsigned int index)
{
    const int total = PTC_OVERLAY_CODE_SYMBOLS * PTC_OVERLAY_SLOT_W +
        (PTC_OVERLAY_CODE_SYMBOLS - 2) * PTC_OVERLAY_SLOT_GAP + PTC_OVERLAY_SLOT_GROUP_GAP;
    int left = x + (width - total) / 2 + (int)index * (PTC_OVERLAY_SLOT_W + PTC_OVERLAY_SLOT_GAP);
    if (index >= PTC_OVERLAY_CODE_SYMBOLS / 2)
        left += PTC_OVERLAY_SLOT_GROUP_GAP - PTC_OVERLAY_SLOT_GAP;
    return ptc_overlay_rect(left, y + PTC_OVERLAY_SLOT_Y, PTC_OVERLAY_SLOT_W, PTC_OVERLAY_SLOT_H);
}

static inline bool ptc_overlay_rect_contains(PtcOverlayRect rect, int x, int y)
{
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

/* Visual order differs from the stable action enum; all input uses this map.
   0..1 adjust today's allowance, 2..4 relax an active or upcoming rule,
   5..6 undo a skip applied earlier today. */
static inline const int *ptc_overlay_parent_action_order(void)
{
    static const int order[PTC_OVERLAY_PARENT_ACTION_COUNT] = {
        PTC_OVERLAY_PARENT_ADD_MINUTES,
        PTC_OVERLAY_PARENT_UNLIMITED,
        PTC_OVERLAY_PARENT_SKIP_BEDTIME,
        PTC_OVERLAY_PARENT_SKIP_EYE_CARE,
        PTC_OVERLAY_PARENT_WAIVE_DOCK,
        PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP,
        PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP
    };
    return order;
}

static inline int ptc_overlay_parent_action_slot(int action)
{
    const int *order = ptc_overlay_parent_action_order();
    for (int slot = 0; slot < PTC_OVERLAY_PARENT_ACTION_COUNT; ++slot)
        if (order[slot] == action) return slot;
    return -1;
}

static inline int ptc_overlay_parent_action_move(int action, int direction)
{
    const int *order = ptc_overlay_parent_action_order();
    int slot = ptc_overlay_parent_action_slot(action);
    if (slot < 0) return order[0];
    return order[(slot + (direction < 0 ? PTC_OVERLAY_PARENT_ACTION_COUNT - 1 : 1)) %
        PTC_OVERLAY_PARENT_ACTION_COUNT];
}

static inline int ptc_overlay_parent_action_at(int slot, int promoted)
{
    const int *order = ptc_overlay_parent_action_order();
    int original = ptc_overlay_parent_action_slot(promoted);
    if (original < 0) return order[slot];
    if (slot == 0) return promoted;
    return order[slot <= original ? slot - 1 : slot];
}

static inline int ptc_overlay_parent_action_move_with_priority(int action, int direction, int promoted)
{
    for (int slot = 0; slot < PTC_OVERLAY_PARENT_ACTION_COUNT; ++slot) {
        if (ptc_overlay_parent_action_at(slot, promoted) == action) {
            int next = (slot + direction + PTC_OVERLAY_PARENT_ACTION_COUNT) % PTC_OVERLAY_PARENT_ACTION_COUNT;
            return ptc_overlay_parent_action_at(next, promoted);
        }
    }
    return ptc_overlay_parent_action_at(0, promoted);
}

static inline bool ptc_overlay_remaining_refresh_pending(bool waiting, bool offline_code_request)
{
    return waiting && offline_code_request;
}

static inline PtcOverlayPreviewVisualLevel ptc_overlay_preview_visual_level(
    bool remaining_after_available,
    int remaining_after_minutes,
    bool capped,
    bool converts_unlimited_to_limited)
{
    if (!remaining_after_available || remaining_after_minutes == 0 || converts_unlimited_to_limited) {
        return PTC_OVERLAY_PREVIEW_DANGER;
    }
    if (capped) {
        return PTC_OVERLAY_PREVIEW_WARNING;
    }
    return PTC_OVERLAY_PREVIEW_NEUTRAL;
}

static inline PtcOverlayRect ptc_overlay_key_rect(int origin_x, int origin_y, unsigned int index)
{
    unsigned int row = index == 0 ? 3u : (index - 1u) / 3u;
    unsigned int col = index == 0 ? 1u : (index - 1u) % 3u;
    return ptc_overlay_rect(origin_x + 14 + (int)col * 132,
                            origin_y + PTC_OVERLAY_KEYPAD_Y + (int)row * PTC_OVERLAY_KEY_ROW_STEP,
                            PTC_OVERLAY_KEY_W, PTC_OVERLAY_KEY_H);
}

static inline PtcOverlayRect ptc_overlay_backspace_rect(int origin_x, int origin_y)
{
    return ptc_overlay_rect(origin_x + 14,
                            origin_y + PTC_OVERLAY_KEYPAD_Y + 3 * PTC_OVERLAY_KEY_ROW_STEP,
                            PTC_OVERLAY_KEY_W, PTC_OVERLAY_KEY_H);
}

static inline PtcOverlayRect ptc_overlay_clear_rect(int origin_x, int origin_y)
{
    PtcOverlayRect rect = ptc_overlay_backspace_rect(origin_x, origin_y);
    rect.x = origin_x + 14 + 2 * 132;
    return rect;
}

static inline PtcOverlayRect ptc_overlay_keypad_nav_parent_rect(int origin_x, int origin_y, int width)
{
    (void)width;
    return ptc_overlay_rect(origin_x, origin_y + PTC_OVERLAY_RAIL_Y, 154, PTC_OVERLAY_RAIL_H);
}

static inline PtcOverlayRect ptc_overlay_submit_rect(int origin_x, int origin_y, int width)
{
    return ptc_overlay_rect(origin_x + 166, origin_y + PTC_OVERLAY_RAIL_Y,
                            width - 166, PTC_OVERLAY_RAIL_H);
}

static inline PtcOverlayRect ptc_overlay_pin_wheel_rect(int origin_x, int origin_y, unsigned int index)
{
    static const int cols[8] = {0, 1, 2, 0, 2, 0, 1, 2};
    static const int rows[8] = {0, 0, 0, 1, 1, 2, 2, 2};
    if (index >= 8) return ptc_overlay_rect(0, 0, 0, 0);
    return ptc_overlay_rect(origin_x + 14 + cols[index] * 132,
                            origin_y + rows[index] * 74,
                            124, 66);
}

static inline PtcOverlayRect ptc_overlay_pin_center_0_rect(int origin_x, int origin_y)
{
    return ptc_overlay_rect(origin_x + 146, origin_y + 74, 58, 66);
}

static inline PtcOverlayRect ptc_overlay_pin_center_9_rect(int origin_x, int origin_y)
{
    return ptc_overlay_rect(origin_x + 212, origin_y + 74, 58, 66);
}

static inline PtcOverlayRect ptc_overlay_pin_numpad_key_rect(int origin_x, int origin_y, unsigned int digit)
{
    unsigned int row = digit == 0 ? 3u : (digit - 1u) / 3u;
    unsigned int col = digit == 0 ? 1u : (digit - 1u) % 3u;
    return ptc_overlay_rect(origin_x + 14 + (int)col * 132,
                            origin_y + (int)row * 66,
                            124, 58);
}

static inline PtcOverlayRect ptc_overlay_pin_numpad_clear_rect(int origin_x, int origin_y)
{
    return ptc_overlay_rect(origin_x + 278, origin_y + 3 * 66, 124, 58);
}

#endif

