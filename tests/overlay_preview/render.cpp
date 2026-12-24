#define PTC_OVERLAY_PREVIEW_CLOCK
// Deterministic sample states rendered by the production Overlay methods.
#include "renderer.hpp"
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include "../ui_preview/selection.h"
#ifndef _WIN32
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
extern "C" {
#include "../../companion/overlay/bridge.h"
#include "../../companion/overlay/detail_status.h"
#include "../../companion/auth.h"
#include "../../companion/overlay/input_model.h"
#include "../../companion/ui_language.h"
#include "../../common/time/ptc_time.h"
}
#include "../../companion/overlay/layout.h"
namespace {
#include "../../companion/overlay/source/render_types.hpp"
class PreviewView {
public:
    bool preview_clock_ = true;
    PtcUiResolvedTheme theme_ = PTC_UI_RESOLVED_DARK;
    PtcOverlayBridge *bridge_;
    PtcOverlayInput *input_;
    PtcCompanionResultSummary displayed_summary_{}, preview_summary_{}, redemption_before_{};
    OverlayRequestKind active_request_kind_ = OverlayRequestKind::None;
    OverlayRequestKind last_request_kind_ = OverlayRequestKind::None;
    u64 last_refresh_tick_ = armGetSystemTick();
    u64 usage_snapshot_tick_ = 0;
    bool has_status_snapshot_ = true, status_expanded_ = false, preview_ready_ = false;
    bool preview_changed_ = false, error_ = false, success_visible_ = false;
    bool result_pending_ = false, result_failed_ = false, touch_hold_warning_ = false;
    bool keypad_active_ = false;
    bool code_masked_ = false, code_stick_mode_ = false;
    bool details_tech_expanded_ = false, parent_pin_standard_keypad_ = false;
    PtcOverlayHoldState confirm_hold_{};
    ParentView parent_view_ = ParentView::Child;
    bool parent_action_succeeded_ = false;
    int parent_action_ = 0, daily_add_minutes_ = 15;
    char pin_[PTC_AUTH_PIN_MAX_LEN + 1]{}, pin_message_[128]{};
    size_t pin_length_ = 0;
    int child_overview_focus_ = 0;
    int status_details_focus_ = 1;
    int parent_pin_focus_ = 1;
    int preview_focus_ = 1;
    int confirm_focus_ = 1;
    PtcScheduleWindow parent_school_window_{};
    uint64_t parent_bedtime_window_id_ = 0;
    char parent_notice_[160]{};
    int result_focus_ = 0;
    int keypad_nav_focus_ = -1;
    PtcOverlayCountdownWatch countdown_watch_{};
    bool countdown_recheck_pending_ = false;
#include "../../companion/overlay/source/render_methods.hpp"
};
}
static void require(bool value, const char *message)
{
    if (!value) throw std::runtime_error(message);
}

static void test_school_confirmation()
{
    PreviewView view;
    auto &summary = view.displayed_summary_;
    summary.valid = true;
    summary.day_index = 2528;
    auto &school = summary.school;
    school.enabled = true;
    school.skipped = {true, 2528, 600, 660, 123, PTC_BEDTIME_SOURCE_WEEKLY};
    school.next = {true, 2528, 720, 780, 124, PTC_BEDTIME_SOURCE_WEEKLY};
    view.parent_action_ = PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP;
    view.parent_school_window_ = view.school_action_window(view.parent_action_);
    require(view.parent_school_window_.window_instance_id == 123, "confirm binds the displayed skip");
    require(!view.parent_confirm_requested(false, false, true, 1000), "touch cannot confirm with missing clock");
    require(!view.parent_confirm_requested(true, true, false, 80), "a short press cannot confirm with missing clock");
    require(!view.parent_confirm_requested(false, false, false, 0), "releasing A cancels hold progress");
    summary.local_clock_available = true;
    summary.local_second_of_day = 600 * 60 - 1;
    require(!view.parent_confirm_requested(true, true, false, 500), "upcoming skip still requires hold");
    summary.local_second_of_day = 600 * 60 + 1;
    require(!view.parent_confirm_requested(false, true, false, 499), "crossing into the period cannot lower the threshold");
    summary.local_clock_available = false;
    require(view.parent_confirm_requested(false, true, false, 1), "continuous one-second hold confirms the bound skip");
    require(!view.parent_confirm_requested(false, true, false, 1000), "one hold can confirm only once");
    require(view.parent_school_window_.window_instance_id == 123, "clock changes cannot change the confirmed instance");
    view.invalidate_school_window(123);
    require(!school.skipped.active && school.next.window_instance_id == 124 && view.needs_refresh(),
        "expiry invalidates only the rejected period and calls for a fresh snapshot");
    view.parent_action_ = PTC_OVERLAY_PARENT_SKIP_BEDTIME;
    require(view.parent_confirm_requested(false, false, true, 0), "ordinary skip can still be confirmed by touch");
}

static void test_child_policy_freshness()
{
    PreviewView view;
    view.preview_clock_ = false; // Exercise the production clock path, not the sample clock.
    view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick();
    auto &s = view.displayed_summary_;
    s.valid = s.local_clock_available = true;
    s.day_index = 2498;
    s.local_second_of_day = 10 * 3600;
    s.completed_at = 1793671200;
    s.bedtime_available = s.dock_available = s.dock_policy_available = true;
    std::snprintf(s.operation_mode, sizeof(s.operation_mode), "undocked");
    s.usage_present = true;
    s.played_minutes_available = false;
    int day, second;
    require(view.status_is_stale() && view.needs_refresh(),
        "unavailable console usage keeps its existing refresh warning");
    require(view.child_status_fresh(s, day, second),
        "fresh rules do not depend on console usage availability");
    auto p = view.child_policy_status(s);
    require(p.bedtime.state == PTC_POLICY_OFF && p.dock.state == PTC_POLICY_OFF,
        "fresh disabled rules must display off even when console usage is unavailable");
    s.bedtime_enabled = s.bedtime_next_available = true;
    s.bedtime_next_start_day_index = s.day_index;
    s.bedtime_next_start_minute = 21 * 60;
    s.bedtime_next_end_minute = 7 * 60;
    s.bedtime_next_window_instance_id = (static_cast<uint64_t>(s.day_index) << 16) | (21 * 60);
    s.undocked_limit_enabled = s.undocked_usage_available = true;
    s.undocked_daily_minutes = 30;
    s.undocked_used_minutes = 12;
    s.undocked_remaining_minutes = 18;
    p = view.child_policy_status(s);
    require(p.bedtime.state == PTC_POLICY_PENDING && p.bedtime.minutes == 660 &&
        p.dock.state == PTC_POLICY_AVAILABLE && p.dock.minutes == 18,
        "known bedtime and TV allowance survive missing console usage");
    s.undocked_usage_available = false;
    require(view.child_policy_status(s).dock.state == PTC_POLICY_UNKNOWN,
        "missing TV usage cannot be replaced by console usage or a guessed balance");
    s.undocked_usage_available = true;
    view.last_refresh_tick_ = armGetSystemTick() - 44ULL * 1000000000ULL;
    require(view.child_policy_status(s).dock.state == PTC_POLICY_AVAILABLE,
        "rules remain fresh before the display reaches forty-five seconds");
    view.last_refresh_tick_ -= 1000000000ULL;
    require(view.child_policy_status(s).dock.state == PTC_POLICY_UNKNOWN,
        "the displayed TV allowance expires at forty-five seconds");
    view.last_refresh_tick_ = armGetSystemTick();
    view.error_ = true;
    view.last_request_kind_ = OverlayRequestKind::Status;
    require(view.child_policy_status(s).dock.state == PTC_POLICY_UNKNOWN,
        "failed status refresh does not renew TV allowance");
    view.error_ = false;
    s.local_clock_available = false;
    p = view.child_policy_status(s);
    require(p.bedtime.state == PTC_POLICY_UNKNOWN && p.dock.state == PTC_POLICY_UNKNOWN,
        "missing backend clock keeps both policies unknown");
    s.local_clock_available = true;
    view.usage_snapshot_tick_ = 0;
    require(view.child_policy_status(s).bedtime.state == PTC_POLICY_UNKNOWN,
        "a persisted result without a request origin cannot renew policies");
    std::puts("PASS: Overlay policy freshness is independent of console usage");
}

static void test_disabled_status(const char *font_path)
{
    const auto saved_language = ptc_ui_language_get_resolved();
    const auto dir = std::filesystem::path("build/host/ui-regression-previews/overlay-disabled");
    std::filesystem::create_directories(dir);
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_ENGLISH,
             PTC_UI_LANGUAGE_TRADITIONAL}) {
        ptc_ui_language_set_resolved(language);
        for (int scenario = 0; scenario < 5; ++scenario) {
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            ptc_overlay_input_init(&input);
            PreviewView view;
            view.bridge_ = &bridge;
            view.input_ = &input;
            auto &s = view.displayed_summary_;
            s.valid = s.disable_flag_present = s.remaining_available = true;
            s.remaining_minutes = 25;
            s.day_index = 2469;
            s.bedtime_available = s.dock_policy_available = s.eye_care_available = true;
            std::snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "off");
            if (scenario == 1) s.usage_present = true; // No console usage, but control state is fresh.
            if (scenario == 2) view.last_refresh_tick_ -= 45ULL * 1000000000ULL;
            if (scenario == 3) {
                view.error_ = true;
                view.last_request_kind_ = OverlayRequestKind::Status;
            }
            if (scenario == 4) {
                s.bedtime_active = s.bedtime_enabled = true;
                s.bedtime_start_minute = 21 * 60;
                s.bedtime_end_minute = 7 * 60;
            }
            const auto title = scenario == 2 || scenario == 3 ?
                PTC_UI_T_OVERLAY_DISABLED_LAST_KNOWN : PTC_UI_T_OVERLAY_CONTROL_DISABLED;
            const auto state = view.current_state_line(view.status_is_stale());
            require(std::strcmp(state.text, ptc_ui_text(title)) == 0 && !state.normal &&
                view.same_color(state.color, DARK_OVERLAY_PALETTE.warning),
                "disabled control outranks quota and restrictions, independently of usage freshness");
            for (int page = 0; page < 4; ++page) {
                // The error-details page owns its failure message; its state
                // projection and the child banner still retain last-known status.
                if (scenario == 3 && page == 1) continue;
                tsl::gfx::Renderer renderer(font_path);
                view.status_expanded_ = page == 1;
                view.parent_view_ = page == 2 ? ParentView::Actions : ParentView::Child;
                view.keypad_active_ = page == 3;
                view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                    PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
                const bool compact_state = (page == 2) || (page == 3 && !view.child_is_restricted());
                const int font = compact_state ? PTC_OVERLAY_FONT_BODY : PTC_OVERLAY_FONT_DISPLAY;
                for (const auto &line : overlay_wrap(&renderer, ptc_ui_text(title), font, 380)) {
                    bool found = false;
                    for (const auto &run : renderer.text_runs) {
                        if (run.text == line && run.size == font) {
                            found = true;
                            require(run.x >= 16 && run.x + static_cast<int>(
                                measure_localized(&renderer, run.text.c_str(), run.size).first) <= 432,
                                "disabled state title stays inside the sidebar in every language");
                        }
                    }
                    require(found, "disabled state is visibly drawn on overview, details, parent and code pages");
                }
                if (page == 0) {
                    require(view.page_layout_.viewport.h > 0 && view.page_layout_.scroll_max == 0,
                        "disabled overview retains its rule chain on one screen");
                    renderer.save((dir / ("disabled-" + std::to_string(language) + "-" +
                        std::to_string(scenario) + ".ppm")).string());
                }
            }
            view.error_ = false;
            s.bedtime_active = false;
            s.disable_flag_present = false;
            require(view.current_state_line(false).normal, "fresh re-enabled status removes the disabled banner");
            s.disable_flag_present = true;
            s.valid = false;
            require(!view.control_disabled(), "invalid result cannot assert that control is disabled");
            s.valid = true;
            view.has_status_snapshot_ = false;
            require(!view.control_disabled(), "missing snapshot cannot assert that control is disabled");
        }
    }
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Overlay disabled state, stale/failed refresh and three-language page rendering");
}

static void test_text_layout(tsl::gfx::Renderer &renderer)
{
    const auto explicit_lines = overlay_wrap(&renderer, "first\n\nlast", 32, 380);
    require(explicit_lines.size() == 3 && explicit_lines[1].empty(), "explicit blank lines must survive wrapping");
    const auto words = overlay_wrap(&renderer, "one two", 28,
        static_cast<int>(measure_localized(&renderer, "one", 28).first) + 2);
    require(words.size() == 2 && words[0] == "one" && words[1] == "two", "English wraps at word boundaries");
    const char *samples[] = {"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", "繁體中文長說明必須完整換行顯示",
        "English words stay intact whenever they fit.", "A\n\nB", "A😀B", "\uE0E0 Confirm"};
    for (const auto *sample : samples) {
        for (const int width : {80, 160, 380}) {
            const auto lines = overlay_wrap(&renderer, sample, 32, width);
            for (const auto &line : lines)
                require(static_cast<int>(measure_localized(&renderer, line.c_str(), 32).first) <= width,
                    "wrapped text must never exceed its measured width");
        }
    }
    const auto sanitized = overlay_wrap(&renderer, "A😀B", 32, 380);
    require(sanitized.size() == 1 && sanitized[0] == "AB", "unsupported emoji is removed before measurement");
    PreviewView view;
    const PtcUiTextId small_buttons[] = {PTC_UI_T_B_CANCEL_2, PTC_UI_T_B_BACK_2,
        PTC_UI_T_Y_RE_VERIFY, PTC_UI_T_R_PARENT_AREA};
    for (const auto label : small_buttons) {
        const int size = view.fit_rail_button_size(&renderer, ptc_ui_text(label), 154);
        require(overlay_text_height(&renderer, ptc_ui_text(label), 130, size) <=
            PTC_OVERLAY_RAIL_H - 8, "localized small footer button must fit the rail");
    }
    const PtcUiTextId large_buttons[] = {PTC_UI_T_A_CONFIRM_2, PTC_UI_T_HOLD_A_TO_CONFIRM,
        PTC_UI_T_HOLD_A_1S_TO_RESTORE, PTC_UI_T_VERIFY_PIN, PTC_UI_T_OVERLAY_SUBMIT,
        PTC_UI_T_OVERLAY_CODE_UNAVAILABLE};
    for (const auto label : large_buttons) {
        const int size = view.fit_rail_button_size(&renderer, ptc_ui_text(label), 250);
        require(overlay_text_height(&renderer, ptc_ui_text(label), 226, size) <=
            PTC_OVERLAY_RAIL_H - 8, "localized primary footer button must fit the rail");
    }
}

static void test_child_cards(tsl::gfx::Renderer &renderer)
{
    PtcOverlayBridge bridge{};
    PtcOverlayInput input{};
    PreviewView view;
    view.bridge_ = &bridge;
    view.input_ = &input;
    view.page_layout_.viewport = ptc_overlay_rect(16, 100, 416, 400);
    for (const auto kind : {ChildCardKind::Eye, ChildCardKind::Bedtime, ChildCardKind::Dock}) {
        for (const bool long_value : {false, true}) {
            view.flow_y_ = 100;
            renderer.text_runs.clear();
            const auto rect = view.child_rule(&renderer, "Rule", long_value ?
                "A long status explanation that cannot share one line with the rule title" : "Ready",
                "Supporting note", DARK_OVERLAY_PALETTE.success, kind);
            const auto &runs = renderer.text_runs;
            require(runs.front().size == 32 && runs[1].size == 28 && runs.back().size == 24,
                "all child rules must share 32/28/24 typography");
            for (const auto &run : runs)
                require(run.x >= rect.x + 14 && run.x + static_cast<int>(measure_localized(
                    &renderer, run.text.c_str(), run.size).first) <= rect.x + rect.w - 14,
                    "rule decorations must leave all measured text inside its padding");
            if (long_value) require(runs.front().x == rect.x + 14 && runs[1].y > runs.front().y,
                "long rules must drop icons and stack without shrinking text");
            else require(runs.front().x == rect.x + 44 && runs[1].x >= runs.front().x +
                static_cast<int>(measure_localized(&renderer, runs.front().text.c_str(), 32).first) + 12,
                "short rules must reserve icon space and keep values edge aligned");
        }
    }
    PtcPolicyDisplay policy{};
    policy.state = PTC_POLICY_ACTIVE;
    require(view.same_color(view.policy_color(policy), DARK_OVERLAY_PALETTE.danger), "active policy uses danger");
    for (const auto state : {PTC_POLICY_UNKNOWN, PTC_POLICY_WAITING, PTC_POLICY_EXHAUSTED}) {
        policy.state = state;
        require(view.same_color(view.policy_color(policy), DARK_OVERLAY_PALETTE.warning),
            "unknown, boundary and TV-connected exhaustion must use warning");
    }
    policy.state = PTC_POLICY_PENDING;
    policy.minutes = 15;
    require(view.same_color(view.policy_color(policy), DARK_OVERLAY_PALETTE.warning), "near bedtime uses warning");
    policy.minutes = 16;
    require(view.same_color(view.policy_color(policy), DARK_OVERLAY_PALETTE.text_secondary), "later bedtime stays neutral");
    policy.state = PTC_POLICY_OFF;
    require(view.same_color(view.policy_color(policy), DARK_OVERLAY_PALETTE.text_secondary), "disabled rules stay neutral");
}

static void test_child_header_controls(const char *font_path)
{
    const int focus_slots[] = {2, 4};
    const auto saved_language = ptc_ui_language_get_resolved();
    for (const float width_scale : {1.0f, 1.35f}) {
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_ENGLISH,
             PTC_UI_LANGUAGE_TRADITIONAL}) {
    ptc_ui_language_set_resolved(language);
    for (const int focus : focus_slots) {
        tsl::gfx::Renderer renderer(font_path);
        renderer.horizontal_metric_scale = width_scale;
        PtcOverlayBridge bridge{};
        PtcOverlayInput input{};
        PreviewView view;
        view.bridge_ = &bridge;
        view.input_ = &input;
        auto &status = view.displayed_summary_;
        status.valid = true;
        status.remaining_available = true;
        status.remaining_minutes = 25;
        status.day_index = 2469;
        status.bedtime_available = status.dock_policy_available = status.eye_care_available = true;
        std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "off");
        view.child_overview_focus_ = focus;
        renderer.text_runs.clear();
        view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);

        // Parent shortcut and refresh share one measured header row.
        const PtcOverlayRect controls[] = {view.page_layout_.parent,
            view.page_layout_.refresh};
        for (const auto &rect : controls)
            require(rect.w > 0 && rect.h == 40 && rect.x >= PTC_OVERLAY_CONTENT_X &&
                rect.x + rect.w <= PTC_OVERLAY_CONTENT_X + PTC_OVERLAY_CONTENT_W &&
                rect.y >= PTC_OVERLAY_CONTENT_Y &&
                rect.y + rect.h <= PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_HEADER_H,
                "every child header control is measured inside the sidebar header");
        require(view.page_layout_.parent.x + view.page_layout_.parent.w < view.page_layout_.refresh.x,
            "child header order is parent shortcut, refresh without overlap");
        for (int i = 0; i < 2; ++i) {
            const auto &rect = controls[i];
            const PtcUiTextId id = i == 0 ? PTC_UI_T_R_PARENT_AREA : PTC_UI_T_Y_REFRESH;
            // The drawn run carries its sanitized text: the refresh label keeps an
            // emoji that the production sanitizer strips before drawing.
            char expected[256];
            ptc_overlay_sanitize_utf8(ptc_ui_text(id), expected, sizeof(expected));
            bool label_inside = false;
            for (const auto &run : renderer.text_runs) {
                if (run.text != expected || run.size != PTC_OVERLAY_FONT_SECONDARY) continue;
                require(run.x >= rect.x + 12 && run.y >= rect.y &&
                    run.y <= rect.y + rect.h &&
                    run.x + static_cast<int>(measure_localized(&renderer, run.text.c_str(),
                        run.size).first) <= rect.x + rect.w - 12,
                    "child header labels stay inside their measured buttons");
                label_inside = true;
            }
            if (!label_inside) {
                std::fprintf(stderr, "missing header label %s in [%d,%d %dx%d]\n",
                    ptc_ui_text(id), rect.x, rect.y, rect.w, rect.h);
                for (const auto &run : renderer.text_runs)
                    std::fprintf(stderr, "  run '%s' size=%g at %d,%d\n",
                        run.text.c_str(), run.size, run.x, run.y);
            }
            require(label_inside, "every child header control keeps its label visible");
        }

        // A wrapped brand can overflow below the header even if each line is
        // individually narrow. Exercise every language, not only the default.
        bool brand_root_visible = false;
        for (const auto &run : renderer.text_runs) {
            if (run.size != PTC_OVERLAY_FONT_CAPTION || run.y > controls[0].y + 70) continue;
            require(run.y <= controls[0].y + controls[0].h && run.x >= PTC_OVERLAY_CONTENT_X &&
                run.x + static_cast<int>(measure_localized(&renderer, run.text.c_str(),
                    run.size).first) <= view.page_layout_.parent.x - 8,
                "brand stays on the header row and never wraps under its controls");
            if (run.text.find(ptc_ui_text(PTC_UI_T_NAV_HOME)) != std::string::npos)
                brand_root_visible = true;
        }
        require(brand_root_visible, "complete localized brand root is visible beside the header controls");

        // Only the focused control draws a focus ring.
        const auto ring_at = [&](const PtcOverlayRect &rect) {
            const auto &pal = DARK_OVERLAY_PALETTE;
            const auto pixel = [&](int x, int y) {
                const size_t i = static_cast<size_t>((y * renderer.width + x) * 3);
                return renderer.pixels[i] == pal.accent.r * 17 &&
                    renderer.pixels[i + 1] == pal.accent.g * 17 &&
                    renderer.pixels[i + 2] == pal.accent.b * 17;
            };
            return pixel(rect.x + rect.w / 2, rect.y + 1) && pixel(rect.x + 1, rect.y + rect.h / 2);
        };
        const bool focused_control[] = {focus == 2, focus == 4};
        for (int i = 0; i < 2; ++i)
            require(ring_at(controls[i]) == focused_control[i],
                "cursor focus is visible on exactly the selected header control");
    }
    }
    }
    ptc_ui_language_set_resolved(saved_language);
}

static void test_child_button_bounds(const char *font_path, const std::filesystem::path &dir)
{
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_TRADITIONAL, PTC_UI_LANGUAGE_ENGLISH}) {
        ptc_ui_language_set_resolved(language);
        for (int dark = 0; dark < 2; ++dark) {
            for (const float metric : {1.0f, 1.35f}) {
                for (int state = 0; state < 3; ++state) {
                    tsl::gfx::Renderer renderer(font_path);
                    renderer.horizontal_metric_scale = metric;
                    PtcOverlayBridge bridge{}; PtcOverlayInput input{};
                    PreviewView view;
                    view.bridge_ = &bridge; view.input_ = &input;
                    view.theme_ = dark ? PTC_UI_RESOLVED_DARK : PTC_UI_RESOLVED_LIGHT;
                    auto &status = view.displayed_summary_;
                    status.valid = true; status.unrestricted_today = 1;
                    status.daily_buffer_available = state == 0;
                    status.daily_buffer_claimed = state == 1;
                    view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                        PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
                    const PtcOverlayRect controls[] = {view.page_layout_.buffer, view.page_layout_.redeem};
                    for (const auto &rect : controls) {
                        require(rect.w > 0 && rect.y + rect.h <= PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_BOTTOM,
                            "child controls stay above the Tesla footer");
                        int runs = 0;
                        for (const auto &run : renderer.text_runs) {
                            if (run.x < rect.x || run.x >= rect.x + rect.w || run.y < rect.y - 8) continue;
                            ++runs;
                            require(run.x >= rect.x + 12 && run.y - run.size >= rect.y + 4 &&
                                run.y <= rect.y + rect.h - 4 && run.x + static_cast<int>(
                                    measure_localized(&renderer, run.text.c_str(), run.size).first) <= rect.x + rect.w - 12,
                                "every child button text run stays inside its width and height");
                            // Real system-font metrics truncated the disabled English label
                            // even though the documentation font fit at 1.0. Keep this
                            // current label complete under the existing width stress.
                            if (metric == 1.0f || (language == PTC_UI_LANGUAGE_ENGLISH && state == 2 && rect.x == controls[0].x))
                                require(run.text.find("...") == std::string::npos,
                                    "current labels and width-stressed disabled English buffer remain complete");
                        }
                        require(runs > 0, "available, claimed and unavailable controls keep visible labels");
                    }
                    if (metric == 1.0f) {
                        std::filesystem::create_directories(dir);
                        renderer.save((dir / ("child-buttons-" + std::to_string(language) + "-" +
                            std::to_string(state) + (dark ? "-dark.ppm" : "-light.ppm"))).string());
                    }
                    // Deliberately oversized future translations must also stay bounded.
                    renderer.text_runs.clear();
                    view.draw_button(&renderer, controls[0],
                        "A very long button translation with more words than can fit in this fixed rail",
                        view.current_palette().text_primary);
                    for (const auto &run : renderer.text_runs)
                        require(run.y - run.size >= controls[0].y + 4 && run.y <= controls[0].y + controls[0].h - 4,
                            "oversized future button labels cannot grow into the footer");
                }
            }
        }
    }
    std::puts("PASS: child button bounds and complete three-language labels in both themes, including width pressure");
}

static void test_stale_rest(const char *font_path, const std::filesystem::path &dir, bool write_files = true)
{
    const char *names[] = {"overlay-rest-stale", "overlay-rest-refresh-failed",
        "overlay-rest-refreshing", "overlay-rest-expired"};
    for (int i = 0; i < 4; ++i) {
        if (write_files &&
            !ptc_preview_selected((dir / (std::string(names[i]) + ".ppm")).generic_string().c_str(), false)) continue;
        tsl::gfx::Renderer renderer(font_path);
        PtcOverlayBridge bridge{};
        PtcOverlayInput input{};
        PreviewView view;
        view.bridge_ = &bridge; view.input_ = &input;
        auto &s = view.displayed_summary_;
        s.valid = s.eye_care_available = s.eye_care_enabled = true;
        s.ok = s.temporary_unlocked_available = true;
        s.restricted_now = 1;
        s.day_index = 2469;
        s.eye_care_play_minutes = 40; s.eye_care_rest_minutes = 10;
        s.eye_care_rest_remaining_seconds = 600; s.eye_care_break_id = 123;
        std::snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "resting");
        const u64 receipt_age = [&] {
            if (i != 3) return 121ULL;
            // The watcher only reports the end of a countdown this same view
            // already saw running, so draw it once while it still has time left.
            // A separate renderer keeps this priming frame out of the saved one.
            tsl::gfx::Renderer priming(font_path);
            view.last_refresh_tick_ = armGetSystemTick() - 121ULL * 1000000000ULL;
            view.usage_snapshot_tick_ = view.last_refresh_tick_;
            view.draw_overlay(&priming, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            require(!view.countdown_recheck_pending_,
                "a countdown that still has time left does not re-read status");
            return 600ULL;
        }();
        view.last_refresh_tick_ = armGetSystemTick() - receipt_age * 1000000000ULL;
        view.usage_snapshot_tick_ = view.last_refresh_tick_;
        if (i == 1) { view.error_ = true; view.last_request_kind_ = OverlayRequestKind::Status; }
        if (i == 2) { bridge.waiting = true; view.active_request_kind_ = OverlayRequestKind::Status; }
        renderer.text_runs.clear();
        view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
        if (view.page_identity() != 21 || view.page_layout_.scroll_max != 0)
            std::fprintf(stderr, "Rest preview %s: page=%d, overflow=%d\n", names[i],
                view.page_identity(), view.page_layout_.scroll_max);
        require(view.page_identity() == 21 && view.page_layout_.scroll_max == 0,
            "stale rest stays on its one-screen restriction page");
        bool countdown_visible = false;
        for (const auto &run : renderer.text_runs) {
            if (run.text == "07:59" && run.size == PTC_OVERLAY_FONT_HERO) countdown_visible = true;
        }
        require(countdown_visible == (i != 3), "stale rest countdown stays visible until its real deadline");
        const auto refresh_lines = overlay_wrap(&renderer, ptc_ui_text(i == 2 ?
            PTC_UI_T_REFRESHING : PTC_UI_T_Y_REFRESH), PTC_OVERLAY_FONT_SECONDARY,
            view.page_layout_.refresh.w - 24);
        for (const auto &line : refresh_lines) {
            bool found = false;
            for (const auto &run : renderer.text_runs)
                if (run.text == line && run.x >= view.page_layout_.refresh.x &&
                    run.y <= view.page_layout_.refresh.y + view.page_layout_.refresh.h) found = true;
            require(found, "countdown retains a visible refresh reminder");
        }
        int day, second;
        require(!view.child_status_fresh(s, day, second),
            "displaying a countdown never promotes cached status to fresh");
        // A watched countdown that reaches zero asks for one immediate re-read.
        require(view.countdown_recheck_pending_ == (i == 3),
            "only the expired rest countdown schedules a status re-read");
        renderer.drawRect(0, 648, 448, 72, {0, 0, 0, 13});
        renderer.drawRect(15, 647, 448 - 30, 1, {14, 14, 15, 15});
        draw_overlay_footer_hints(&renderer, view.current_footer_spec(), "12:34", {14, 14, 15, 15});
        if (write_files) renderer.save((dir / (std::string(names[i]) + ".ppm")).string());
    }
}

static void test_child_restriction_refresh(tsl::gfx::Renderer &renderer)
{
    PtcOverlayBridge bridge{};
    PtcOverlayInput input{};
    ptc_overlay_input_init(&input);
    PreviewView view;
    view.bridge_ = &bridge;
    view.input_ = &input;
    view.preview_clock_ = false;
    auto &s = view.displayed_summary_;
    s.valid = s.ok = s.temporary_unlocked_available = s.local_clock_available = true;
    s.day_index = 2498;
    s.local_second_of_day = 23 * 3600;
    s.completed_at = 1793718000;
    s.restricted_now = 1;
    s.daily_restriction_active = true;

    const auto draw = [&](u64 age) {
        view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick() - age * 1000000000ULL;
        renderer.text_runs.clear();
        view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
    };
    const auto shows = [&](PtcUiTextId id) {
        for (const auto &run : renderer.text_runs)
            if (run.text == ptc_ui_text(id)) return true;
        return false;
    };
    const auto check_restricted = [&](PtcUiTextId reason) {
        require(shows(reason) && !shows(PTC_UI_T_PLAYTIME_TODAY) && !shows(PTC_UI_T_OVERLAY_NOW_CAN_PLAY),
            "a restricted overview must keep its reason and never advertise playtime");
    };

    draw(29);
    check_restricted(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE);
    require(!view.status_is_stale(), "action snapshot is still usable at twenty-nine seconds");
    draw(30);
    check_restricted(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE);
    require(view.status_is_stale() && !view.needs_refresh() && !shows(PTC_UI_T_STATUS_PENDING_REFRESH) &&
        std::strcmp(view.parent_action_reason(PTC_OVERLAY_PARENT_ADD_MINUTES),
            ptc_ui_text(PTC_UI_T_PLEASE_REFRESH_THE_STATUS_FIRST)) == 0,
        "action freshness expires at thirty seconds while the displayed status stays fresh");
    draw(44);
    require(!view.needs_refresh() && !shows(PTC_UI_T_STATUS_PENDING_REFRESH), "display is still fresh at forty-four seconds");
    draw(45);
    require(shows(PTC_UI_T_STATUS_PENDING_REFRESH), "expired daily quota shows refresh guidance");
    view.error_ = true;
    view.last_request_kind_ = OverlayRequestKind::Status;
    draw(0);
    check_restricted(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE);
    require(shows(PTC_UI_T_STATUS_PENDING_REFRESH), "failed status fetch preserves the daily restriction");
    view.error_ = false;
    bridge.waiting = true;
    view.active_request_kind_ = OverlayRequestKind::Status;
    draw(0);
    check_restricted(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE);
    require(shows(PTC_UI_T_REFRESHING), "a pending status fetch preserves the daily restriction");

    bridge.waiting = false;
    s.bedtime_available = s.bedtime_enabled = s.bedtime_active = true;
    s.bedtime_start_day_index = s.day_index;
    s.bedtime_start_minute = 21 * 60;
    s.bedtime_end_minute = 7 * 60;
    s.bedtime_window_instance_id = (static_cast<uint64_t>(s.day_index) << 16) | s.bedtime_start_minute;
    draw(30);
    check_restricted(PTC_UI_T_OVERLAY_BEDTIME_CHILD_TITLE);
    require(!shows(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE), "bedtime takes precedence over a concurrent daily restriction");
    s.local_second_of_day = 23 * 3600 + 59 * 60 + 30;
    draw(30);
    require(shows(PTC_UI_T_STATUS_PENDING_REFRESH) && !shows(PTC_UI_T_PLAYTIME_TODAY) &&
        !shows(PTC_UI_T_OVERLAY_BEDTIME_CHILD_TITLE), "crossing midnight requires a fresh status");

    s.local_second_of_day = 23 * 3600;
    s.restricted_now = 0;
    s.unrestricted_today = 1;
    draw(0);
    require(shows(PTC_UI_T_OVERLAY_NOW_CAN_PLAY), "the next confirmed release restores the playable overview");
    view.has_status_snapshot_ = false;
    draw(0);
    require(shows(PTC_UI_T_STATUS_PENDING_REFRESH) && !shows(PTC_UI_T_PLAYTIME_TODAY),
        "no snapshot requires confirmation before displaying playtime");
}

static void test_concurrent_school_rule(tsl::gfx::Renderer &renderer)
{
    PtcOverlayBridge bridge{};
    PtcOverlayInput input{};
    ptc_overlay_input_init(&input);
    PreviewView view;
    view.bridge_ = &bridge;
    view.input_ = &input;
    view.preview_clock_ = false;
    auto &s = view.displayed_summary_;
    s.valid = s.ok = s.temporary_unlocked_available = s.local_clock_available = true;
    s.day_index = 2527;
    s.local_second_of_day = 15 * 3600 + 20 * 60;
    s.completed_at = 1796196000;
    s.restricted_now = 1;
    s.bedtime_available = s.bedtime_enabled = s.bedtime_active = true;
    s.bedtime_start_day_index = s.day_index - 1;
    s.bedtime_start_minute = 23 * 60 + 59;
    s.bedtime_end_minute = 15 * 60 + 21;
    s.bedtime_window_instance_id = (static_cast<uint64_t>(s.bedtime_start_day_index) << 16) | s.bedtime_start_minute;
    s.school.enabled = true;
    s.school.current.active = true;
    s.school.current.start_day_index = s.day_index;
    s.school.current.start_minute = 15 * 60 + 19;
    s.school.current.end_minute = 15 * 60 + 22;

    const auto draw = [&](u64 age) {
        view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick() - age * 1000000000ULL;
        renderer.text_runs.clear();
        view.draw_child_overview(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y, PTC_OVERLAY_CONTENT_W);
    };
    const auto shows = [&](const char *text) {
        return std::any_of(renderer.text_runs.begin(), renderer.text_runs.end(),
            [&](const auto &run) { return run.text == text; });
    };
    const auto saved_language = ptc_ui_language_get_resolved();
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_TRADITIONAL, PTC_UI_LANGUAGE_ENGLISH}) {
        ptc_ui_language_set_resolved(language);
        char current[96];
        std::snprintf(current, sizeof(current), ptc_ui_text(PTC_UI_T_OVERLAY_SCHOOL_ACTIVE_ITEM), 15u, 19u, 15u, 22u);
        draw(0);
        require(shows(ptc_ui_text(PTC_UI_T_OVERLAY_BEDTIME_CHILD_TITLE)) &&
            shows(ptc_ui_text(PTC_UI_T_SCHOOL_LEGEND_CLASS)) && shows(current) &&
            !shows(ptc_ui_text(PTC_UI_T_SCHOOL_TODAY_NONE)),
            "concurrent school keeps the bedtime banner and displays its active range");
        for (const auto &run : renderer.text_runs) {
            if (run.text == current) {
                require(view.same_color(run.color, DARK_OVERLAY_PALETTE.danger) &&
                    run.y >= view.page_layout_.viewport.y &&
                    run.y + run.size <= view.page_layout_.viewport.y + view.page_layout_.viewport.h,
                    "concurrent school range is highlighted and wholly visible");
            }
        }
        draw(45);
        require(shows(ptc_ui_text(PTC_UI_T_STATUS_TO_CONFIRM)) && !shows(current) &&
            !shows(ptc_ui_text(PTC_UI_T_SCHOOL_TODAY_NONE)), "stale concurrent school asks for confirmation");
    }
    int day, second;
    s.local_second_of_day = s.school.current.end_minute * 60 - 10;
    draw(10);
    require(!view.child_status_fresh(s, day, second), "school end requires confirmation before forty-five seconds");
    s.school.next.active = true;
    s.school.next.start_day_index = s.day_index;
    s.school.next.start_minute = s.school.current.end_minute;
    s.school.current.active = false;
    require(!view.child_status_fresh(s, day, second), "next school start requires confirmation before forty-five seconds");
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Overlay overview shows concurrent school in all three languages");
}

static void test_detail_countdown_refresh(tsl::gfx::Renderer &renderer)
{
    const auto setup = [](PreviewView &view, PtcOverlayBridge &bridge, PtcOverlayInput &input) {
        ptc_overlay_input_init(&input);
        view.bridge_ = &bridge;
        view.input_ = &input;
        view.preview_clock_ = false;
        view.status_expanded_ = true;
        auto &s = view.displayed_summary_;
        s.valid = s.local_clock_available = s.remaining_available = true;
        s.ok = s.temporary_unlocked_available = true;
        s.restricted_now = 1;
        s.day_index = 2498;
        s.local_second_of_day = 10 * 3600;
        s.completed_at = 1793671200;
        s.remaining_minutes = 25;
        s.eye_care_available = s.eye_care_enabled = true;
        s.eye_care_play_minutes = 40;
        s.eye_care_rest_minutes = 10;
        s.eye_care_rest_remaining_seconds = 5;
        s.eye_care_break_id = 123;
        std::snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "resting");
    };
    const auto draw_at_age = [&](PreviewView &view, u64 seconds) {
        // The host tick is fixed; age both receipt and request-origin clocks
        // deterministically without sleeping or changing the backend snapshot.
        view.last_refresh_tick_ = view.usage_snapshot_tick_ =
            armGetSystemTick() - seconds * 1000000000ULL;
        renderer.text_runs.clear();
        view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
    };
    for (const bool start_on_overview : {false, true}) {
        PtcOverlayBridge bridge{};
        PtcOverlayInput input{};
        PreviewView view;
        setup(view, bridge, input);
        view.status_expanded_ = !start_on_overview;
        draw_at_age(view, 0);
        require(view.countdown_watch_.armed && view.countdown_watch_.instance_id == 123,
            "overview and details both arm the displayed rest instance");
        view.status_expanded_ = true;
        for (u64 age = 1; age < 5; ++age) {
            draw_at_age(view, age);
            require(view.page_identity() == 4 && !view.countdown_recheck_pending_ &&
                view.child_eye_care_status(view.displayed_summary_).rest_seconds == 5 - static_cast<int>(age),
                "detail countdown advances each second without requesting status");
        }
        draw_at_age(view, 5);
        require(view.countdown_recheck_pending_ && !view.countdown_watch_.armed,
            "detail countdown reaching zero schedules the existing refresh handoff");
        const auto eye = view.child_eye_care_status(view.displayed_summary_);
        require(eye.warning && eye.rest_seconds < 0 &&
            std::strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0 &&
            view.child_is_restricted() && !view.current_state_line(false).normal,
            "elapsed detail countdown waits for backend confirmation, not an inferred release");

        // Production update consumes this flag through begin_status_refresh
        // only when the bridge is idle; the preview tests its producer contract.
        bridge.waiting = true;
        view.active_request_kind_ = OverlayRequestKind::Status;
        draw_at_age(view, 6);
        require(view.countdown_recheck_pending_, "busy bridge retains the one pending countdown refresh");
        bridge.waiting = false;
        int refresh_handoffs = 0;
        for (u64 age = 6; age <= 10; ++age) {
            if (view.countdown_recheck_pending_) {
                view.countdown_recheck_pending_ = false;
                ++refresh_handoffs;
            }
            // Switching back to overview and returning cannot duplicate it.
            view.status_expanded_ = age != 7;
            draw_at_age(view, age);
            require(!view.countdown_recheck_pending_ && view.child_is_restricted(),
                "repeated expired frames and page switches neither re-request nor release the same instance");
        }
        require(refresh_handoffs == 1, "same rest instance produces exactly one countdown refresh handoff");
        require(view.displayed_summary_.eye_care_enabled &&
            view.displayed_summary_.eye_care_rest_remaining_seconds == 5 &&
            std::strcmp(view.displayed_summary_.eye_care_phase, "resting") == 0,
            "countdown rendering never rewrites backend restriction or remaining time");

        // A failed refresh retains the restriction and must not cause a retry loop.
        view.error_ = true;
        view.last_request_kind_ = OverlayRequestKind::Status;
        draw_at_age(view, 11);
        require(!view.countdown_recheck_pending_ && view.child_is_restricted(),
            "failed countdown refresh keeps the last confirmed restriction without automatic retries");
        view.error_ = false;
        auto confirmed = view.displayed_summary_;
        confirmed.restricted_now = 0;
        confirmed.eye_care_rest_remaining_seconds = 0;
        confirmed.eye_care_break_id = 0;
        std::snprintf(confirmed.eye_care_phase, sizeof(confirmed.eye_care_phase), "playing");
        view.displayed_summary_ = confirmed;
        draw_at_age(view, 0);
        require(!view.child_is_restricted() && view.current_state_line(false).normal &&
            !view.countdown_recheck_pending_, "only a backend-confirmed non-resting snapshot releases the detail state");
    }

    for (int flow = 0; flow < 9; ++flow) {
        PtcOverlayBridge bridge{};
        PtcOverlayInput input{};
        PreviewView view;
        setup(view, bridge, input);
        draw_at_age(view, 0); // Arm in details before entering a protected flow.
        switch (flow) {
        case 0: view.parent_view_ = ParentView::Pin; break;
        case 1: view.parent_view_ = ParentView::Actions; break;
        case 2: view.parent_view_ = ParentView::Confirm; break;
        case 3: view.parent_view_ = ParentView::Result; break;
        case 4: view.preview_ready_ = true; break;
        case 5: view.success_visible_ = true; break;
        case 6: view.keypad_active_ = true; break;
        case 7: input.symbols[0] = '1'; input.length = 1; break;
        case 8: view.keypad_active_ = true; view.status_expanded_ = false; break;
        }
        for (const u64 age : {1ULL, 5ULL, 6ULL}) {
            draw_at_age(view, age);
            require(!view.countdown_recheck_pending_ && view.countdown_watch_.armed,
                "PIN, parent, preview, result and code-entry flows do not observe or request countdown refreshes");
        }
    }
    for (const bool valid_instance : {true, false}) {
        PtcOverlayBridge bridge{};
        PtcOverlayInput input{};
        PreviewView view;
        setup(view, bridge, input);
        auto &s = view.displayed_summary_;
        s.bedtime_available = s.bedtime_enabled = s.bedtime_active = true;
        s.bedtime_start_day_index = s.day_index - 1;
        s.bedtime_start_minute = 21 * 60;
        s.bedtime_end_minute = 10 * 60;
        s.bedtime_window_instance_id =
            (static_cast<uint64_t>(s.bedtime_start_day_index) << 16) | s.bedtime_start_minute;
        if (!valid_instance) ++s.bedtime_window_instance_id;
        // Preview builds pin the countdown clock. Supply successive legitimate
        // snapshot seconds to exercise the same bedtime producer without sleeps.
        for (int second = 0; second <= 5; ++second) {
            s.local_second_of_day = 10 * 3600 - 5 + second;
            draw_at_age(view, 0);
            require(view.page_identity() == 4 &&
                view.countdown_recheck_pending_ == (valid_instance && second == 5),
                "bedtime details request a boundary refresh only for a recognized running instance");
            require(view.child_is_restricted(), "bedtime elapsed display does not release the restriction");
        }
        if (!valid_instance) {
            require(!view.countdown_watch_.armed, "invalid bedtime instance never arms a countdown refresh");
            continue;
        }
        require(view.child_policy_status(s).bedtime.state == PTC_POLICY_WAITING,
            "bedtime details show waiting for confirmation at the boundary");
        view.countdown_recheck_pending_ = false;
        view.error_ = true;
        view.last_request_kind_ = OverlayRequestKind::Status;
        draw_at_age(view, 0);
        require(!view.countdown_recheck_pending_ && view.child_is_restricted(),
            "failed bedtime refresh neither retries automatically nor infers release");
        view.error_ = false;
        view.status_expanded_ = false;
        draw_at_age(view, 0);
        view.status_expanded_ = true;
        draw_at_age(view, 0);
        require(!view.countdown_recheck_pending_, "bedtime overview and details share boundary deduplication");
        s.bedtime_active = false;
        s.eye_care_enabled = false;
        s.restricted_now = 0;
        std::snprintf(s.eye_care_phase, sizeof(s.eye_care_phase), "off");
        draw_at_age(view, 0);
        require(!view.child_is_restricted() && !view.countdown_recheck_pending_,
            "only a confirmed inactive bedtime snapshot releases the restriction");
    }
    std::puts("PASS: eye and bedtime details refresh once at zero, wait for backend, and leave protected flows alone");
}

static void test_child_reminder_home(tsl::gfx::Renderer &renderer)
{
    PtcOverlayBridge bridge{};
    PtcOverlayInput input{};
    ptc_overlay_input_init(&input);
    PreviewView view;
    view.bridge_ = &bridge;
    view.input_ = &input;
    view.preview_clock_ = false;
    view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick();
    auto &status = view.displayed_summary_;
    status.valid = status.ok = status.local_clock_available = status.temporary_unlocked_available = true;
    status.day_index = 2498;
    status.completed_at = 1793671200;
    status.local_second_of_day = 6 * 3600;
    status.remaining_available = true;
    status.remaining_minutes = 0;
    status.restricted_now = 0;
    status.daily_buffer_available = true;
    const auto draw = [&] {
        renderer.text_runs.clear();
        view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
    };
    const auto shows = [&](PtcUiTextId text) {
        const auto lines = overlay_wrap(&renderer, ptc_ui_text(text), PTC_OVERLAY_FONT_TITLE_LG,
            PTC_OVERLAY_CONTENT_W - 28);
        return !lines.empty() && std::all_of(lines.begin(), lines.end(), [&](const auto &line) {
            return std::any_of(renderer.text_runs.begin(), renderer.text_runs.end(), [&](const auto &run) {
                return run.size == PTC_OVERLAY_FONT_TITLE_LG && run.text == line;
            });
        });
    };
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_NONE && !shows(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE),
        "zero balance alone does not paint a confirmed daily restriction");
    status.restricted_now = 1;
    status.daily_restriction_active = true;
    status.remaining_minutes = 12;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_DAILY && shows(PTC_UI_T_OVERLAY_QUOTA_DONE_TITLE) &&
        view.page_layout_.redeem.w > 0 && view.page_layout_.buffer.w > 0,
        "confirmed daily restriction paints its title and keeps recovery entries even with separate balance");
    status.dock_available = status.dock_restriction_active = true;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_DOCK && view.page_identity() == 22,
        "TV restriction takes priority over daily on the home frame");
    status.eye_care_available = status.eye_care_enabled = true;
    status.eye_care_break_id = 7;
    status.eye_care_play_minutes = 40;
    status.eye_care_rest_minutes = 10;
    status.eye_care_rest_remaining_seconds = 5;
    std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "resting");
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_EYE && view.page_identity() == 21,
        "eye restriction takes priority over TV and daily");
    status.bedtime_available = status.bedtime_enabled = status.bedtime_active = true;
    status.bedtime_start_day_index = status.day_index - 1;
    status.bedtime_start_minute = 21 * 60;
    status.bedtime_end_minute = 7 * 60;
    status.bedtime_window_instance_id =
        (static_cast<uint64_t>(status.bedtime_start_day_index) << 16) | status.bedtime_start_minute;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_BEDTIME && view.page_identity() == 20 &&
        view.countdown_watch_.instance_id == status.bedtime_window_instance_id &&
        view.child_policy_status(status).bedtime.minutes == 60,
        "bedtime frame and watcher use the same main reason and the reported end time");
    PtcReasonDetail offer{};
    offer.day = status.day_index;
    offer.reason = PTC_REASON_BEDTIME;
    offer.instance = status.bedtime_window_instance_id;
    require(ptc_overlay_detail_matches(&offer, &status), "the drawn bedtime snapshot can match its offer");
    ++offer.instance;
    require(!ptc_overlay_detail_matches(&offer, &status), "a different bedtime instance cannot confirm");
    view.status_expanded_ = true;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_NONE, "manual details do not confirm an automatic home frame");
    view.status_expanded_ = false;
    status.local_second_of_day = 7 * 3600;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_NONE && view.countdown_recheck_pending_,
        "an elapsed bedtime still displays but cannot confirm the offer");
    status.bedtime_active = false;
    view.error_ = true;
    view.last_request_kind_ = OverlayRequestKind::Status;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_NONE, "a failed refresh cannot confirm a cached eye frame");
    view.error_ = false;
    status.temporary_unlocked = true;
    draw();
    require(view.child_drawn_reason_ == PTC_REASON_NONE, "official unlock cannot acknowledge a restriction");
}

static void test_parent_cards(tsl::gfx::Renderer &renderer)
{
    PreviewView view;
    view.parent_view_ = ParentView::Actions;
    view.page_layout_.viewport = ptc_overlay_rect(16, 100, 416, 400);
    for (const auto *label : {"Quick grant", "Restore all pre-install settings and deactivate the current configuration"}) {
        view.flow_y_ = 100;
        renderer.text_runs.clear();
        const auto rect = view.flow_card(&renderer, label, "15 min", "A supporting explanation that wraps without losing its content",
            32, DARK_OVERLAY_PALETTE.text_primary, DARK_OVERLAY_PALETTE.danger,
            PTC_OVERLAY_PARENT_UNLIMITED, true);
        require(rect.h >= PTC_OVERLAY_PARENT_CARD_MIN_H && rect.h <= view.page_layout_.viewport.h,
            "parent action decoration must preserve readable, reachable measured cards");
        for (const auto &run : renderer.text_runs) {
            require(run.x >= rect.x + 14 && run.x + static_cast<int>(measure_localized(
                &renderer, run.text.c_str(), run.size).first) <= rect.x + rect.w - 14,
                "parent action icons must not overlap or clip measured text");
            require(run.y <= rect.y + rect.h, "all parent explanations must stay inside their measured card");
        }
    }
}

static void test_parent_contextual_actions(tsl::gfx::Renderer &renderer)
{
    PtcOverlayBridge bridge{};
    PtcOverlayInput input{};
    ptc_overlay_input_init(&input);
    PreviewView view;
    view.bridge_ = &bridge;
    view.input_ = &input;
    view.preview_clock_ = false;
    view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick();
    auto &s = view.displayed_summary_;
    s.valid = s.ok = s.local_clock_available = true;
    s.day_index = 2530;
    s.local_second_of_day = 10 * 3600;
    s.completed_at = 1796455200;
    s.dock_available = s.undocked_limit_enabled = s.dock_restriction_active = true;
    s.bedtime_available = s.bedtime_enabled = s.bedtime_active = true;
    s.bedtime_start_day_index = s.day_index - 1;
    s.bedtime_start_minute = 21 * 60;
    s.bedtime_end_minute = 12 * 60;
    s.bedtime_window_instance_id =
        (static_cast<uint64_t>(s.bedtime_start_day_index) << 16) | s.bedtime_start_minute;

    const auto saved_language = ptc_ui_language_get_resolved();
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_ENGLISH, PTC_UI_LANGUAGE_TRADITIONAL}) {
        ptc_ui_language_set_resolved(language);
        for (const int promoted : {static_cast<int>(PTC_OVERLAY_PARENT_WAIVE_DOCK),
                 static_cast<int>(PTC_OVERLAY_PARENT_SKIP_BEDTIME)}) {
            view.parent_view_ = ParentView::Actions;
            view.promoted_parent_action_ = promoted;
            view.parent_action_ = view.parent_first_visible_action();
            require(view.parent_action_ == promoted,
                "promoted active waiver becomes the default focus on the single parent page");
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            int vis[PTC_OVERLAY_PARENT_ACTION_COUNT];
            const int vis_count = view.parent_visible_actions(vis);
            require(vis_count == 2 && vis[0] == promoted,
                "single contextual parent page shows only currently available actions with promoted first");
            for (int i = 0; i < vis_count; ++i) {
                require(view.parent_action_reason(static_cast<PtcOverlayParentAction>(vis[i])) == nullptr,
                    "unavailable actions must never appear on the single parent page");
            }
            require(view.page_layout_.scroll_max == 0,
                "contextual parent action page must fit on one screen without scrolling");
        }

        // Empty state when unlimited today and no other active/skippable rules exist.
        PreviewView empty = view;
        empty.displayed_summary_.dock_restriction_active = false;
        empty.displayed_summary_.undocked_limit_enabled = false;
        empty.displayed_summary_.bedtime_enabled = false;
        empty.displayed_summary_.bedtime_active = false;
        empty.displayed_summary_.unrestricted_today = 1;
        empty.promoted_parent_action_ = -1;
        empty.parent_action_ = empty.parent_first_visible_action();
        require(empty.parent_action_ == -1, "empty parent page focuses refresh");
        empty.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
        require(empty.page_layout_.scroll_max == 0,
            "empty contextual parent page fits without scrolling");

        // Child home hides disabled (idle) rules so the overview stays minimal.
        PreviewView home;
        home.bridge_ = &bridge;
        home.input_ = &input;
        home.preview_clock_ = false;
        home.last_refresh_tick_ = home.usage_snapshot_tick_ = armGetSystemTick();
        auto &hs = home.displayed_summary_;
        hs.valid = hs.ok = hs.local_clock_available = hs.remaining_available = true;
        hs.day_index = 2530;
        hs.local_second_of_day = 10 * 3600;
        hs.completed_at = 1796455200;
        hs.remaining_minutes = 40;
        hs.bedtime_available = hs.dock_available = hs.dock_policy_available = hs.eye_care_available = true;
        hs.bedtime_enabled = hs.eye_care_enabled = hs.force_docked = hs.undocked_limit_enabled = false;
        std::snprintf(hs.operation_mode, sizeof(hs.operation_mode), "undocked");
        std::snprintf(hs.eye_care_phase, sizeof(hs.eye_care_phase), "off");
        renderer.text_runs.clear();
        home.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
            PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
        for (const auto &run : renderer.text_runs) {
            require(run.text != ptc_ui_text(PTC_UI_T_OVERLAY_SECTION_RULES),
                "child home omits the rules section when all optional rules are disabled");
        }
    }
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Contextual single-page parent menu and minimal child home verified (3 languages)");
}

static void test_child_school_next_date(tsl::gfx::Renderer &renderer)
{
    const auto saved_language = ptc_ui_language_get_resolved();
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_TRADITIONAL, PTC_UI_LANGUAGE_ENGLISH}) {
        ptc_ui_language_set_resolved(language);
        auto make_view = [&](PtcOverlayBridge &bridge, PtcOverlayInput &input) {
            ptc_overlay_input_init(&input);
            PreviewView view;
            view.bridge_ = &bridge;
            view.input_ = &input;
            view.preview_clock_ = false;
            view.last_refresh_tick_ = view.usage_snapshot_tick_ = armGetSystemTick();
            auto &s = view.displayed_summary_;
            s.valid = s.ok = s.local_clock_available = s.temporary_unlocked_available = true;
            s.day_index = 2530; // 2026-12-05 (Saturday)
            s.local_second_of_day = 7 * 3600;
            s.completed_at = 1796444400;
            s.remaining_available = true;
            s.remaining_minutes = 60;
            s.school.available = s.school.enabled = true;
            return view;
        };
        auto check_text_and_color = [&](PreviewView &view, const char *expected, tsl::Color expected_color) {
            bool found = false;
            for (const auto &run : renderer.text_runs) {
                if (run.text == expected && view.same_color(run.color, expected_color)) {
                    found = true;
                    break;
                }
            }
            require(found, "child overview and details must show unambiguous school next date and semantic color");
        };

        struct Case {
            uint16_t offset;
            tsl::Color color;
            const char *expected_zh_hans;
            const char *expected_zh_hant;
            const char *expected_en;
        };
        const Case cases[] = {
            {0, DARK_OVERLAY_PALETTE.accent, "今日 08:00-12:00", "今日 08:00-12:00", "Today 08:00-12:00"},
            {1, DARK_OVERLAY_PALETTE.text_secondary, "明天 08:00-12:00", "明天 08:00-12:00", "Tomorrow 08:00-12:00"},
            {2, DARK_OVERLAY_PALETTE.text_secondary, "周一 08:00-12:00", "週一 08:00-12:00", "Mon 08:00-12:00"},
            {7, DARK_OVERLAY_PALETTE.text_secondary, "12月12日 08:00-12:00", "12月12日 08:00-12:00", "12/12 08:00-12:00"},
        };
        for (const auto &tc : cases) {
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            auto view = make_view(bridge, input);
            view.displayed_summary_.school.next = {true, static_cast<uint16_t>(2530u + tc.offset),
                480, 720, 1, PTC_BEDTIME_SOURCE_WEEKLY};
            const char *expected = language == PTC_UI_LANGUAGE_SIMPLIFIED ? tc.expected_zh_hans
                : language == PTC_UI_LANGUAGE_TRADITIONAL ? tc.expected_zh_hant : tc.expected_en;

            renderer.text_runs.clear();
            view.status_expanded_ = false;
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            require(view.page_layout_.scroll_max == 0, "school next date on child overview must fit on one screen");
            check_text_and_color(view, expected, tc.color);

            renderer.text_runs.clear();
            view.status_expanded_ = true;
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            check_text_and_color(view, expected, tc.color);
        }

        // No school in next 7 days -> explicit no-school text in muted color
        {
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            auto view = make_view(bridge, input);
            renderer.text_runs.clear();
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            require(view.page_layout_.scroll_max == 0, "no-school overview must fit on one screen");
            check_text_and_color(view, ptc_ui_text(PTC_UI_T_SCHOOL_TODAY_NONE), DARK_OVERLAY_PALETTE.text_secondary);
        }

        // Concurrent restriction (eye care resting) + Saturday looking ahead to Monday -> still fits on one screen
        {
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            auto view = make_view(bridge, input);
            view.displayed_summary_.restricted_now = 1;
            view.displayed_summary_.eye_care_available = view.displayed_summary_.eye_care_enabled = true;
            view.displayed_summary_.eye_care_break_id = 55;
            view.displayed_summary_.eye_care_play_minutes = 40;
            view.displayed_summary_.eye_care_rest_minutes = 10;
            view.displayed_summary_.eye_care_rest_remaining_seconds = 300;
            std::snprintf(view.displayed_summary_.eye_care_phase, sizeof(view.displayed_summary_.eye_care_phase), "resting");
            view.displayed_summary_.school.next = {true, 2532, 480, 720, 1, PTC_BEDTIME_SOURCE_WEEKLY};
            renderer.text_runs.clear();
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            require(view.page_layout_.scroll_max == 0, "restricted overview with weekday school must fit on one screen");
        }
    }
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Child overview and details disambiguate school next day across all three languages");
}

static void test_surface_outline(tsl::gfx::Renderer &renderer)
{
    PreviewView view;
    const tsl::Color background{1, 2, 3, 15};
    // Code slots, keypad keys, refresh, footer buttons and both card widths.
    for (const auto &dimensions : {std::pair<int, int>{44, 64}, {124, 56}, {136, 40},
        {416, PTC_OVERLAY_RAIL_H}, {408, 114}, {404, PTC_OVERLAY_PARENT_CARD_COMPACT_H},
        {404, PTC_OVERLAY_PARENT_CARD_MIN_H}}) {
        for (const bool emphasized : {false, true}) {
            for (const auto color : {DARK_OVERLAY_PALETTE.border_control,
                DARK_OVERLAY_PALETTE.accent, DARK_OVERLAY_PALETTE.danger}) {
                std::fill(renderer.pixels.begin(), renderer.pixels.end(), 17);
                const auto rect = ptc_overlay_rect(16, 40, dimensions.first, dimensions.second);
                view.draw_dashboard_surface(&renderer, rect, background, color, emphasized);
                const auto border_pixel = [&](int x, int y) {
                    const size_t offset = ((rect.y + y) * renderer.width + rect.x + x) * 3;
                    return renderer.pixels[offset] == color.r * 17 &&
                        renderer.pixels[offset + 1] == color.g * 17 && renderer.pixels[offset + 2] == color.b * 17;
                };
                std::vector<bool> visited(rect.w * rect.h, false);
                std::vector<std::pair<int, int>> queue{{3, 0}};
                visited[3] = true;
                for (size_t head = 0; head < queue.size(); ++head) {
                    const auto [x, y] = queue[head];
                    for (const auto &delta : {std::pair<int, int>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                        const int nx = x + delta.first, ny = y + delta.second;
                        if (nx < 0 || ny < 0 || nx >= rect.w || ny >= rect.h) continue;
                        const int index = ny * rect.w + nx;
                        if (!visited[index] && border_pixel(nx, ny)) {
                            visited[index] = true;
                            queue.emplace_back(nx, ny);
                        }
                    }
                }
                for (int y = 0; y < rect.h; ++y)
                    for (int x = 0; x < rect.w; ++x)
                        if (border_pixel(x, y)) require(visited[y * rect.w + x],
                            "every normal and emphasized outline must form one connected border");
                for (const int x : {0, rect.w - 1})
                    for (const int y : {3, rect.h - 4}) require(border_pixel(x, y),
                        "all four chamfered corners must connect to their vertical strokes");
            }
        }
    }
}

static void test_dynamic_footer_hints(const char *font_path)
{
    const auto saved_language = ptc_ui_language_get_resolved();
    for (const float width_scale : {1.0f, 1.35f}) {
        tsl::gfx::Renderer renderer(font_path);
        renderer.horizontal_metric_scale = width_scale;
        for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_ENGLISH,
                 PTC_UI_LANGUAGE_TRADITIONAL}) {
            ptc_ui_language_set_resolved(language);
            const auto &pal = DARK_OVERLAY_PALETTE;
            const OverlayFooterSpec specs[] = {
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CLOSE), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_OK), pal.text_primary},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_EXECUTE), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CONTINUE), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_HOLD_A), pal.danger},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_UNAVAILABLE), pal.warning},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_REFRESH), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_EXPAND), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_COLLAPSE), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_BACK), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_VERIFY), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CANCEL), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_INPUT), pal.text_primary},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CANCEL), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_SUBMIT), pal.accent},
                {ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CANCEL), pal.text_primary,
                 ptc_ui_text(PTC_UI_T_OVERLAY_NAV_CONFIRM), pal.accent},
            };
            for (const auto &spec : specs) {
                const auto geom = draw_overlay_footer_hints(&renderer, spec, "23:59", pal.text_primary);
                require(geom.left_x == PTC_OVERLAY_CONTENT_X && geom.left_x + geom.left_w < 150,
                    "footer B hint must stay inside libtesla's x<150 touch-back zone");
                require(geom.action_x >= PTC_OVERLAY_FOOTER_SAFE_X && geom.action_w > 0,
                    "footer action hint must start outside libtesla's x<150 touch-back zone");
                require(geom.action_x + geom.action_w <= geom.clock_x - 8,
                    "footer action hint must not collide with the clock under 1.35x width stress");
                require(geom.clock_x + geom.clock_w <= 448 - PTC_OVERLAY_CONTENT_X,
                    "footer clock must stay inside the right sidebar margin");
            }
            // Verify standard PIN numpad mode fits on one screen with no duplicate backspace.
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            ptc_overlay_input_init(&input);
            PreviewView pin_view;
            pin_view.bridge_ = &bridge;
            pin_view.input_ = &input;
            pin_view.parent_view_ = ParentView::Pin;
            pin_view.parent_pin_standard_keypad_ = true;
            pin_view.displayed_summary_.valid = true;
            pin_view.displayed_summary_.remaining_available = true;
            pin_view.displayed_summary_.remaining_minutes = 25;
            pin_view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            require(pin_view.page_layout_.scroll_max == 0,
                "standard PIN numpad must fit on one screen without scrolling");
            require(pin_view.page_layout_.backspace.w == 0 && pin_view.page_layout_.secondary.w == 0 &&
                pin_view.page_layout_.primary.w == PTC_OVERLAY_CONTENT_W,
                "standard PIN numpad removes duplicate backspace and B back rail buttons");
            const auto &num_vp = pin_view.page_layout_.viewport;
            const auto &num_toggle = pin_view.page_layout_.pin_keys[10];
            require(num_toggle.w > 0 && num_toggle.h > 0 &&
                num_toggle.x >= num_vp.x && num_toggle.y >= num_vp.y &&
                num_toggle.x + num_toggle.w <= num_vp.x + num_vp.w &&
                num_toggle.y + num_toggle.h <= num_vp.y + num_vp.h,
                "standard PIN numpad toggle button must fit inside viewport");
            const auto pin_footer = pin_view.current_footer_spec();
            require(std::strcmp(pin_footer.action_text, ptc_ui_text(PTC_UI_T_OVERLAY_NAV_INPUT)) == 0,
                "numpad PIN footer advertises A Input while focused on keypad");
            pin_view.parent_pin_standard_keypad_ = false;
            auto verify_dial_compass = [&](const char *scene_label) {
                pin_view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                    PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
                require(pin_view.page_layout_.scroll_max == 0,
                    (std::string("dial-pad PIN must fit on one screen without scrolling: ") + scene_label).c_str());
                const auto &dial_vp = pin_view.page_layout_.viewport;
                const auto &dial_toggle = pin_view.page_layout_.pin_keys[10];
                require(dial_toggle.w > 0 && dial_toggle.h > 0 &&
                    dial_toggle.x >= dial_vp.x && dial_toggle.y >= dial_vp.y &&
                    dial_toggle.x + dial_toggle.w <= dial_vp.x + dial_vp.w &&
                    dial_toggle.y + dial_toggle.h <= dial_vp.y + dial_vp.h,
                    (std::string("dial-pad PIN toggle button must fit inside viewport: ") + scene_label).c_str());
                auto rect_cx = [](PtcOverlayRect rect) { return rect.x + rect.w / 2; };
                auto rect_cy = [](PtcOverlayRect rect) { return rect.y + rect.h / 2; };
                const auto &keys = pin_view.page_layout_.pin_keys;
                // pin_keys[0..7] order: {8, 1, 2, 7, 3, 6, 5, 4}
                for (int idx = 0; idx < 8; ++idx) {
                    require(keys[idx].w > 0 && keys[idx].h > 0 &&
                        keys[idx].x >= dial_vp.x && keys[idx].y >= dial_vp.y &&
                        keys[idx].x + keys[idx].w <= dial_vp.x + dial_vp.w &&
                        keys[idx].y + keys[idx].h <= dial_vp.y + dial_vp.h,
                        (std::string("compass node must stay inside viewport: ") + scene_label).c_str());
                    for (int other = idx + 1; other < 8; ++other) {
                        const bool overlaps =
                            keys[idx].x < keys[other].x + keys[other].w &&
                            keys[other].x < keys[idx].x + keys[idx].w &&
                            keys[idx].y < keys[other].y + keys[other].h &&
                            keys[other].y < keys[idx].y + keys[idx].h;
                        require(!overlaps,
                            (std::string("compass nodes must not overlap: ") + scene_label).c_str());
                    }
                }
                const int hub_cx = (rect_cx(keys[3]) + rect_cx(keys[4])) / 2;
                const int hub_cy = (rect_cy(keys[1]) + rect_cy(keys[6])) / 2;
                const int rx = (rect_cx(keys[4]) - rect_cx(keys[3])) / 2;
                const int ry = (rect_cy(keys[6]) - rect_cy(keys[1])) / 2;
                require(rx > 0 && rx == ry,
                    (std::string("dial-pad PIN compass must be a true 1:1 circle: ") + scene_label).c_str());
                for (const int diag_idx : {0, 2, 5, 7}) {
                    const int dx = std::abs(rect_cx(keys[diag_idx]) - hub_cx);
                    const int dy = std::abs(rect_cy(keys[diag_idx]) - hub_cy);
                    require(dx > 0 && dx == dy,
                        (std::string("dial-pad PIN diagonals must lie at exact 45 degrees: ") + scene_label).c_str());
                }
            };
            verify_dial_compass("normal");
            const auto dial_footer = pin_view.current_footer_spec();
            require(std::strcmp(dial_footer.action_text, ptc_ui_text(PTC_UI_T_OVERLAY_NAV_VERIFY)) == 0,
                "dial-pad PIN footer advertises + Verify instead of misleading A OK");
            pin_view.displayed_summary_.remaining_minutes = 0;
            pin_view.displayed_summary_.restricted_now = 1;
            verify_dial_compass("restricted");
            std::snprintf(pin_view.pin_message_, sizeof(pin_view.pin_message_), "%s",
                ptc_ui_text(PTC_UI_T_PIN_INVALID));
            verify_dial_compass("error");
            pin_view.pin_message_[0] = '\0';
        }
    }
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Dynamic overlay host footer fits all three languages and clears x<150 touch-back");
}

static void test_code_mask_and_blind_stick(tsl::gfx::Renderer &renderer)
{
    const auto saved_language = ptc_ui_language_get_resolved();
    for (const auto language : {PTC_UI_LANGUAGE_SIMPLIFIED, PTC_UI_LANGUAGE_TRADITIONAL, PTC_UI_LANGUAGE_ENGLISH}) {
        ptc_ui_language_set_resolved(language);
        for (int dark = 0; dark < 2; ++dark) {
            PreviewView view;
            PtcOverlayBridge bridge{};
            PtcOverlayInput input{};
            ptc_overlay_input_init(&input);
            input.length = 4;
            std::snprintf(input.symbols, sizeof(input.symbols), "5829");
            view.bridge_ = &bridge;
            view.input_ = &input;
            view.preview_clock_ = true;
            view.theme_ = dark ? PTC_UI_RESOLVED_DARK : PTC_UI_RESOLVED_LIGHT;
            view.keypad_active_ = true;
            view.code_masked_ = true;
            view.code_stick_mode_ = false;
            view.displayed_summary_.valid = true;
            view.displayed_summary_.ok = true;
            view.displayed_summary_.remaining_available = true;
            view.displayed_summary_.remaining_minutes = 30;
            renderer.text_runs.clear();
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            std::string drawn;
            for (const auto &run : renderer.text_runs) drawn += run.text + " ";
            require(drawn.find("5829") == std::string::npos,
                "masked offline code keypad must never draw entered digits");
            require(drawn.find("•") != std::string::npos,
                "masked offline code keypad must render bullet placeholders");
            require(drawn.find(ptc_ui_text(PTC_UI_T_CODE_SHOW_DIGITS_BTN)) != std::string::npos &&
                drawn.find(ptc_ui_text(PTC_UI_T_CODE_STICK_MODE_BTN)) != std::string::npos,
                "masked offline code keypad must visibly draw L/ZR toggle labels");

            view.code_stick_mode_ = true;
            renderer.text_runs.clear();
            view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
            drawn.clear();
            for (const auto &run : renderer.text_runs) drawn += run.text + " ";
            require(drawn.find("5829") == std::string::npos,
                "blind stick offline code mode must never draw entered digits");
            require(drawn.find("•") != std::string::npos,
                "blind stick offline code mode must keep bullet placeholders");
            require(drawn.find(ptc_ui_text(PTC_UI_T_CODE_MASK_LOCKED_BTN)) != std::string::npos &&
                drawn.find(ptc_ui_text(PTC_UI_T_CODE_KEYPAD_MODE_BTN)) != std::string::npos,
                "blind stick offline code mode must visibly draw locked mask and keypad switch labels");
        }
    }
    ptc_ui_language_set_resolved(saved_language);
    std::puts("PASS: Overlay masked and blind stick code entry in three languages and both themes");
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    try {
        tsl::gfx::Renderer renderer(argv[1]);
        const bool no_write = std::strcmp(argv[2], "--check-all-scenes") == 0;
        test_code_mask_and_blind_stick(renderer);
        if (!no_write) {
            test_child_policy_freshness();
            test_school_confirmation();
            test_disabled_status(argv[1]);
            test_child_restriction_refresh(renderer);
            test_concurrent_school_rule(renderer);
            test_detail_countdown_refresh(renderer);
            test_child_reminder_home(renderer);
            test_child_cards(renderer);
            test_parent_cards(renderer);
            test_parent_contextual_actions(renderer);
            test_child_school_next_date(renderer);
            test_surface_outline(renderer);
            test_child_header_controls(argv[1]);
            test_dynamic_footer_hints(argv[1]);
            if (std::strcmp(argv[2], "--check-header") == 0) {
                test_child_button_bounds(argv[1], "build/host/ui-regression-previews/overlay");
                std::puts("PASS: Overlay header brand, controls and focus in three languages");
                return 0;
            }
        }
        const PtcUiLanguagePreference languages[] = {PTC_UI_LANGUAGE_SIMPLIFIED,
            PTC_UI_LANGUAGE_ENGLISH, PTC_UI_LANGUAGE_TRADITIONAL};
        const char *folders[] = {"", "en/", "zh_hant/"};
        const char *scenes[] = {"overlay-code-entry", "overlay-code-confirm", "overlay-code-success",
            "overlay-parent-actions", "overlay-bedtime", "overlay-eye-care", "overlay-unknown",
            "overlay-dock-handheld", "overlay-dock-restricted", "overlay-dock-waiver",
            "overlay-policy-pending", "overlay-policy-expanded", "overlay-policy-active",
            "overlay-policy-tv-empty", "overlay-policy-stale", "overlay-policy-success-detail",
            "overlay-policy-error-detail", "overlay-parent-top", "overlay-parent-middle", "overlay-parent-empty",
            "overlay-parent-pin", "overlay-parent-pin-error", "overlay-parent-restore-confirm", "overlay-parent-result",
            "overlay-parent-error", "overlay-code-danger", "overlay-code-capped", "overlay-code-pending",
            "overlay-code-failed", "overlay-child-bedtime", "overlay-code-full", "overlay-code-unlimited",
            "overlay-code-busy", "overlay-code-changed", "overlay-max-minutes", "overlay-overview-bottom",
            "overlay-restriction-bottom", "overlay-code-interrupted", "overlay-eye-playing",
            "overlay-eye-paused", "overlay-eye-stale", "overlay-eye-boundary", "overlay-eye-unknown",
            "overlay-eye-details", "overlay-eye-off", "overlay-eye-multiple-limits",
            "overlay-eye-refresh-failed", "overlay-eye-cross-day", "overlay-eye-partial",
            "overlay-eye-rest-boundary", "overlay-eye-unlimited", "overlay-quota-unknown",
            "overlay-parent-pending", "overlay-parent-stale", "overlay-parent-busy", "overlay-parent-pin-cooldown",
            "overlay-console-usage", "overlay-console-unknown",
            "overlay-console-details", "overlay-console-details-unknown", "overlay-parent-pin-clock-unavailable",
            "overlay-auto-detail-eye", "overlay-school"};
        auto run_language_pass = [&](int language) -> int {
            int child_overflows = 0;
            ptc_ui_language_set_resolved(languages[language]);
            test_text_layout(renderer);
            auto dir = no_write ? std::filesystem::path(folders[language]) / "overlay" :
                std::filesystem::path(argv[2]) / folders[language] / "overlay";
            if (!no_write) {
                if (!ptc_preview_selected(dir.generic_string().c_str(), true)) return 0;
                std::filesystem::create_directories(dir);
            }
            test_stale_rest(argv[1], dir, !no_write);
            for (int scene = 0; scene < static_cast<int>(sizeof(scenes) / sizeof(scenes[0])); ++scene) {
                if (!no_write &&
                    !ptc_preview_selected((dir / (std::string(scenes[scene]) + ".ppm")).generic_string().c_str(), false)) continue;
                PtcOverlayBridge bridge{};
                PtcOverlayInput input{};
                ptc_overlay_input_init(&input);
                PreviewView view;
                view.bridge_ = &bridge; view.input_ = &input;
                auto &status = view.displayed_summary_;
                status.valid = true; status.remaining_available = true; status.remaining_minutes = 25;
                status.ok = status.temporary_unlocked_available = true;
                status.played_minutes_available = true; status.played_minutes = 35;
                status.unrestricted_today = 0; status.daily_buffer_available = true;
                status.day_index = 2469;
                status.bedtime_available = status.dock_policy_available = true;
                status.eye_care_available = true;
                std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "off");
                status.eye_care_play_minutes = 40;
                status.eye_care_rest_minutes = 10;
                std::snprintf(status.rule_source, sizeof(status.rule_source), "weekly");
                if (scene == 0) {
                    std::snprintf(input.symbols, sizeof(input.symbols), "1234");
                    input.length = 4;
                    view.keypad_active_ = true;
                } else {
                    input.length = 0;
                    input.symbols[0] = '\0';
                    view.keypad_active_ = false;
                }
                if (scene == 1) {
                    view.preview_ready_ = true;
                    view.preview_summary_ = status;
                    view.preview_summary_.grant_minutes = 30;
                    view.preview_summary_.remaining_after_available = true;
                    view.preview_summary_.remaining_after_minutes = 55;
                } else if (scene == 2) {
                    view.success_visible_ = true; view.redemption_before_ = status;
                    view.preview_summary_.grant_minutes = 30;
                    status.remaining_minutes = 55; status.grant_minutes = 30;
                } else if (scene == 3) {
                    view.parent_view_ = ParentView::Actions;
                    status.dock_available = true;
                    status.undocked_limit_enabled = true;
                    status.dock_restriction_active = true;
                    view.promoted_parent_action_ = PTC_OVERLAY_PARENT_WAIVE_DOCK;
                    view.parent_action_ = PTC_OVERLAY_PARENT_WAIVE_DOCK;
                } else if (scene == 4) {
                    status.bedtime_active = true; status.bedtime_enabled = true;
                    status.bedtime_start_day_index = status.day_index - 1;
                    status.bedtime_start_minute = 21 * 60;
                    status.bedtime_end_minute = 9 * 60;
                    status.bedtime_window_instance_id =
                        (static_cast<u64>(status.bedtime_start_day_index) << 16) | status.bedtime_start_minute;
                    view.parent_view_ = ParentView::Child;
                } else if (scene == 5) {
                    status.eye_care_enabled = true; status.eye_care_rest_remaining_seconds = 300;
                    status.eye_care_break_id = 123;
                    std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "resting");
                } else if (scene == 6) {
                    status = {}; view.has_status_snapshot_ = false; view.last_refresh_tick_ = 0;
                }
                if (scene >= 7) {
                    status.dock_available = status.undocked_usage_available = true;
                    status.undocked_limit_enabled = true;
                    status.undocked_daily_minutes = 30;
                    status.undocked_used_minutes = scene == 7 ? 12 : 30;
                    status.undocked_remaining_minutes = scene == 7 ? 18 : 0;
                    std::snprintf(status.operation_mode, sizeof(status.operation_mode), "undocked");
                    if (scene >= 8) status.dock_restriction_active = true;
                    if (scene == 9) {
                        view.parent_view_ = ParentView::Confirm;
                        view.parent_action_ = PTC_OVERLAY_PARENT_WAIVE_DOCK;
                    }
                }
                if (scene >= 10) {
                    status.dock_restriction_active = false;
                    status.dock_available = status.undocked_usage_available = true;
                    status.undocked_limit_enabled = true;
                    status.undocked_daily_minutes = 30;
                    status.undocked_used_minutes = 12;
                    status.undocked_remaining_minutes = 18;
                    status.bedtime_enabled = status.bedtime_next_available = true;
                    status.bedtime_next_start_day_index = status.day_index;
                    status.bedtime_next_start_minute = 540;
                    status.bedtime_next_end_minute = 420;
                    status.bedtime_next_window_instance_id = (static_cast<u64>(status.day_index) << 16) | 540;
                    if (scene == 11) view.status_expanded_ = true;
                    if (scene == 12) {
                        status.bedtime_active = true;
                        status.bedtime_start_day_index = status.day_index - 1;
                        status.bedtime_start_minute = 1260;
                        status.bedtime_end_minute = 526;
                        status.bedtime_window_instance_id = (static_cast<u64>(status.day_index - 1) << 16) | 1260;
                        status.dock_restriction_active = true;
                        status.undocked_used_minutes = 30;
                        status.undocked_remaining_minutes = 0;
                    }
                    if (scene == 13) {
                        status.undocked_remaining_minutes = 0;
                        status.undocked_used_minutes = 30;
                        std::snprintf(status.operation_mode, sizeof(status.operation_mode), "docked");
                    }
                    if (scene == 14) view.last_refresh_tick_ -= 45000000000ULL;
                    if (scene >= 15) {
                        view.status_expanded_ = true;
                        view.success_visible_ = scene == 15;
                        view.error_ = scene == 16;
                        view.last_request_kind_ = OverlayRequestKind::Status;
                    }
                }
                if (scene >= 17) {
                    status.dock_restriction_active = status.bedtime_active = false;
                    view.status_expanded_ = view.success_visible_ = view.error_ = false;
                    view.parent_view_ = ParentView::Child;
                    if (scene <= 19) {
                        view.parent_view_ = ParentView::Actions;
                        if (scene == 17) {
                            view.promoted_parent_action_ = -1;
                            view.parent_action_ = PTC_OVERLAY_PARENT_ADD_MINUTES;
                            view.daily_add_minutes_ = 30;
                        } else if (scene == 18) {
                            status.eye_care_enabled = true;
                            status.eye_care_rest_remaining_seconds = 300;
                            status.eye_care_break_id = 123;
                            std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "resting");
                            view.promoted_parent_action_ = PTC_OVERLAY_PARENT_SKIP_EYE_CARE;
                            view.parent_action_ = PTC_OVERLAY_PARENT_SKIP_EYE_CARE;
                        } else {
                            status.unrestricted_today = 1;
                            view.promoted_parent_action_ = -1;
                            view.parent_action_ = -1;
                        }
                    }
                    if (scene == 20 || scene == 21) {
                        view.parent_view_ = ParentView::Pin;
                        view.pin_length_ = 8;
                        if (scene == 21) std::snprintf(view.pin_message_, sizeof(view.pin_message_), "%s", ptc_ui_text(PTC_UI_T_PIN_INVALID));
                    }
                    if (scene == 22) {
                        view.parent_view_ = ParentView::Confirm;
                        view.parent_action_ = PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP;
                        status.bedtime_active = status.bedtime_skipped = true;
                        status.bedtime_window_instance_id = 123;
                        status.bedtime_skipped_window_available = true;
                        status.bedtime_skipped_window_instance_id = 123;
                        view.parent_bedtime_window_id_ = 123;
                    }
                    if (scene == 23 || scene == 24) {
                        view.parent_view_ = ParentView::Result;
                        view.parent_action_succeeded_ = scene == 23;
                        view.last_request_kind_ = OverlayRequestKind::SkipEyeCare;
                        bridge.summary.valid = true;
                        bridge.summary.error_code = scene == 24 ? 500 : 0;
                    }
                    if (scene == 25 || scene == 26 || scene == 33) {
                        view.preview_ready_ = true;
                        view.preview_changed_ = scene == 33;
                        view.preview_summary_ = status;
                        view.preview_summary_.grant_minutes = 30;
                        view.preview_summary_.remaining_after_available = true;
                        view.preview_summary_.remaining_after_minutes = scene == 25 ? 0 : 55;
                        view.preview_summary_.preview_capped = scene == 26;
                        view.preview_summary_.effective_add_minutes = 5;
                    }
                    if (scene == 27 || scene == 28) {
                        view.success_visible_ = true;
                        view.result_pending_ = scene == 27;
                        view.result_failed_ = scene == 28;
                        view.redemption_before_ = status;
                        view.preview_summary_ = status;
                        view.preview_summary_.grant_minutes = 30;
                        view.preview_summary_.remaining_after_available = true;
                        view.preview_summary_.remaining_after_minutes = 55;
                    }
                    if (scene == 29) { status.bedtime_active = true; status.bedtime_skipped = false; }
                    if (scene >= 30 && scene <= 32) {
                        view.keypad_active_ = true;
                        input.length = 8;
                        std::snprintf(input.symbols, sizeof(input.symbols), "12345678");
                        if (scene == 31) status.unrestricted_today = 1;
                        if (scene == 32) bridge.waiting = true;
                    }
                    if (scene == 34) { status.remaining_minutes = 1440; status.played_minutes = 1440; }
                    if (scene == 36) status.dock_restriction_active = true;
                    if (scene == 37) {
                        status.dock_restriction_active = true;
                        view.keypad_active_ = true;
                        input.length = 4;
                        std::snprintf(input.symbols, sizeof(input.symbols), "1234");
                    }
                }
                // First measure the production layout, then render the requested scroll position.
                if (scene >= 38) {
                    status.eye_care_enabled = scene != 44;
                    status.eye_care_used_minutes = 15;
                    std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "%s",
                        scene == 39 ? "paused" : scene == 42 ? "unknown" : scene == 44 ? "off" : "playing");
                    if (scene == 40) view.last_refresh_tick_ -= 45000000000ULL;
                    if (scene == 41) status.eye_care_used_minutes = 40;
                    if (scene == 43) view.status_expanded_ = true;
                    if (scene == 45) {
                        status.bedtime_active = true;
                        std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "paused");
                    }
                    if (scene == 46) { view.error_ = true; view.last_request_kind_ = OverlayRequestKind::Status; }
                    if (scene == 47) --status.day_index;
                    if (scene == 48) status.eye_care_available = false;
                    if (scene == 49) {
                        std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "resting");
                        status.eye_care_break_id = 123;
                        status.eye_care_rest_remaining_seconds = 0;
                    }
                    if (scene == 50) { status.unrestricted_today = 1; status.eye_care_unlimited_capped = true; }
                    if (scene == 51) status.remaining_available = false;
                    const auto eye = view.child_eye_care_status(status);
                    if (scene == 38) require(std::strstr(eye.compact, "25") != nullptr,
                        "ordinary child overview must project eye play countdown");
                    if (scene == 40 || scene == 46) require(std::strstr(eye.compact, "25") != nullptr,
                        "stale and failed refresh keep the last observed play countdown");
                    if (scene == 41) require(eye.warning && eye.rest_seconds == -1,
                        "boundary eye snapshot must wait for confirmation");
                    if (scene >= 47 && scene <= 49) require(eye.warning && eye.rest_seconds == -1 &&
                        std::strcmp(eye.compact, ptc_ui_text(PTC_UI_T_POLICY_BOUNDARY)) == 0,
                        "failed, cross-day, partial or expired eye status requires confirmation");
                }
                if (scene >= 52 && scene <= 55) {
                    view.parent_view_ = scene == 52 ? ParentView::Result : scene == 55 ? ParentView::Pin : ParentView::Actions;
                    view.parent_action_ = PTC_OVERLAY_PARENT_ADD_MINUTES;
                    if (scene == 53) view.last_refresh_tick_ -= 45000000000ULL;
                    bridge.waiting = scene == 52 || scene == 54;
                    if (scene == 55) std::snprintf(view.pin_message_, sizeof(view.pin_message_), "%s",
                        ptc_ui_text(PTC_UI_T_TOO_MANY_PIN_ERRORS_PLEASE_WAIT_FOR));
                }
                if (scene >= 56 && scene <= 59) {
                    status.usage_present = true;
                    status.usage_ns = 4191000000000ULL;
                    status.usage_captured_at = 1000;
                    status.daily_rule_available = true;
                    status.daily_rule_minutes = 60;
                    status.remaining_minutes = 0;
                    status.played_minutes = scene == 56 || scene == 58 ? 69 : -1;
                    status.played_minutes_available = scene == 56 || scene == 58;
                    status.remaining_available = scene == 56 || scene == 58;
                    if (scene == 58 || scene == 59) {
                        view.status_expanded_ = true;
                        // Console usage lives in the collapsed diagnostics group;
                        // these scenes exist to verify it once expanded.
                        view.details_tech_expanded_ = true;
                        status.bedtime_active = true;
                        status.usage_captured_at = scene == 58 ? 1791983569 : 0;
                    }
                }
                const bool pin_clock_unavailable = std::strcmp(scenes[scene], "overlay-parent-pin-clock-unavailable") == 0;
                if (pin_clock_unavailable) {
                    view.parent_view_ = ParentView::Pin;
                    view.pin_length_ = 0;
                    std::snprintf(view.pin_message_, sizeof(view.pin_message_), "%s", ptc_ui_text(PTC_UI_T_PIN_CLOCK_UNAVAILABLE));
                }
                // Static sample of the home page an automatic restriction reminder opens.
                // Rendering this scene does not exercise hidden wake or its ACK.
                if (std::strcmp(scenes[scene], "overlay-auto-detail-eye") == 0) {
                    status.bedtime_active = status.bedtime_enabled = status.bedtime_next_available = false;
                    status.dock_restriction_active = status.undocked_limit_enabled = false;
                    status.restricted_now = 1;
                    status.eye_care_enabled = true;
                    status.eye_care_break_id = 123;
                    status.eye_care_rest_remaining_seconds = 300;
                    std::snprintf(status.eye_care_phase, sizeof(status.eye_care_phase), "resting");
                }
                const bool school_scene = std::strcmp(scenes[scene], "overlay-school") == 0;
                if (school_scene) {
                    status.school.available = status.school.enabled = true;
                    status.local_clock_available = true;
                    status.local_second_of_day = 8 * 3600 + 16 * 60;
                    status.school.current = {true, static_cast<uint16_t>(status.day_index),
                        480, 720, 1, PTC_BEDTIME_SOURCE_WEEKLY};
                }
                if (scene == 56) status.daily_restriction_active = true;
                if (status.school.current.active || status.bedtime_active || status.dock_restriction_active ||
                    !std::strcmp(status.eye_care_phase, "resting") || status.daily_restriction_active)
                    status.restricted_now = 1;
                renderer.text_runs.clear();
                view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                    PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
                if (scene == 56 || scene == 57) {
                    std::string drawn;
                    for (const auto &run : renderer.text_runs) drawn += run.text + " ";
                    require(drawn.find("60") != std::string::npos,
                        "merged dashboard must keep the business quota even when consumption exceeds it or is unknown");
                    char usage_text[128];
                    if (scene == 56)
                        std::snprintf(usage_text, sizeof(usage_text), ptc_ui_text(PTC_UI_T_CONSOLE_USAGE_D_MIN), 69);
                    else
                        std::snprintf(usage_text, sizeof(usage_text), "%s %s",
                            ptc_ui_text(PTC_UI_T_CONSOLE_USAGE), ptc_ui_text(PTC_UI_T_POLICY_PENDING));
                    // English places the counter inside "Played %d min today";
                    // it does not contain the standalone label "Played today".
                    require(drawn.find(usage_text) != std::string::npos,
                        "merged dashboard must keep the localized usage caption present");
                    if (scene == 56) {
                        require(drawn.find("69") != std::string::npos,
                            "available console consumption must display played counter");
                    } else {
                        require(drawn.find(ptc_ui_text(PTC_UI_T_POLICY_PENDING)) != std::string::npos,
                            "expired console consumption must require refresh confirmation");
                        require(drawn.find("69") == std::string::npos,
                            "merged dashboard must not retain an unavailable console counter");
                    }
                }
                if (scene == 58 || scene == 59) {
                    std::string drawn;
                    for (const auto &run : renderer.text_runs) drawn += run.text + " ";
                    char usage_text[128];
                    if (scene == 58)
                        std::snprintf(usage_text, sizeof(usage_text), ptc_ui_text(PTC_UI_T_CONSOLE_USAGE_D_MIN), 69);
                    else
                        std::snprintf(usage_text, sizeof(usage_text), "%s: %s",
                            ptc_ui_text(PTC_UI_T_CONSOLE_USAGE), ptc_ui_text(PTC_UI_T_UNAVAILABLE));
                    require(drawn.find(usage_text) != std::string::npos,
                        "restricted status details must expose the localized direct console counter");
                    require((drawn.find("69") != std::string::npos) == (scene == 58),
                        "unknown details must not show a fabricated counter");
                    require((drawn.find("2026-10-14 13:12:49 UTC") != std::string::npos) == (scene == 58),
                        "details must show the original captured timestamp, not the refresh timestamp");
                }
                if (pin_clock_unavailable) {
                    std::string drawn, expected;
                    for (const auto &run : renderer.text_runs)
                        for (char c : run.text) if (c != ' ' && c != '\n') drawn += c;
                    for (char c : std::string(ptc_ui_text(PTC_UI_T_PIN_CLOCK_UNAVAILABLE)))
                        if (c != ' ' && c != '\n') expected += c;
                    require(drawn.find(expected) != std::string::npos,
                        "all localized clock-unavailable text must remain visible on the PIN page");
                }
                if (view.parent_view_ == ParentView::Result) {
                    const auto label = bridge.waiting ? PTC_UI_T_PROCESSING_REQUEST : view.parent_action_succeeded_ ?
                        PTC_UI_T_OPERATION_COMPLETED : PTC_UI_T_OPERATION_INCOMPLETE;
                    const auto color = bridge.waiting ? DARK_OVERLAY_PALETTE.warning : view.parent_action_succeeded_ ?
                        DARK_OVERLAY_PALETTE.success : DARK_OVERLAY_PALETTE.danger;
                    for (const auto &line : overlay_wrap(&renderer, ptc_ui_text(label), 44, 380)) {
                        bool found = false;
                        for (const auto &run : renderer.text_runs)
                            if (run.text == line && run.size == 44 && view.same_color(run.color, color)) found = true;
                        require(found, "parent pending/success/failure must use distinct visible result colors");
                    }
                }
                if (view.page_identity() == 0 || view.page_identity() == 4) {
                    const auto policies = view.child_policy_status(view.displayed_summary_);
                    const auto eye = view.child_eye_care_status(view.displayed_summary_);
                    const bool details_page = view.page_identity() == 4;
                    const bool expected_visible[3] = {
                        details_page || view.displayed_summary_.eye_care_enabled || eye.warning,
                        details_page || (policies.bedtime.state != PTC_POLICY_OFF &&
                            policies.bedtime.state != PTC_POLICY_NONE_TODAY),
                        details_page || (policies.dock.state != PTC_POLICY_OFF &&
                            policies.dock.state != PTC_POLICY_NONE_TODAY),
                    };
                    const PtcUiTextId labels[3] = {
                        PTC_UI_T_OVERLAY_EYE_LABEL,
                        PTC_UI_T_POLICY_BED_LABEL,
                        details_page || policies.mode == PTC_UI_T_STATUS_TO_CONFIRM ?
                            PTC_UI_T_POLICY_DOCK_LABEL : policies.mode,
                    };
                    for (int ri = 0; ri < 3; ++ri) {
                        if (!expected_visible[ri]) continue;
                        const auto label = labels[ri];
                        // Details keep 32px rule titles (plus 22px 4-guard overview pills);
                        // the overview chain uses 28px (26px when idle).
                        const auto title_lines = overlay_wrap(&renderer, ptc_ui_text(label), details_page ? 32 : 28, 380);
                        bool found = true;
                        for (const auto &title_line : title_lines) {
                            bool line_found = false;
                            for (const auto &run : renderer.text_runs) {
                                if (run.text == title_line) {
                                    if (details_page && run.size == PTC_OVERLAY_FONT_CAPTION) continue;
                                    line_found = true;
                                    require(details_page ? run.size == 32 : (run.size == 28 || run.size == 26),
                                        "production child rule titles must use their page type scale");
                                }
                            }
                            found = found && line_found;
                        }
                        if (view.page_identity() == 0 && !found) {
                            std::fprintf(stderr, "Missing rule title: %s%s (%s)\n", folders[language], scenes[scene], ptc_ui_text(label));
                            require(false, "production rule title must remain visible");
                        }
                    }
                }
                require(view.page_layout_.viewport.h >= 0, "page header must leave a usable viewport");
                if (view.parent_view_ == ParentView::Child && !view.status_expanded_ && view.page_layout_.scroll_max) {
                    std::fprintf(stderr, "Child overflow: %s%s (%dpx)\n", folders[language], scenes[scene], view.page_layout_.scroll_max);
                    std::fprintf(stderr, "Viewport: y=%d height=%d; content bottom=%d\n",
                        view.page_layout_.viewport.y, view.page_layout_.viewport.h, view.flow_y_);
                    for (const auto &run : renderer.text_runs)
                        std::fprintf(stderr, "Text y=%d size=%.0f: %s\n", run.y, run.size, run.text.c_str());
                    ++child_overflows;
                }
                if (view.parent_view_ == ParentView::Pin && scene == 20) {
                    require(view.page_layout_.scroll_max == 0,
                        "parent pin entry must fit on one screen without scrolling");
                    require(view.page_layout_.pin_keys[10].y == view.page_layout_.backspace.y,
                        "toggle button and backspace button must share the same row");
                }
                if (scene == 37) {
                    require(view.page_identity() == 22 && view.page_layout_.primary.w == 0 &&
                        view.page_layout_.parent.w > 0 && view.page_layout_.secondary.w == 0,
                        "active restriction must replace an open keypad with a fixed parent recovery entry");
                }
                for (const auto rect : {view.page_layout_.primary, view.page_layout_.secondary,
                     view.page_layout_.parent, view.page_layout_.buffer, view.page_layout_.redeem,
                     view.page_layout_.refresh}) {
                    if (rect.w == 0) continue;
                    require(rect.x >= 16 && rect.x + rect.w <= 432 && rect.y >= PTC_OVERLAY_CONTENT_Y &&
                        rect.y + rect.h <= PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_BOTTOM,
                        "fixed controls must remain inside the sidebar and above the host footer");
                }
                const auto region_has_ink = [&](int y0, int y1) {
                    for (int py = y0; py < y1; ++py)
                        for (int px = PTC_OVERLAY_CONTENT_X;
                             px < PTC_OVERLAY_CONTENT_X + PTC_OVERLAY_CONTENT_W; ++px) {
                            const size_t i = static_cast<size_t>((py * renderer.width + px) * 3);
                            if (renderer.pixels[i] != 17 || renderer.pixels[i + 1] != 17 ||
                                renderer.pixels[i + 2] != 17) return true;
                        }
                    return false;
                };
                require(region_has_ink(PTC_OVERLAY_CONTENT_Y,
                    PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_HEADER_H + 2),
                    "page header must be pixel-visible (no stale scissor)");
                const bool child_root_page = view.parent_view_ == ParentView::Child &&
                    !view.access_recovery_visible() && !view.success_visible_ &&
                    !view.preview_ready_ && !view.status_expanded_ &&
                    (!view.is_keypad_mode() || view.child_is_restricted());
                if (!child_root_page) {
                    // A result can cover an expanded details page without clearing its state.
                    // Only the visible page owns the viewport and fixed action rail.
                    const bool full_vp_page = view.access_recovery_visible() ?
                        view.parent_view_ == ParentView::Actions :
                        !view.success_visible_ && !view.preview_ready_ && view.status_expanded_;
                    const int expected_vp_bottom = full_vp_page ?
                        PTC_OVERLAY_FULL_VIEWPORT_BOTTOM : PTC_OVERLAY_VIEWPORT_BOTTOM;
                    require(view.page_layout_.viewport.y == PTC_OVERLAY_CONTENT_Y +
                        PTC_OVERLAY_HEADER_H + 8, "top path header must leave the shared viewport start");
                    require(view.page_layout_.viewport.h == expected_vp_bottom -
                        (PTC_OVERLAY_HEADER_H + 8), "top path header must leave the expected viewport height");
                    const char *current = nullptr;
                    if (view.access_recovery_visible()) {
                        if (view.parent_view_ == ParentView::Pin) current = ptc_ui_text(PTC_UI_T_NAV_VERIFY);
                        else if (view.parent_view_ == ParentView::Actions) current = ptc_ui_text(PTC_UI_T_PARENT_ZONE);
                        else if (view.parent_view_ == ParentView::Confirm) current = ptc_ui_text(PTC_UI_T_NAV_CONFIRM);
                        else current = ptc_ui_text(PTC_UI_T_NAV_RESULT);
                    } else if (view.success_visible_) current = ptc_ui_text(PTC_UI_T_NAV_RESULT);
                    else if (view.preview_ready_) current = ptc_ui_text(PTC_UI_T_NAV_CONFIRM);
                    else if (view.status_expanded_) current = ptc_ui_text(PTC_UI_T_NAV_STATUS_DETAILS);
                    else if (view.is_keypad_mode()) current = ptc_ui_text(PTC_UI_T_NAV_EXTRA_TIME_CODE);
                    require(current != nullptr, "non-child pages must define a path current node");
                    bool current_found = false, title_found = false;
                    for (const auto &run : renderer.text_runs) {
                        if (run.size == 22 && run.y <= 50 && run.text == current) {
                            current_found = true;
                            require(run.x >= PTC_OVERLAY_CONTENT_X + PTC_OVERLAY_PATH_X &&
                                run.x + static_cast<int>(measure_localized(&renderer,
                                    run.text.c_str(), 22).first) <=
                                    PTC_OVERLAY_CONTENT_X + PTC_OVERLAY_CONTENT_W,
                                "path current node must stay inside the sidebar");
                        }
                        if (run.size == PTC_OVERLAY_FONT_TITLE && run.y < 60) title_found = true;
                    }
                    require(current_found, "top path bar must draw the current node");
                    require(!title_found, "top path bar must not draw a 34px page title");
                    if (full_vp_page) {
                        require(view.page_layout_.primary.w == 0 && view.page_layout_.secondary.w == 0,
                            "full-viewport pages delegate B/A key hints to the Tesla host footer");
                    } else if (view.is_keypad_mode()) {
                        require(view.page_layout_.secondary.w == 0,
                            "keypad delegates B Cancel to the Tesla host footer");
                        require(view.page_layout_.parent.y == PTC_OVERLAY_CONTENT_Y +
                            PTC_OVERLAY_RAIL_Y && view.page_layout_.parent.h == PTC_OVERLAY_RAIL_H &&
                            view.page_layout_.primary.y == PTC_OVERLAY_CONTENT_Y +
                            PTC_OVERLAY_RAIL_Y && view.page_layout_.primary.h == PTC_OVERLAY_RAIL_H &&
                            view.page_layout_.parent.x + view.page_layout_.parent.w < view.page_layout_.primary.x,
                            "keypad parent and submit share the unified footer rail");
                        require(region_has_ink(PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_Y,
                            PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_BOTTOM),
                            "keypad rail must be pixel-visible");
                    } else {
                        if (view.parent_view_ == ParentView::Pin) {
                            require(view.page_layout_.secondary.w == 0 &&
                                view.page_layout_.primary.w == PTC_OVERLAY_CONTENT_W,
                                "parent PIN delegates B Back to the Tesla host footer and gives Verify full rail width");
                        }
                        if (view.page_layout_.primary.w > 0)
                            require(view.page_layout_.primary.y == PTC_OVERLAY_CONTENT_Y +
                                PTC_OVERLAY_RAIL_Y && view.page_layout_.primary.h == PTC_OVERLAY_RAIL_H,
                                "primary action uses the shared footer rail");
                        if (view.page_layout_.secondary.w > 0)
                            require(view.page_layout_.secondary.y == PTC_OVERLAY_CONTENT_Y +
                                PTC_OVERLAY_RAIL_Y && view.page_layout_.secondary.h == PTC_OVERLAY_RAIL_H,
                                "secondary action uses the shared footer rail");
                        if (view.page_layout_.primary.w > 0 || view.page_layout_.secondary.w > 0)
                            require(region_has_ink(PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_Y,
                                PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_BOTTOM),
                                "fixed footer must be pixel-visible");
                    }
                } else {
                    bool brand_found = false;
                    for (const auto &run : renderer.text_runs)
                        if (run.size == 22 && run.y <= 60 &&
                            run.text.find(ptc_ui_text(PTC_UI_T_NAV_HOME)) != std::string::npos)
                            brand_found = true;
                    require(brand_found, "child root brand must carry the path root");
                    if (view.page_layout_.buffer.w > 0)
                        require(view.page_layout_.buffer.y == PTC_OVERLAY_CONTENT_Y +
                            PTC_OVERLAY_RAIL_Y && view.page_layout_.buffer.h == PTC_OVERLAY_RAIL_H,
                            "child buffer uses the shared footer rail");
                    if (view.page_layout_.redeem.w > 0)
                        require(view.page_layout_.redeem.y == PTC_OVERLAY_CONTENT_Y +
                            PTC_OVERLAY_RAIL_Y && view.page_layout_.redeem.h == PTC_OVERLAY_RAIL_H,
                            "child redeem uses the shared footer rail");
                    if (view.page_layout_.buffer.w > 0 || view.page_layout_.redeem.w > 0)
                        require(region_has_ink(PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_Y,
                            PTC_OVERLAY_CONTENT_Y + PTC_OVERLAY_RAIL_BOTTOM),
                            "child footer must be pixel-visible");
                }
                if (view.parent_view_ == ParentView::Actions) {
                    int vis_actions[PTC_OVERLAY_PARENT_ACTION_COUNT];
                    const int vis_count = view.parent_visible_actions(vis_actions);
                    int previous_bottom = view.page_layout_.viewport.y;
                    for (int i = 0; i < vis_count; ++i) {
                        const int index = vis_actions[i];
                        const auto rect = view.page_layout_.actions[index];
                        require(view.parent_action_reason(static_cast<PtcOverlayParentAction>(index)) == nullptr,
                            "single contextual parent page must never render unavailable actions");
                        require(rect.h >= PTC_OVERLAY_PARENT_CARD_MIN_H && rect.y >= previous_bottom,
                            "measured action cards must not overlap");
                        const int offset = ptc_overlay_scroll_to_parent_action(&view.page_layout_, index, 0);
                        require(rect.y - offset >= view.page_layout_.viewport.y &&
                            rect.y + rect.h - offset <= view.page_layout_.viewport.y + view.page_layout_.viewport.h,
                            "every visible parent action must be fully reachable by focus scrolling");
                        previous_bottom = rect.y + rect.h;
                    }
                    if (scene == 17 || scene == 18 || scene == 19) {
                        require(view.page_layout_.scroll_max == 0,
                            "contextual parent scenes must fit on one screen without scrolling");
                    }
                    if (scene == 18) {
                        PreviewView both = view;
                        both.displayed_summary_.bedtime_skipped_window_available = true;
                        both.displayed_summary_.bedtime_skipped_window_instance_id = 123;
                        both.displayed_summary_.school.available = both.displayed_summary_.school.enabled = true;
                        both.displayed_summary_.school.skipped = {true, static_cast<uint16_t>(both.displayed_summary_.day_index),
                            480, 720, (UINT64_C(1) << 38) | (static_cast<uint64_t>(both.displayed_summary_.day_index) << 22) |
                            (480ULL << 11) | 720ULL, PTC_BEDTIME_SOURCE_WEEKLY};
                        require(both.parent_action_reason(PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP) == nullptr &&
                            both.parent_action_reason(PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP) == nullptr &&
                            both.parent_action_label_id(PTC_OVERLAY_PARENT_CLEAR_BEDTIME_SKIP) !=
                            both.parent_action_label_id(PTC_OVERLAY_PARENT_CLEAR_SCHOOL_SKIP),
                            "bedtime and school skip undo actions stay independent and distinct");
                    }
                    if (view.parent_action_ >= 0 && view.page_layout_.actions[view.parent_action_].h > 0) {
                        view.page_scroll_ = view.page_scroll_target_ = static_cast<float>(ptc_overlay_scroll_to_parent_action(
                            &view.page_layout_, view.parent_action_, 0));
                    }
                }
                if (scene == 25 || scene == 26 || scene == 33 || scene == 35 || scene == 36)
                    view.page_scroll_ = view.page_scroll_target_ = static_cast<float>(view.page_layout_.scroll_max);
                std::fill(renderer.pixels.begin(), renderer.pixels.end(), 17);
                view.draw_overlay(&renderer, PTC_OVERLAY_CONTENT_X, PTC_OVERLAY_CONTENT_Y,
                    PTC_OVERLAY_CONTENT_W, PTC_OVERLAY_CONTENT_H);
                renderer.drawRect(0, 648, 448, 72, {0, 0, 0, 13});
                renderer.drawRect(15, 647, 448 - 30, 1, {14, 14, 15, 15});
                // Documentation samples must not dirty the source tree whenever
                // the build clock advances. The installed Overlay keeps live time.
                const auto footer_geom = draw_overlay_footer_hints(&renderer,
                    view.current_footer_spec(), school_scene ? "08:16" : "12:34", {14, 14, 15, 15});
                require(footer_geom.left_x == PTC_OVERLAY_CONTENT_X &&
                    footer_geom.left_x + footer_geom.left_w < 150,
                    "rendered footer B hint must stay inside libtesla's x<150 touch-back zone");
                require(footer_geom.action_x >= PTC_OVERLAY_FOOTER_SAFE_X &&
                    footer_geom.action_x + footer_geom.action_w <= footer_geom.clock_x - 8,
                    "rendered footer action hint must clear x<150 and the clock");
                if (!no_write) renderer.save((dir / (std::string(scenes[scene]) + ".ppm")).string());
            }
            require(child_overflows == 0, "ordinary child pages must fit on one screen in all three languages");
            return 0;
        };

#if defined(_WIN32)
        for (int language = 0; language < 3; ++language) {
            run_language_pass(language);
        }
#else
        pid_t pids[3] = {0, 0, 0};
        const int workers = ptc_preview_workers();
        bool failed = false;
        for (int language = 0; language < 3; ++language) {
            const int slot = language % workers;
            if (pids[slot] > 0) {
                int status = 0;
                if (waitpid(pids[slot], &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) failed = true;
                pids[slot] = 0;
            }
            pid_t pid = fork();
            if (pid < 0) {
                run_language_pass(language);
            } else if (pid == 0) {
                try {
                    int res = run_language_pass(language);
                    _exit(res == 0 ? 0 : 1);
                } catch (const std::exception &e) {
                    std::fprintf(stderr, "FAIL: %s\n", e.what());
                    _exit(1);
                }
            } else {
                pids[slot] = pid;
            }
        }
        for (int language = 0; language < 3; ++language) {
            if (pids[language] > 0) {
                int status = 0;
                if (waitpid(pids[language], &status, 0) > 0) {
                    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                        failed = true;
                    }
                } else {
                    failed = true;
                }
            }
        }
        if (failed) return 1;
#endif
        std::puts(no_write ?
            "PASS: all production Overlay scenes checked in memory (3 languages, no disk writes)" :
            "PASS: selected production Overlay scenes rendered and checked");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what()); return 1;
    }
}
