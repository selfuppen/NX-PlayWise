/* Deterministic host screenshots of the real renderer, not a reimplemented UI. */
#define _POSIX_C_SOURCE 200809L
#ifdef _WIN32
#include <direct.h>
#define ptc_mkdir(dir) _mkdir(dir)
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#define ptc_mkdir(dir) mkdir(dir, 0777)
#endif
#include "../../companion/nro/ui_render_internal.h"
#include "../../common/protocol/error_code.h"
#include "../../common/update/update.h"
#include "selection.h"

uint32_t preview_pixels[1280 * 720];
static bool preview_all_styles;
static bool preview_no_write;

static struct {
    bool enabled;
    int count;
    UiRect bounds[256];
    char text[256][256];
} action_trace;

static struct {
    bool enabled, started;
    int labels, failed;
} dock_editor_trace;

static struct {
    bool enabled;
    int title_count, summary_count;
    UiRect title, summary;
} child_heading_trace;

static struct {
    bool enabled;
    const char *status;
    int title_count, status_count;
    UiRect title, badge;
} support_tab_trace;

static struct {
    bool enabled;
    int label_count, freshness_count, failed;
    PtcUiRect bar, badge;
    char freshness[48];
} update_header_trace;

static struct {
    bool enabled;
    PtcUiOverlay overlay;
    int failed, hints;
    char guide[512];
} bedtime_trace;

static struct {
    bool enabled;
    const char *hint_text;
    int reference_count, hint_count;
    UiRect reference, hint;
} setup_reference_trace;

static struct {
    bool enabled, started;
    const char *title;
    int body_lines, failed;
} rules_cards_trace;

void ptc_ui_preview_record_text(int x, int baseline, const char *text, int size)
{
    if (!text) return;
    UiRect bounds = {x, baseline - size, measure_text(text, size), size};
    if (action_trace.enabled && action_trace.count < 256) {
        int i = action_trace.count++;
        action_trace.bounds[i] = bounds;
        snprintf(action_trace.text[i], sizeof(action_trace.text[i]), "%s", text);
    }
    if (setup_reference_trace.enabled) {
        if (strcmp(text, ptc_ui_text(PTC_UI_T_SETUP_REFERENCE)) == 0) {
            setup_reference_trace.reference = bounds;
            ++setup_reference_trace.reference_count;
        } else if (strcmp(text, setup_reference_trace.hint_text) == 0) {
            setup_reference_trace.hint = bounds;
            ++setup_reference_trace.hint_count;
        }
    }
    if (rules_cards_trace.enabled) {
        if (!rules_cards_trace.started) {
            if (rules_cards_trace.title && strcmp(text, rules_cards_trace.title) == 0)
                rules_cards_trace.started = true;
        } else if (size == 13) {
            PtcUiRect dlg = ptc_ui_dialog_rect(1000, 560);
            const int card_w = (dlg.w - 68 - 18) / 2, card_h = 166;
            for (int i = 0; i < 4; ++i) {
                int cx = dlg.x + 34 + (i % 2) * (card_w + 18);
                int cy = dlg.y + 100 + (i / 2) * (card_h + 16);
                if (x >= cx && x < cx + card_w && baseline >= cy && baseline <= cy + card_h + 12) {
                    ++rules_cards_trace.body_lines;
                    /* Body lines must stay strictly below the 44px tinted header divider and inside card bottom. */
                    if (bounds.y < cy + 44 + 8 || baseline > cy + card_h - 4 ||
                        bounds.x + bounds.width > cx + card_w - 10) {
                        ++rules_cards_trace.failed;
                    }
                    break;
                }
            }
        }
    }
    if (update_header_trace.enabled) {
        PtcUiRect badge = update_header_trace.badge, bar = update_header_trace.bar;
        bool overlaps = bounds.x < badge.x + badge.w && bounds.x + bounds.width > badge.x &&
            bounds.y < badge.y + badge.h && baseline > badge.y;
        if (strcmp(text, ptc_ui_text(PTC_UI_T_UPDATE_BADGE)) == 0) {
            ++update_header_trace.label_count;
            if (bounds.x < badge.x + 24 || bounds.x + bounds.width > badge.x + badge.w - 8 ||
                bounds.y < badge.y || baseline > badge.y + badge.h) ++update_header_trace.failed;
        } else if (overlaps) ++update_header_trace.failed;
        if (strcmp(text, update_header_trace.freshness) == 0) {
            ++update_header_trace.freshness_count;
            if (bounds.x < bar.x || bounds.x + bounds.width > bar.x + bar.w - 14 ||
                baseline > badge.y - 4) ++update_header_trace.failed;
        }
    }
    if (bedtime_trace.enabled) {
        PtcUiRect dialog = ptc_ui_dialog_rect(960, 560);
        PtcUiRect mode = ptc_ui_bedtime_overlay_field_rect(bedtime_trace.overlay, 0);
        if (size == 18 && x == dialog.x + 34 && baseline >= dialog.y + 70 && baseline <= dialog.y + 125) {
            size_t used = strlen(bedtime_trace.guide);
            snprintf(bedtime_trace.guide + used, sizeof(bedtime_trace.guide) - used,
                "%s%s", used ? " " : "", text);
            if (baseline + 8 > mode.y || x < dialog.x + 34 ||
                x + bounds.width > dialog.x + dialog.w - 34) ++bedtime_trace.failed;
        }
        if (strcmp(text, ptc_ui_text(PTC_UI_T_A_FINE_ADJUSTMENT)) == 0 ||
            strcmp(text, ptc_ui_text(PTC_UI_T_NOT_EDITABLE)) == 0) {
            ++bedtime_trace.hints;
            bool inside = false;
            for (int field = 1; field < 3; ++field) {
                PtcUiRect row = ptc_ui_bedtime_overlay_field_rect(bedtime_trace.overlay, field);
                inside |= bounds.x >= row.x + 18 && bounds.x + bounds.width <= row.x + row.w - 18 &&
                    bounds.y >= row.y && baseline <= row.y + row.h &&
                    bounds.x >= row.x + 18 + measure_text("23:59", 22) + 12;
            }
            if (!inside) ++bedtime_trace.failed;
        }
    }
    if (dock_editor_trace.enabled) {
        PtcUiRect area = ptc_ui_minute_editor_summary_rect();
        if (strcmp(text, ptc_ui_text(PTC_UI_T_DOCK_CURRENT_POLICY)) == 0) dock_editor_trace.started = true;
        if (dock_editor_trace.started && x >= area.x && bounds.y >= area.y && bounds.y < area.y + area.h) {
            if (bounds.x + bounds.width > area.x + area.w || baseline > area.y + area.h)
                ++dock_editor_trace.failed;
            const PtcUiTextId labels[] = {PTC_UI_T_DOCK_CURRENT_POLICY, PTC_UI_T_DOCK_USED_SHORT,
                PTC_UI_T_DOCK_AFTER_LEFT_SHORT, PTC_UI_T_DOCK_AFTER_STATUS};
            for (int i = 0; i < 4; ++i)
                if (strcmp(text, ptc_ui_text(labels[i])) == 0) ++dock_editor_trace.labels;
        }
    }
    if (support_tab_trace.enabled && bounds.y >= 100 && baseline <= 164) {
        if (strcmp(text, ptc_ui_text(PTC_UI_T_SUPPORT_RECOVERY)) == 0) {
            support_tab_trace.title = bounds;
            ++support_tab_trace.title_count;
        } else if (support_tab_trace.status && strcmp(text, support_tab_trace.status) == 0) {
            support_tab_trace.badge = bounds;
            ++support_tab_trace.status_count;
        }
    }
    if (!child_heading_trace.enabled) return;
    if (strcmp(text, ptc_ui_text(PTC_UI_T_7_DAY_PLAN_BEDTIME_FORECAST)) == 0) {
        child_heading_trace.title = bounds;
        ++child_heading_trace.title_count;
    } else if (strcmp(text, ptc_ui_text(PTC_UI_T_REST_AS_PLANNED)) == 0) {
        child_heading_trace.summary = bounds;
        ++child_heading_trace.summary_count;
    }
}

static int check_setup_reference(const PtcUiModel *baseline)
{
    int failed = 0;
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
            for (int dark = 0; dark < 2; ++dark) {
                PtcUiThemeView theme = ptc_ui_theme_make_styled_view(
                    dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT, (PtcUiThemeStyle)style,
                    PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                for (int state = 0; state < 3; ++state) {
                    PtcUiModel model = *baseline;
                    model.view = PTC_UI_SETUP;
                    model.setup_step = PTC_UI_SETUP_PREPARE;
                    model.environment_available = state != 2;
                    model.environment_atmosphere = true;
                    snprintf(model.environment_hos, sizeof(model.environment_hos), "%s", state ? "23.0.1" : "22.5.0");
                    snprintf(model.environment_model, sizeof(model.environment_model), "mariko-oled");
                    snprintf(model.environment_atmosphere_version, sizeof(model.environment_atmosphere_version), "%s",
                        state ? "1.12.1" : "1.11.2");
                    memset(&setup_reference_trace, 0, sizeof(setup_reference_trace));
                    setup_reference_trace.enabled = true;
                    setup_reference_trace.hint_text = ptc_ui_text(state ?
                        PTC_UI_T_SETUP_REFERENCE_UNKNOWN : PTC_UI_T_SETUP_REFERENCE_MATCH);
                    ptc_ui_graphics_draw(&model, &theme);
                    setup_reference_trace.enabled = false;
                    UiRect reference = setup_reference_trace.reference, hint = setup_reference_trace.hint;
                    bool separated = reference.y == hint.y ? reference.x + reference.width + 24 <= hint.x :
                        reference.y + reference.height + 6 <= hint.y;
                    bool fits = setup_reference_trace.reference_count == 1 && setup_reference_trace.hint_count == 1 &&
                        reference.x >= 774 && reference.x + reference.width <= 1206 &&
                        hint.x >= 774 && hint.x + hint.width <= 1206 &&
                        reference.y >= 464 && hint.y >= 464 &&
                        reference.y + reference.height <= 552 && hint.y + hint.height <= 552 && separated;
                    if (!fits) {
                        fprintf(stderr, "FAIL: setup reference lang=%d style=%d dark=%d state=%d reference=%d [%d,%d,%d,%d] hint=%d [%d,%d,%d,%d]\n",
                            lang, style, dark, state, setup_reference_trace.reference_count,
                            reference.x, reference.y, reference.width, reference.height, setup_reference_trace.hint_count,
                            hint.x, hint.y, hint.width, hint.height);
                        ++failed;
                    }
                }
            }
        }
    }
    fprintf(stderr, "%s: setup complete reference and separated advisory (3 languages, 4 styles, 2 modes, 3 environments)\n",
        failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}

static int check_bedtime_editors(const PtcUiModel *baseline)
{
    int failed = 0;
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
            for (int dark = 0; dark < 2; ++dark) {
                PtcUiThemeView theme = ptc_ui_theme_make_styled_view(
                    dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT, (PtcUiThemeStyle)style,
                    PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                for (int state = 0; state < 4; ++state) {
                    PtcUiModel model = *baseline;
                    model.view = PTC_UI_PARENT;
                    model.parent_page = PTC_UI_PARENT_PLAN;
                    model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
                    model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
                    model.overlay = state == 0 ? PTC_UI_OVERLAY_BEDTIME_WINDOW : PTC_UI_OVERLAY_BEDTIME_SPECIAL;
                    model.rendered_overlay = model.overlay;
                    model.bedtime_editor_day = 1;
                    model.bedtime_special_kind = 2;
                    model.draft_bedtime_policy.week[1] = (PtcBedtimeWindow){true, 1380, 480};
                    model.draft_bedtime_policy.scheduled_override.rule.mode = (PtcBedtimeOverrideMode)(state - 1);
                    model.draft_bedtime_policy.scheduled_override.rule.window = (PtcBedtimeWindow){true, 1380, 480};
                    snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(state == 0 ?
                        PTC_UI_T_SET_THE_NO_PLAY_PERIOD_FROM_THAT : PTC_UI_T_SELECT_INHERIT_CLOSE_OR_CUSTOM_CUSTOM_WINDOWS));
                    ptc_ui_graphics_draw(&model, &theme);
                    memset(&bedtime_trace, 0, sizeof(bedtime_trace));
                    bedtime_trace.enabled = true;
                    bedtime_trace.overlay = model.overlay;
                    draw_plan_overlay_surface(preview_pixels, 1280, &model);
                    bedtime_trace.enabled = false;
                    if (bedtime_trace.failed || bedtime_trace.hints != 2 ||
                        strcmp(bedtime_trace.guide, model.overlay_body) != 0) {
                        fprintf(stderr, "FAIL: bedtime lang=%d style=%d dark=%d state=%d bounds=%d hints=%d guide=%s\n",
                            lang, style, dark, state, bedtime_trace.failed, bedtime_trace.hints, bedtime_trace.guide);
                        ++failed;
                    }
                }
            }
        }
    }
    fprintf(stderr, "%s: bedtime complete guide and separated field hints (3 languages, 4 styles, 2 modes, 4 editor states)\n",
        failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}

static int check_parent_tabs(const PtcUiModel *baseline)
{
    int failed = 0;
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        ui_glyph_cache_clear();
        const char *unit = ptc_ui_text(PTC_UI_T_MIN);
        int size = ui_large_value_size("1440", unit, 20, 316 - 44, 50, 10);
        if (size <= 0 || measure_text("1440", size) + 8 + measure_text(unit, 20) + 1 > 272 ||
            ui_large_value_size("1440", unit, 20, 8, 50, 10) != 0 ||
            ui_large_value_size("1440", unit, 20, 272, 4, 10) != 0 ||
            ui_large_value_size("1440", NULL, 0, 272, 80, 16) != 64 ||
            ui_leading_width(272, 100, 8) != 164 || ui_leading_width(80, 100, 8) != 0) {
            fprintf(stderr, "FAIL: value and badge fit lang=%d size=%d\n", lang, size);
            ++failed;
        }
        for (int dark = 0; dark < 2; ++dark) {
            PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                PTC_UI_SYSTEM_THEME_UNAVAILABLE);
            for (int state = 0; state < 5; ++state) {
                for (int page = 0; page <= PTC_UI_PARENT_PAGE_COUNT; ++page) {
                    PtcUiModel model = *baseline;
                    bool subpage = page == PTC_UI_PARENT_PAGE_COUNT;
                    model.view = PTC_UI_PARENT;
                    model.parent_page = subpage ? PTC_UI_PARENT_PLAN : (PtcUiParentPage)page;
                    model.last_parent_page = model.parent_page;
                    model.plan_page = subpage ? PTC_UI_PLAN_PAGE_WEEKLY : PTC_UI_PLAN_PAGE_ROOT;
                    model.disable_flag_present = state == 1;
                    model.recovery_active = state == 2;
                    snprintf(model.setup_phase, sizeof(model.setup_phase), "%s",
                        state == 3 ? "pending" : (state == 4 ? "failed" : "active"));
                    memset(&support_tab_trace, 0, sizeof(support_tab_trace));
                    support_tab_trace.enabled = true;
                    support_tab_trace.status = ptc_ui_settings_status_label(&model);
                    ptc_ui_graphics_draw(&model, &theme);
                    support_tab_trace.enabled = false;
                    PtcUiRect tab = ptc_ui_parent_tab_rect(PTC_UI_PARENT_SUPPORT);
                    UiRect title = support_tab_trace.title, badge = support_tab_trace.badge;
                    bool fits = subpage ? support_tab_trace.title_count == 0 && support_tab_trace.status_count == 0 :
                        support_tab_trace.title_count == 1 && title.x >= tab.x + 4 &&
                        title.x + title.width <= tab.x + tab.w - 4 && title.y >= tab.y &&
                        title.y + title.height <= tab.y + tab.h;
                    if (!subpage && support_tab_trace.status) {
                        fits = fits && support_tab_trace.status_count == 1 && badge.x >= tab.x + 8 &&
                            badge.x + badge.width <= tab.x + tab.w - 8 && badge.y >= tab.y &&
                            badge.y + badge.height <= tab.y + tab.h && title.y + title.height + 2 <= badge.y;
                    } else {
                        fits = fits && support_tab_trace.status_count == 0;
                    }
                    if (!fits) {
                        fprintf(stderr, "FAIL: support tab lang=%d dark=%d state=%d page=%d title=%d [%d,%d,%d,%d] badge=%d [%d,%d,%d,%d]\n",
                            lang, dark, state, page, support_tab_trace.title_count, title.x, title.y, title.width, title.height,
                            support_tab_trace.status_count, badge.x, badge.y, badge.width, badge.height);
                        ++failed;
                    }
                }
            }
        }
    }
    fprintf(stderr, "%s: support tab complete text, separated bounds and subpage visibility (3 languages, 2 themes, 5 states, 6 pages)\n",
        failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}

static int check_child_forecast_heading(bool dark)
{
    PtcUiRect forecast = ptc_ui_child_forecast_rect();
    UiRect title = child_heading_trace.title, summary = child_heading_trace.summary;
    bool fits = child_heading_trace.title_count == 1 && child_heading_trace.summary_count == 1 &&
        title.x >= forecast.x + 16 && title.x + title.width + 12 <= summary.x &&
        summary.x + summary.width <= forecast.x + forecast.w - 16 &&
        title.y >= forecast.y + 8 && summary.y >= forecast.y + 8 &&
        title.y + title.height <= forecast.y + 56 && summary.y + summary.height <= forecast.y + 56;
    fprintf(stderr, "%s: child forecast heading lang=%d dark=%d title=[%d,%d) summary=[%d,%d)\n",
        fits ? "PASS" : "FAIL", (int)ptc_ui_language_get_resolved(), dark,
        title.x, title.x + title.width, summary.x, summary.x + summary.width);
    return fits ? 0 : 1;
}

/* Child home grid: full-width today hero and 7-day forecast stack with 12px gaps
 * above a single-row bottom action bar ending at y=644 above the footer. */
static int check_child_home_grid(bool dark)
{
    PtcUiRect hero = ptc_ui_child_hero_rect();
    PtcUiRect forecast = ptc_ui_child_forecast_rect();
    PtcUiRect submit = ptc_ui_child_submit_rect();
    PtcUiRect buffer = ptc_ui_child_buffer_rect();
    PtcUiRect details = ptc_ui_home_details_rect(false);
    PtcUiRect status = ptc_ui_child_status_rect();
    PtcUiRect balance = ptc_ui_child_balance_rect();
    PtcUiRect last_guard = ptc_ui_child_guard_rect(2);
    PtcUiRect last_day = ptc_ui_child_forecast_day_rect(6, 1);
    int bottom = status.y + status.h;
    bool fits = hero.x == forecast.x && hero.w == forecast.w && hero.w == 1184 &&
        hero.y + hero.h + 12 == forecast.y &&
        forecast.y + forecast.h + 12 == submit.y &&
        bottom == 644 && bottom < ptc_ui_child_footer_rect(1).y &&
        submit.x == hero.x && status.x + status.w == hero.x + hero.w &&
        submit.y == buffer.y && buffer.y == details.y && details.y == status.y &&
        submit.h == 48 && buffer.h == 48 && details.h == 48 && status.h == 48 &&
        buffer.x - (submit.x + submit.w) == 12 &&
        details.x - (buffer.x + buffer.w) == 12 &&
        details.x + details.w < status.x &&
        balance.x == hero.x && balance.y + balance.h == hero.y + hero.h &&
        last_guard.x + last_guard.w <= hero.x + hero.w &&
        last_guard.y + last_guard.h == hero.y + hero.h - 12 &&
        last_day.x + last_day.w == forecast.x + forecast.w - 16;
    fprintf(stderr, "%s: child home grid dark=%d hero=%d..%d forecast=%d..%d actions=%d..%d\n",
        fits ? "PASS" : "FAIL", dark, hero.y, hero.y + hero.h, forecast.y,
        forecast.y + forecast.h, submit.y, bottom);
    return fits ? 0 : 1;
}

/* The child usage-details page leads with a reading-order guide bar. It must stay
 * on one measured line inside its own rect and above the first card row, and the
 * two-column panels must not grow into the shared bottom button band. */
static int check_child_details_guide(bool dark)
{
    UiRect guide = to_uirect(ptc_ui_home_details_guide_rect());
    int size = 13;
    int width = measure_text(ptc_ui_text(PTC_UI_T_DETAIL_CHILD_GUIDE), size);
    bool fits = guide.x >= 40 && guide.x + guide.width <= 1240 &&
        guide.y >= 72 && guide.y + guide.height <= 144 &&
        guide.height >= size + 12 &&
        width <= guide.width - 46;
    PtcUiModel child = {0};
    child.view = PTC_UI_CHILD;
    PtcUiRect button = ptc_ui_home_details_action_rect(&child, 0);
    fits = fits && button.y >= guide.y + guide.height + 280 &&
        button.y + button.h <= 616;
    /* The same compact rules entry aligns both A sidebars at 616. */
    fits = fits && button.y == 540 && button.h == 76;
    PtcUiModel parent = {0};
    parent.view = PTC_UI_PARENT;
    PtcUiRect parent_button = ptc_ui_home_details_action_rect(&parent, 0);
    fits = fits && parent_button.y == 540 && parent_button.h == 76;
    fprintf(stderr, "%s: child details guide lang=%d dark=%d width=%d/%d button=%d..%d\n",
        fits ? "PASS" : "FAIL", (int)ptc_ui_language_get_resolved(), dark,
        width, guide.width - 46, button.y, button.y + button.h);
    return fits ? 0 : 1;
}

static double pixel_luminance(uint32_t pixel)
{
    const double weights[] = {0.2126, 0.7152, 0.0722};
    double result = 0.0;
    for (int i = 0; i < 3; ++i) {
        double channel = ((pixel >> (8 * i)) & 255) / 255.0;
        result += weights[i] * (channel <= 0.04045 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4));
    }
    return result;
}

static int check_light_surfaces(void)
{
    int failed = 0;
    const UiRect card = {20, 20, 96, 64};
    for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
        g_palette = ptc_ui_theme_style_palette(PTC_UI_RESOLVED_LIGHT, (PtcUiThemeStyle)style);
        fill_rect(preview_pixels, 1280, (UiRect){0, 0, 140, 110}, UI_PAGE);
        draw_plan_card(preview_pixels, 1280, card, false);
        double ink = pixel_luminance(resolve_color(UI_INK)) + 0.05;
        double muted = pixel_luminance(resolve_color(UI_MUTED)) + 0.05;
        for (int y = card.y + 1; y < card.y + card.height - 1; ++y) {
            double surface = pixel_luminance(preview_pixels[y * 1280 + 60]) + 0.05;
            if (surface / ink < 7.0 || surface / muted < 4.5) ++failed;
        }
        fill_round_rect_gradient(preview_pixels, 1280, card, 12, UI_ACCENT, UI_RAISED);
        if (preview_pixels[20 * 1280 + 60] != resolve_color(UI_ACCENT) ||
            preview_pixels[83 * 1280 + 60] != resolve_color(UI_RAISED)) ++failed;
        draw_plan_card(preview_pixels, 1280, card, true);
        double focus = pixel_luminance(preview_pixels[40 * 1280 + 18]) + 0.05;
        if ((pixel_luminance(resolve_color(UI_PAGE)) + 0.05) / focus < 3.0 ||
            preview_pixels[40 * 1280 + 20] != resolve_color(UI_ACCENT_SOFT)) ++failed;
        draw_ring_progress(preview_pixels, 1280, 60, 50, 18, 6, 0.5f, UI_RAISED, UI_ACCENT);
        if (preview_pixels[50 * 1280 + 78] != resolve_color(UI_ACCENT) ||
            preview_pixels[50 * 1280 + 42] != resolve_color(UI_RAISED) ||
            preview_pixels[50 * 1280 + 60] != resolve_color(UI_ACCENT_SOFT)) ++failed;
    }
    ptc_ui_note_touch((PtcUiRect){card.x, card.y, card.width, card.height});
    draw_plan_card(preview_pixels, 1280, card, true);
    if (preview_pixels[40 * 1280 + 40] == resolve_color(UI_ACCENT_SOFT)) ++failed;
    draw_control_surface(preview_pixels, 1280, card, 12, UI_ACCENT, UI_CONTROL, false, true);
    if (preview_pixels[40 * 1280 + 40] != resolve_color(UI_RAISED)) ++failed;
    ptc_ui_note_touch((PtcUiRect){card.x + 1, card.y, card.width, card.height});
    if (ui_control_fill(card, UI_ACCENT_SOFT, false) != UI_ACCENT_SOFT ||
        ui_control_fill(card, UI_ACCENT_SOFT, true) == UI_ACCENT_SOFT) ++failed;
    ptc_ui_note_touch((PtcUiRect){0});
    return failed;
}

static int check_primitives(void)
{
    const uint32_t background = pack_rgb(0x182838), ink = pack_rgb(0xe0c0a0);
    UiRect rect = {20, 20, 96, 64};
    int failed = 0, mixed = 0;
    g_palette = ptc_ui_theme_palette(PTC_UI_RESOLVED_LIGHT);
    fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 1280, 720}, background);
    fill_round_rect(preview_pixels, 1280, rect, 16, UI_RGB(0xe0c0a0));
    for (int y = 0; y < rect.height; ++y) {
        for (int x = 0; x < rect.width; ++x) {
            uint32_t pixel = preview_pixels[(rect.y + y) * 1280 + rect.x + x];
            if (pixel != preview_pixels[(rect.y + y) * 1280 + rect.x + rect.width - 1 - x] ||
                pixel != preview_pixels[(rect.y + rect.height - 1 - y) * 1280 + rect.x + x]) ++failed;
            if (pixel != background && pixel != ink) ++mixed;
        }
    }
    if (!mixed || preview_pixels[20 * 1280 + 20] != background || preview_pixels[40 * 1280 + 40] != ink) ++failed;
    /* A stroke must not erase text or other content inside its inner contour. */
    preview_pixels[40 * 1280 + 40] = pack_rgb(0xff00ff);
    draw_rect_outline(preview_pixels, 1280, rect, 16, 3, UI_RGB(0xabcdef));
    if (preview_pixels[40 * 1280 + 40] != pack_rgb(0xff00ff) || preview_pixels[20 * 1280 + 20] != background) ++failed;
    if (preview_pixels[21 * 1280 + 60] != pack_rgb(0xabcdef) || preview_pixels[40 * 1280 + 21] != pack_rgb(0xabcdef)) ++failed;
    uint32_t inner_edge = preview_pixels[40 * 1280 + 20];
    draw_focus_ring(preview_pixels, 1280, rect, 16);
    if (preview_pixels[40 * 1280 + 4] != background ||
        preview_pixels[40 * 1280 + 16] == background ||
        preview_pixels[40 * 1280 + 19] != resolve_color(UI_FOCUS) ||
        preview_pixels[40 * 1280 + 20] != inner_edge ||
        preview_pixels[40 * 1280 + 40] != pack_rgb(0xff00ff)) ++failed;
    for (int offset = 1; offset <= 3; ++offset) {
        if (preview_pixels[40 * 1280 + 20 - offset] != resolve_color(UI_FOCUS) ||
            preview_pixels[40 * 1280 + 115 + offset] != resolve_color(UI_FOCUS) ||
            preview_pixels[(20 - offset) * 1280 + 60] != resolve_color(UI_FOCUS) ||
            preview_pixels[(83 + offset) * 1280 + 60] != resolve_color(UI_FOCUS)) ++failed;
    }
    /* Requested radii remain distinct even on large cards. */
    fill_round_rect(preview_pixels, 1280, (UiRect){200, 20, 96, 64}, 8, UI_RGB(0xe0c0a0));
    if (preview_pixels[22 * 1280 + 202] == preview_pixels[22 * 1280 + 22]) ++failed;
    fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 1280, 720}, background);
    draw_circle_outline(preview_pixels, 1280, 100, 100, 16, 3, UI_RGB(0xe0c0a0));
    mixed = 0;
    for (int y = -17; y <= 17; ++y) {
        for (int x = -17; x <= 17; ++x) {
            uint32_t pixel = preview_pixels[(100 + y) * 1280 + 100 + x];
            if (pixel != preview_pixels[(100 - y) * 1280 + 100 - x]) ++failed;
            if (pixel != ink && pixel != background) ++mixed;
        }
    }
    if (!mixed || preview_pixels[100 * 1280 + 100] != background) ++failed;
    /* Non-default stride and off-screen shapes must preserve all guard pixels. */
    uint32_t stride = 1284;
    uint32_t *guarded = malloc(stride * 722 * sizeof(*guarded));
    if (!guarded) return 1;
    for (unsigned int i = 0; i < stride * 722; ++i) guarded[i] = background;
    uint32_t *canvas = guarded + stride + 2;
    fill_round_rect(canvas, stride, (UiRect){-18, -15, 80, 60}, 16, UI_RGB(0xffffff));
    draw_rect_outline(canvas, stride, (UiRect){1250, 680, 90, 90}, 16, 3, UI_RGB(0xffffff));
    draw_circle_outline(canvas, stride, 0, 719, 20, 3, UI_RGB(0xffffff));
    fill_round_rect(canvas, stride, (UiRect){1279, 0, 1, 1}, 16, UI_RGB(0xffffff));
    draw_rect_outline(canvas, stride, (UiRect){1279, 0, 1, 1}, 16, 3, UI_RGB(0xffffff));
    fill_round_rect(canvas, stride, (UiRect){0, 0, 0, 0}, 16, UI_RGB(0xffffff));
    for (unsigned int y = 0; y < 722; ++y)
        for (unsigned int x = 0; x < stride; ++x)
            if ((y == 0 || y == 721 || x < 2 || x >= 1282) && guarded[y * stride + x] != background) ++failed;
    free(guarded);
    /* Procedural emoji glyphs, variation selectors, and text width measurement */
    {
        if (measure_text("🌙", 12) != 12) ++failed;
        if (measure_text("🎁", 12) != 12) ++failed;
        if (measure_text("🎯", 12) != 12) ++failed;
        if (measure_text("🛡️", 12) != 12) ++failed; /* 🛡 (12) + ️ (0) = 12 */
        if (measure_text("⏰", 12) != 12) ++failed;
        if (measure_text("🔒", 12) != 12) ++failed;
        if (measure_text("⭐", 12) != 12) ++failed;
        if (measure_text("🌿", 12) != 12) ++failed;
        if (measure_text("ℹ️", 12) != 12) ++failed; /* ℹ (12) + ️ (0) = 12 */
        if (measure_text("🎮", 12) != 12) ++failed;
        if (measure_text("📺", 12) != 12) ++failed;
        if (measure_text("⚙️", 12) != 12) ++failed;
        if (measure_text("🔑", 12) != 12) ++failed;
        if (measure_text("📱", 12) != 12) ++failed;
        if (measure_text("📊", 12) != 12) ++failed;
        if (measure_text("⚡", 12) != 12) ++failed;
        if (measure_text("🔄", 12) != 12) ++failed;
        if (measure_text("🛑", 12) != 12) ++failed;
        if (measure_text("🔧", 12) != 12) ++failed;
        if (measure_text("📦", 12) != 12) ++failed;
        if (measure_text("🎨", 12) != 12) ++failed;
        if (measure_text("🔊", 12) != 12) ++failed;
        if (measure_text("📋", 12) != 12) ++failed;
        if (measure_text("🕒", 12) != 12) ++failed;
        if (measure_text("💤", 12) != 12) ++failed;
        if (measure_text("✨", 12) != 12) ++failed;
        if (measure_text("💾", 12) != 12) ++failed;
        if (measure_text("📜", 12) != 12) ++failed;
        if (measure_text("🌐", 12) != 12) ++failed;
        if (measure_text("🔔", 12) != 12) ++failed;
        if (measure_text("💡", 12) != 12) ++failed;
        if (measure_text("🌟", 12) != 12) ++failed;
        if (measure_text("🔓", 12) != 12) ++failed;
        if (measure_text("📅", 12) != 12) ++failed;
        if (measure_text("›", 12) <= 0 || measure_text("‹", 12) <= 0) ++failed;
        if (measure_text("•", 12) <= 0) ++failed;
        /* Verify rendering into pixel buffer blends without crashing or guard corruption */
        fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 100, 50}, background);
        draw_text(preview_pixels, 1280, 10, 30, "🌙 🎁 🛡️", 12, pack_rgb(0xffffff));
        int blended_pixels = 0;
        for (int py = 0; py < 50; ++py) {
            for (int px = 0; px < 100; ++px) {
                if (preview_pixels[py * 1280 + px] != background) ++blended_pixels;
            }
        }
        if (blended_pixels < 30) ++failed;
        /* Verify multi-color emoji pixels retain distinct chromatic components (not monochrome) */
        int has_gold = 0, has_blue = 0;
        for (int py = 0; py < 50; ++py) {
            for (int px = 0; px < 100; ++px) {
                uint32_t p = preview_pixels[py * 1280 + px];
                if (p != background) {
                    uint8_t r = p & 0xff;
                    uint8_t g = (p >> 8) & 0xff;
                    uint8_t b = (p >> 16) & 0xff;
                    if (r > 180 && g > 140 && b < 100) has_gold = 1;
                    if (b > 160 && r < 120) has_blue = 1;
                }
            }
        }
        if (!has_gold || !has_blue) ++failed;
    }
    /* Success, waiting and error status symbols all use the same centered
     * 20x20 boundary and must not paint outside it. */
    for (int kind = 1; kind <= 3; ++kind) {
        fill_rect_packed(preview_pixels, 1280, (UiRect){70, 70, 60, 60}, background);
        draw_status_symbol(preview_pixels, 1280, 100, 100, UI_RGB(0xe0c0a0), kind);
        int painted = 0;
        for (int y = 70; y < 130; ++y) {
            for (int x = 70; x < 130; ++x) {
                if (preview_pixels[y * 1280 + x] == background) continue;
                ++painted;
                if (x < 90 || x >= 110 || y < 90 || y >= 110) ++failed;
            }
        }
        if (!painted) ++failed;
    }
    fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 100, 100}, background);
    ui_set_vertical_clip(40, 60);
    fill_round_rect(preview_pixels, 1280, (UiRect){10, 10, 80, 80}, 8, UI_RGB(0xffffff));
    draw_text(preview_pixels, 1280, 12, 40, "TEST", 12, UI_RGB(0xffffff));
    ui_set_vertical_clip(0, SCREEN_HEIGHT);
    int clipped_pixels = 0;
    for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x) {
        if (preview_pixels[y * 1280 + x] == background) continue;
        ++clipped_pixels;
        if (y < 40 || y >= 60) ++failed;
    }
    if (!clipped_pixels) ++failed;
    /* A fixed preview clock must not leave a switch mid-transition after a
       different selected scene. Both on/off and scene order stay deterministic. */
    const UiRect toggle = {20, 20, 52, 30};
    uint32_t toggle_reference[60 * 40];
    for (int dark = 0; dark < 2; ++dark) {
        g_palette = ptc_ui_theme_palette(dark ? PTC_UI_RESOLVED_DARK : PTC_UI_RESOLVED_LIGHT);
        for (int on = 0; on < 2; ++on) {
            for (int selected = 0; selected < 2; ++selected) {
                fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 100, 100}, background);
                draw_toggle_switch(preview_pixels, 1280, toggle, on, selected, false, NULL, NULL);
                for (int y = 0; y < 40; ++y) for (int x = 0; x < 60; ++x)
                    toggle_reference[y * 60 + x] = preview_pixels[(15 + y) * 1280 + 15 + x];
                int center_x = on ? 57 : 35;
                if (preview_pixels[35 * 1280 + center_x] != resolve_color(UI_SURFACE)) ++failed;
                draw_toggle_switch(preview_pixels, 1280, toggle, !on, selected, false, NULL, NULL);
                fill_rect_packed(preview_pixels, 1280, (UiRect){0, 0, 100, 100}, background);
                draw_toggle_switch(preview_pixels, 1280, toggle, on, selected, false, NULL, NULL);
                for (int y = 0; y < 40; ++y) for (int x = 0; x < 60; ++x)
                    if (toggle_reference[y * 60 + x] != preview_pixels[(15 + y) * 1280 + 15 + x]) ++failed;
            }
        }
    }
    failed += check_light_surfaces();
    printf("%s: UI primitive coverage, contrast, focus, clipping and settled preview toggles\n", failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}

static int save_preview(const char *directory, const char *module, const char *name, const PtcUiModel *model, bool dark)
{
    char dir_path[1024];
    char path[1024];
    FILE *file;
    unsigned char *rgb;
    int n;
    n = snprintf(dir_path, sizeof(dir_path), "%s/%s", directory, module);
    if (n < 0 || (size_t)n >= sizeof(dir_path)) return 1;
    n = snprintf(path, sizeof(path), "%s/%s-%s.ppm", dir_path, name, dark ? "dark" : "light");
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    bool selected = preview_no_write || ptc_preview_selected(path, false);
    /* These callers sample the framebuffer after this function returns. Keep
       their assertions independent of whether a documentation file is needed. */
    bool sampled = (strcmp(module, "child") == 0 &&
        (strcmp(name, "child") == 0 || strcmp(name, "child-details") == 0)) ||
        (strcmp(module, "today") == 0 && (strcmp(name, "today-rules") == 0 ||
        strcmp(name, "today-rules-stale") == 0 || strcmp(name, "today-rules-control-off") == 0 ||
        strcmp(name, "parent-details-rules-restricted") == 0));
    if (!selected && !sampled) return 0;
    PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    /* Previews skip update_animations, so render the tweened values at rest. */
    PtcUiModel settled = *model;
    settled.bedtime_status_enabled = settled.bedtime_policy.enabled;
    settled.displayed_remaining_minutes = settled.remaining_minutes;
    settled.displayed_grant_minutes = settled.grant_minutes;
    settled.last_parent_page = settled.parent_page;
    settled.rendered_overlay = settled.overlay;
    settled.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
    memset(&child_heading_trace, 0, sizeof(child_heading_trace));
    child_heading_trace.enabled = strcmp(module, "child") == 0 && strcmp(name, "child") == 0;
    memset(&update_header_trace, 0, sizeof(update_header_trace));
    update_header_trace.enabled = strstr(name, "update-available") != NULL;
    if (update_header_trace.enabled) {
        PtcUiTimeProjection status;
        ptc_ui_project_time_status(&settled, ptc_ui_render_now(), &status);
        update_header_trace.bar = ptc_ui_time_status_bar_for_model(&settled);
        update_header_trace.badge = ptc_ui_update_badge_rect(&settled);
        snprintf(update_header_trace.freshness, sizeof(update_header_trace.freshness), "%s", status.freshness_text);
    }
    ptc_ui_graphics_draw(&settled, &theme);
    bool check_update = update_header_trace.enabled;
    update_header_trace.enabled = false;
    if (check_update && (update_header_trace.failed || update_header_trace.label_count != 1 ||
        update_header_trace.freshness_count != 1)) {
        fprintf(stderr, "FAIL: %s dark=%d update label=%d data age=%d bounds=%d\n", name, dark,
            update_header_trace.label_count, update_header_trace.freshness_count, update_header_trace.failed);
        return 1;
    }
    bool check_heading = child_heading_trace.enabled;
    child_heading_trace.enabled = false;
    if (check_heading && check_child_forecast_heading(dark)) return 1;
    if (!selected || preview_no_write) return 0;
    /* The details dialog is tall enough that the marker at y=100 would land on its
       card titles (and the child guide bar), so it moves into the scrim under the
       dialog. Shorter dialogs keep the marker in the scrim above them. */
    if (settled.overlay == PTC_UI_OVERLAY_HOME_DETAILS || settled.overlay == PTC_UI_OVERLAY_NOTIFICATIONS)
        draw_text(preview_pixels, 1280, 540, 712, "HOST PREVIEW / SAMPLE DATA", 11, UI_RGB(g_palette->text_secondary));
    else
        draw_text(preview_pixels, 1280, 540, 100, "HOST PREVIEW / SAMPLE DATA", 11, UI_RGB(g_palette->text_secondary));
    n = snprintf(dir_path, sizeof(dir_path), "%s/%s", directory, module);
    if (n < 0 || (size_t)n >= sizeof(dir_path)) return 1;
    ptc_mkdir(dir_path);
    n = snprintf(path, sizeof(path), "%s/%s-%s.ppm", dir_path, name, dark ? "dark" : "light");
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    const size_t total_payload = 1280 * 720 * 3;
    const char *header = "P6\n1280 720\n255\n";
    const size_t header_len = strlen(header);

    rgb = malloc(total_payload);
    if (!rgb) return 1;
    for (int y = 0; y < 720; ++y) {
        for (int x = 0; x < 1280; ++x) {
            uint32_t pixel = preview_pixels[y * 1280 + x];
            int offset = (y * 1280 + x) * 3;
            rgb[offset] = pixel & 255;
            rgb[offset + 1] = (pixel >> 8) & 255;
            rgb[offset + 2] = (pixel >> 16) & 255;
        }
    }

    /* Incremental optimization: skip re-writing identical PPM files to preserve timestamps and avoid mount I/O */
    FILE *existing = fopen(path, "rb");
    if (existing) {
        char check_header[32];
        bool identical = false;
        if (fread(check_header, 1, header_len, existing) == header_len &&
            memcmp(check_header, header, header_len) == 0) {
            unsigned char chunk_buf[65536];
            size_t compared = 0;
            identical = true;
            while (compared < total_payload) {
                size_t to_read = total_payload - compared;
                if (to_read > sizeof(chunk_buf)) to_read = sizeof(chunk_buf);
                size_t r = fread(chunk_buf, 1, to_read, existing);
                if (r != to_read || memcmp(chunk_buf, rgb + compared, to_read) != 0) {
                    identical = false;
                    break;
                }
                compared += to_read;
            }
            if (identical && fgetc(existing) != EOF) {
                identical = false;
            }
        }
        fclose(existing);
        if (identical) {
            free(rgb);
            return 0;
        }
    }

    file = fopen(path, "wb");
    if (!file) { free(rgb); return 1; }
    if (fwrite(header, 1, header_len, file) != header_len) {
        fclose(file);
        free(rgb);
        return 1;
    }
    /* One frame write avoids hundreds of small writes across a Docker bind mount. */
    bool written = fwrite(rgb, 1, total_payload, file) == total_payload;
    free(rgb);
    if (!written) { fclose(file); return 1; }
    return fclose(file) != 0;
}

static int save_calendar_scene(const char *directory, const char *name, PtcUiModel *model,
                               bool dark, PtcUiTextId required, UiRect area)
{
    int failed;
    int first = 0;
    bool found = false;
    const char *label = ptc_ui_text(required);
    /* Candidate buttons draw the A keycap and its caption separately. */
    const char *caption = strncmp(label, "A ", 2) == 0 ? label + 2 : label;
    memset(&action_trace, 0, sizeof(action_trace));
    action_trace.enabled = true;
    failed = save_preview(directory, "plan", name, model, dark);
    action_trace.enabled = false;
    if (!action_trace.count) return failed; /* Scene omitted by preview selection. */
    if (model->overlay != PTC_UI_OVERLAY_NONE) {
        const char *title = ptc_ui_text(model->overlay == PTC_UI_OVERLAY_CALENDAR_FORMAT ?
            PTC_UI_T_CALENDAR_FORMAT_TITLE : PTC_UI_T_REGION_CALENDAR_MANAGER);
        for (int i = 0; i < action_trace.count; ++i)
            if (strcmp(action_trace.text[i], title) == 0) first = i;
    }
    for (int i = first; i < action_trace.count; ++i) {
        UiRect a = action_trace.bounds[i];
        if (a.x < area.x || a.x >= area.x + area.width ||
            a.y < area.y || a.y >= area.y + area.height) continue;
        if (strcmp(action_trace.text[i], caption) == 0) found = true;
        if (a.x + a.width > area.x + area.width || a.y + a.height > area.y + area.height) {
            fprintf(stderr, "FAIL: %s text outside its area: %s\n", name, action_trace.text[i]);
            failed = 1;
        }
        for (int j = i + 1; j < action_trace.count; ++j) {
            UiRect b = action_trace.bounds[j];
            if (a.x < b.x + b.width && a.x + a.width > b.x &&
                a.y < b.y + b.height && a.y + a.height > b.y) {
                fprintf(stderr, "FAIL: %s text overlap: %s / %s\n", name, action_trace.text[i], action_trace.text[j]);
                failed = 1;
            }
        }
    }
    if (model->overlay == PTC_UI_OVERLAY_CALENDAR_FORMAT) {
        static const PtcUiTextId links[] = {PTC_UI_T_CALENDAR_FORMAT_DOCUMENT, PTC_UI_T_CALENDAR_FORMAT_DOCUMENT_GITEE};
        for (unsigned link = 0; link < sizeof(links) / sizeof(links[0]); ++link) {
            const char *url = ptc_ui_text(links[link]);
            const char *tail = strchr(url, '\n');
            bool start_visible = false, end_visible = false;
            for (int i = first; tail && i < action_trace.count; ++i) {
                if (strlen(action_trace.text[i]) == (size_t)(tail - url) &&
                    strncmp(action_trace.text[i], url, (size_t)(tail - url)) == 0) start_visible = true;
                if (strcmp(action_trace.text[i], tail + 1) == 0) end_visible = true;
            }
            if (!start_visible || !end_visible) {
                fprintf(stderr, "FAIL: %s documentation URL %u clipped\n", name, link);
                failed = 1;
            }
        }
    }
    if (!found) {
        fprintf(stderr, "FAIL: %s missing full label: %s\n", name, ptc_ui_text(required));
        failed = 1;
    }
    return failed;
}

static int render_calendar_scenes(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        UiRect stage = {54, 116, 1172, 592};
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
        model.message[0] = '\0';
        model.calendar_builtin = true;
        model.calendar_update_warning = false;
        model.status_loaded = true;
        model.status_updated_at = ptc_ui_render_now();
        (void)ptc_day_index_from_date(2026, 2, 18, &model.day_index);
        (void)ptc_ui_open_calendar_manager(&model);
        model.holiday_calendar_year = 2026;
        model.holiday_calendar_has_next_year = true;
        failed |= save_calendar_scene(directory, "calendar-schedule", &model, dark,
            PTC_UI_T_CALENDAR_NAME_SPRING, stage);

        PtcImportedCalendarYear imported = {0};
        uint16_t jan1 = 0;
        imported.year = 2026;
        imported.group_count = 2;
        imported.holiday_day_count = 4;
        imported.workday_count = 1;
        imported.groups[0].first_day_index = model.day_index - 6;
        imported.groups[0].last_day_index = model.day_index - 5;
        imported.groups[1].first_day_index = model.day_index;
        imported.groups[1].last_day_index = model.day_index + 1;
        snprintf(imported.groups[0].name, sizeof(imported.groups[0].name), "%s", ptc_ui_text(PTC_UI_T_CALENDAR_NAME_NEW_YEAR));
        snprintf(imported.groups[1].name, sizeof(imported.groups[1].name), "%s", ptc_ui_text(PTC_UI_T_CALENDAR_NAME_SPRING));
        (void)ptc_day_index_from_date(imported.year, 1, 1, &jan1);
        imported.days[model.day_index - jan1 + 2] = PTC_CALENDAR_DAY_MAKEUP_WORKDAY;
        model.calendar_builtin = false;
        snprintf(model.calendar_region_name, sizeof(model.calendar_region_name), "Custom region");
        model.holiday_calendar_data = &imported;
        failed |= save_calendar_scene(directory, "calendar-schedule-imported", &model, dark,
            PTC_UI_T_MAKEUP_WORKDAY, stage);
        model.holiday_calendar_data = NULL;
        model.holiday_calendar_year = 0;
        model.holiday_calendar_has_next_year = false;
        model.calendar_update_warning = true;
        failed |= save_calendar_scene(directory, "calendar-schedule-empty", &model, dark,
            PTC_UI_T_CALENDAR_SCHEDULE_GUIDE, stage);
        model.holiday_calendar_year = 2026;

        model.calendar_manager_tab = 1;
        model.calendar_manager_count = 8;
        (void)ptc_ui_calendar_select_index(&model, 1);
        for (int i = 0; i < model.calendar_manager_count; ++i) {
            PtcUiCalendarRow *row = &model.calendar_manager_rows[i];
            if (i == 0) snprintf(row->title, sizeof(row->title), "%s", ptc_ui_text(PTC_UI_T_CALENDAR_BUILTIN_CHINA));
            else snprintf(row->title, sizeof(row->title), "Regional calendar for community %d", i);
            snprintf(row->detail, sizeof(row->detail), "2026, 2027, 2028");
            row->status = i == 0 ? PTC_UI_CALENDAR_ROW_ACTIVE : i == 1 ?
                PTC_UI_CALENDAR_ROW_PENDING : PTC_UI_CALENDAR_ROW_IMPORTED;
        }
        snprintf(model.calendar_pending_option_id, sizeof(model.calendar_pending_option_id), "region");
        model.calendar_region_preview.available = true;
        model.calendar_region_preview.quota = (PtcDayRule){PTC_RULE_MODE_LIMIT, 60};
        model.calendar_region_preview.bedtime_active = true;
        model.calendar_region_preview.day_count = 7;
        for (unsigned i = 0; i < 7; ++i) {
            model.calendar_region_preview.days[i] = (PtcUiCalendarPreviewDay){
                (uint16_t)(model.day_index + i), (PtcCalendarDayType)(i % 3), i < 6
            };
        }
        failed |= save_calendar_scene(directory, "calendar-regions", &model, dark, PTC_UI_T_CALENDAR_APPLY_BUTTON, stage);

        model.calendar_manager_tab = 2;
        model.calendar_manager_count = 9;
        model.calendar_check_on_startup = true;
        (void)ptc_ui_calendar_select_index(&model, 5);
        model.calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_FILE;
        for (int i = 0; i < model.calendar_manager_count; ++i)
            snprintf(model.calendar_manager_rows[i].title, sizeof(model.calendar_manager_rows[i].title),
                "regional-schedule-and-makeup-days-%d.json", 2026 + i);
        snprintf(model.calendar_pending_file, sizeof(model.calendar_pending_file), "%.80s", model.calendar_manager_rows[5].title);
        model.calendar_preview_count = 2;
        snprintf(model.calendar_preview_lines[0], sizeof(model.calendar_preview_lines[0]), "Community region (region) - 2031");
        snprintf(model.calendar_preview_lines[1], sizeof(model.calendar_preview_lines[1]),
            ptc_ui_text(PTC_UI_T_CALENDAR_DATES_SUMMARY), 14u, 2u);
        failed |= save_calendar_scene(directory, "calendar-import", &model, dark, PTC_UI_T_CALENDAR_IMPORT_BUTTON, stage);

        model.calendar_manager_count = model.calendar_preview_count = 0;
        model.calendar_manager_page = 0;
        model.calendar_manager_selected = -1;
        model.calendar_pending_file[0] = '\0';
        model.calendar_sources_focus = PTC_UI_CALENDAR_FOCUS_STARTUP;
        failed |= save_calendar_scene(directory, "calendar-import-empty", &model, dark, PTC_UI_T_CALENDAR_IMPORT_PATH, stage);

        model.overlay = PTC_UI_OVERLAY_CALENDAR_FORMAT;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CALENDAR_FORMAT_TITLE));
        failed |= save_calendar_scene(directory, "calendar-format", &model, dark, PTC_UI_T_CALENDAR_FORMAT_REQUIRED,
            to_uirect(ptc_ui_dialog_for(model.overlay)));

        model.overlay = PTC_UI_OVERLAY_NONE;
        model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
        model.bedtime_section = PTC_UI_BEDTIME_CALENDAR;
        model.calendar_update_warning = false;
        model.status_loaded = true;
        model.draft_bedtime_policy.enabled = model.draft_bedtime_policy.calendar_enabled = true;
        model.selected_index = PTC_UI_BEDTIME_CALENDAR_MANAGER_FIELD;
        model.bedtime_section_focused = model.bedtime_master_focused = model.parent_footer_focused = false;
        failed |= save_calendar_scene(directory, "calendar-bedtime", &model, dark,
            PTC_UI_T_CALENDAR_BEDTIME_MANAGE, (UiRect){54, 560, 768, 72});
        model.calendar_update_warning = true;
        model.draft_bedtime_policy.enabled = false;
        failed |= save_calendar_scene(directory, "calendar-bedtime-uncovered", &model, dark,
            PTC_UI_T_CALENDAR_BEDTIME_MANAGE, (UiRect){54, 560, 768, 72});

        model.bedtime_section = PTC_UI_BEDTIME_SCHOOL;
        model.selected_index = PTC_UI_SCHOOL_CALENDAR;
        model.draft_school_policy.enabled = model.draft_school_policy.pause_on_holidays = true;
        model.calendar_update_warning = false;
        failed |= save_calendar_scene(directory, "calendar-school", &model, dark,
            PTC_UI_T_CALENDAR_SCHOOL_MANAGE, (UiRect){838, 172, 388, 224});
        model.calendar_update_warning = true;
        failed |= save_calendar_scene(directory, "calendar-school-uncovered", &model, dark,
            PTC_UI_T_CALENDAR_SCHOOL_WARNING, (UiRect){838, 172, 388, 224});
    }
    return failed;
}

static int check_dock_editor(const PtcUiModel *baseline)
{
    int failed = 0;
    const char *directory = "build/ui-dock-editor";
    (void)ptc_mkdir(directory);
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
            ptc_ui_theme_set_style((PtcUiThemeStyle)style);
            for (int dark = 0; dark < 2; ++dark) {
                PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                    PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                for (int scenario = 0; scenario < 5; ++scenario) {
                    PtcUiModel model = *baseline;
                    model.view = PTC_UI_PARENT;
                    model.parent_page = PTC_UI_PARENT_PLAN;
                    model.plan_page = PTC_UI_PLAN_PAGE_DOCK;
                    model.status_updated_at = scenario == 3 ? 879 : 1000;
                    model.dock_available = true;
                    model.undocked_usage_available = scenario != 2;
                    model.undocked_used_minutes = 30;
                    model.dock_policy = (PtcDockPolicy){true, true, 0};
                    model.draft_dock_policy = (PtcDockPolicy){false, true, 94};
                    ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_DOCK_MINUTES, PTC_UI_OVERLAY_NONE,
                        ptc_ui_text(PTC_UI_T_DOCK_LIMIT), ptc_ui_text(PTC_UI_T_DOCK_ALLOWANCE),
                        4, 5, 1440, scenario == 1 ? 30 : 94);
                    model.last_parent_page = model.parent_page;
                    model.rendered_overlay = model.overlay;
                    model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
                    if (scenario == 4) model.duration_hours_text[0] = '\0';
                    memset(&dock_editor_trace, 0, sizeof(dock_editor_trace));
                    dock_editor_trace.enabled = true;
                    ptc_ui_graphics_draw(&model, &theme);
                    dock_editor_trace.enabled = false;
                    if (dock_editor_trace.labels != 4 || dock_editor_trace.failed) {
                        fprintf(stderr, "FAIL: dock editor lang=%d style=%d dark=%d scenario=%d labels=%d bounds=%d\n",
                            lang, style, dark, scenario, dock_editor_trace.labels, dock_editor_trace.failed);
                        ++failed;
                    }
                    if (style == 0 && (scenario == 0 ||
                        (lang == PTC_UI_LANGUAGE_SIMPLIFIED && scenario == 2))) {
                        char name[64];
                        snprintf(name, sizeof(name), "dock-editor-lang-%d-%s", lang, scenario == 0 ? "94" : "unknown");
                        failed |= save_preview(directory, "plan", name, &model, dark);
                    }
                }
            }
        }
    }
    fprintf(stderr, "%s: dock editor preview bounds and labels (3 languages, 4 styles, 2 themes, 5 states)\n",
        failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}

static int render_visual_matrix(const char *directory, const PtcUiModel *baseline)
{
    const char *titles[] = {
        "", ptc_ui_text(PTC_UI_T_ADJUST_TODAY_LIMIT), ptc_ui_text(PTC_UI_T_EDIT_WEEKLY_PLAN), ptc_ui_text(PTC_UI_T_CONFIRM_CHANGES), ptc_ui_text(PTC_UI_T_ENTER_THE_EXTRA_TIME_CODE), ptc_ui_text(PTC_UI_T_GRANT_SECRET_MANAGEMENT),
        ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_GENERATION_MANAGEMENT), ptc_ui_text(PTC_UI_T_PHONE_PC_PAIRING), ptc_ui_text(PTC_UI_T_KEEP_WEEKLY_PLAN_DRAFT), ptc_ui_text(PTC_UI_T_PARENT_SHORTCUT), ptc_ui_text(PTC_UI_T_GENERATE_CODE_ON_CONSOLE),
        ptc_ui_text(PTC_UI_T_KEEP_KEY_CHANGES), ptc_ui_text(PTC_UI_T_REDEMPTION_RESULT), ptc_ui_text(PTC_UI_T_VERIFICATION_FAILED), ptc_ui_text(PTC_UI_T_SOFTWARE_INFO), ptc_ui_text(PTC_UI_T_HOLIDAY_SCHEDULE), ptc_ui_text(PTC_UI_T_KEEP_HOLIDAY_DRAFT),
        ptc_ui_text(PTC_UI_T_SUPPORT_EVENT_DETAILS), ptc_ui_text(PTC_UI_T_BATCH_SETTINGS), ptc_ui_text(PTC_UI_T_ADVANCED_ENTRY_TO_HOMEBREW_MENU), ptc_ui_text(PTC_UI_T_ADJUST_DURATION), ptc_ui_text(PTC_UI_T_APPEARANCE_THEME), ptc_ui_text(PTC_UI_T_ENTER_PARENT_PIN),
        ptc_ui_text(PTC_UI_T_EXTRA_TIME_CODE_USAGE_RECORD), ptc_ui_text(PTC_UI_T_SPECIFIED_DATE_QUOTA), ptc_ui_text(PTC_UI_T_TODAY_S_INDEPENDENT_BUFFERING), ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITY_RECORD), ptc_ui_text(PTC_UI_T_TODAY_DETAILS), ptc_ui_text(PTC_UI_T_KEEP_SCHEDULED_QUOTA_DRAFT),
        ptc_ui_text(PTC_UI_T_BEDTIME), ptc_ui_text(PTC_UI_T_QUICK_GRANT), ptc_ui_text(PTC_UI_T_EDIT_WEEKLY_BEDTIME_WINDOWS), ptc_ui_text(PTC_UI_T_EDIT_SPECIAL_BEDTIME_RULES),
        ptc_ui_text(PTC_UI_T_LEAVE_BEDTIME_EDITING), ptc_ui_text(PTC_UI_T_COPY_WEEKLY_BEDTIME_WINDOW),
        ptc_ui_text(PTC_UI_T_TODAY_DETAILS), ptc_ui_text(PTC_UI_T_TODAY_DETAILS), ptc_ui_text(PTC_UI_T_UI_LANGUAGE),
        ptc_ui_text(PTC_UI_T_EXPORT_CONFIGURATION_FILES_FOR_USE_ON_MOBILE), ptc_ui_text(PTC_UI_T_EYE_CARE),
        ptc_ui_text(PTC_UI_T_REGION_CALENDAR_MANAGER), ptc_ui_text(PTC_UI_T_CALENDAR_FORMAT_TITLE)
    };
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        for (int overlay = PTC_UI_OVERLAY_MINUTES; overlay <= PTC_UI_OVERLAY_CALENDAR_FORMAT; ++overlay) {
            PtcUiModel model = *baseline;
            char name[48];
            PtcRules rules;
            uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
            ptc_rules_default(&rules);
            memcpy(model.current_week, rules.week, sizeof(model.current_week));
            memcpy(model.draft_week, rules.week, sizeof(model.draft_week));
            model.view = PTC_UI_PARENT;
            model.overlay = (PtcUiOverlay)overlay;
            model.minimum_minutes = 1; model.maximum_minutes = 1440; model.draft_minutes = 120;
            model.grant_minutes = 30; model.grant_max_minutes = 240;
            model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
            model.numpad_max_digits = 8;
            model.daily_buffer_minutes = 10;
            model.draft_autonomy_policy.daily_buffer_minutes = 10;
            model.draft_eye_care_policy.play_minutes = 40;
            model.draft_eye_care_policy.rest_minutes = 10;
            model.calendar_builtin = true;
            model.holiday_calendar_year = 2026;
            model.draft_scheduled_override = (PtcScheduledOverride){true, 2380, 2386, {PTC_RULE_MODE_LIMIT, 120}};
            model.bedtime_policy = rules.bedtime;
            model.draft_bedtime_policy = rules.bedtime;
            model.redemption_history_available = model.activity_history_available = true;
            snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", titles[overlay]);
            snprintf(model.numpad_title, sizeof(model.numpad_title), "%s", ptc_ui_text(PTC_UI_T_ENTER_THE_EXTRA_TIME_CODE));
            snprintf(model.numpad_text, sizeof(model.numpad_text), "1234");
            snprintf(model.pin_title, sizeof(model.pin_title), "%s", ptc_ui_text(PTC_UI_T_ENTER_PARENT_PIN));
            snprintf(model.pin_guide, sizeof(model.pin_guide), "%s", ptc_ui_text(PTC_UI_T_CONTINUE_CURRENT_OPERATION_AFTER_VERIFICATION));
            snprintf(model.pin_text, sizeof(model.pin_text), "1234");
            snprintf(model.auth_error_title, sizeof(model.auth_error_title), "%s", ptc_ui_text(PTC_UI_T_PIN_IS_INCORRECT));
            snprintf(model.auth_error_message, sizeof(model.auth_error_message), "%s", ptc_ui_text(PTC_UI_T_PLEASE_CHECK_AND_RE_ENTER));
            snprintf(model.pairing_base_url, sizeof(model.pairing_base_url), "%s", PTC_PAIRING_BASE_URL);
            model.demo_secret_enabled = true;
            if (!ptc_build_pairing_url("kid-switch", PTC_DEMO_GRANT_SECRET, model.pairing_url, sizeof(model.pairing_url)) ||
                !qrcodegen_encodeText(model.pairing_url, temp, model.qr_code,
                    qrcodegen_Ecc_LOW, 1, 40, qrcodegen_Mask_AUTO, true)) return 1;
            snprintf(name, sizeof(name), "matrix-overlay-%02d", overlay);
            failed |= save_preview(directory, "matrix", name, &model, dark != 0);
        }
        for (int parent = 0; parent < 2; ++parent) {
            for (int state = 0; state < 6; ++state) {
                PtcUiModel model = *baseline;
                char name[48];
                model.view = parent ? PTC_UI_PARENT : PTC_UI_CHILD;
                if (state == 0) {
                    model.status_loaded = model.remaining_available = model.played_minutes_available = model.forecast_available = false;
                    snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_WAITING_TO_READ_CONSOLE_STATUS));
                }
                if (state == 1) model.remaining_minutes = 0;
                if (state == 2) { model.unrestricted_today = 1; model.limited_today = 0; }
                if (state == 3) model.status_updated_at = 879;
                if (state == 4) { model.waiting = true; snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SYNCHRONIZING_PLEASE_WAIT)); }
                if (state == 5) { model.remaining_minutes = 1440; model.played_minutes = 0; model.forecast[0].minutes = 1440; }
                snprintf(name, sizeof(name), "matrix-%s-state-%d", parent ? "parent" : "child", state);
                failed |= save_preview(directory, "matrix", name, &model, dark != 0);
                ptc_ui_open_home_details(&model);
                if (model.overlay == PTC_UI_OVERLAY_HOME_DETAILS) {
                    snprintf(name, sizeof(name), "details-%s-state-%d", parent ? "parent" : "child", state);
                    failed |= save_preview(directory, "matrix", name, &model, dark != 0);
                }
            }
        }
        for (int state = 0; state < 6; ++state) {
            PtcUiModel details = *baseline;
            char name[64];
            details.view = PTC_UI_PARENT;
            details.parent_page = PTC_UI_PARENT_TODAY;
            if (state == 0) details.usage_summary_available = details.played_minutes_available = false;
            if (state == 1) details.disable_flag_present = true;
            if (state == 2) details.apply_pending_confirmation = true;
            if (state == 3) {
                details.usage_known_days_7 = details.usage_known_days_30 = 0;
                details.usage_consumed_minutes_7 = details.usage_consumed_minutes_30 = 0;
            }
            if (state == 4) snprintf(details.setup_phase, sizeof(details.setup_phase), "protection");
            if (state == 5) {
                details.disable_flag_present = true;
                snprintf(details.result_status, sizeof(details.result_status), "error");
                snprintf(details.message, sizeof(details.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_INCOMPLETE_PLEASE_WAIT_FOR_STATUS_SYNC));
                snprintf(details.feedback_detail, sizeof(details.feedback_detail), "%s", ptc_ui_text(PTC_UI_T_DO_NOT_RESUBMIT_STATUS_REFRESH_AND_DIAGNOSTICS));
            }
            ptc_ui_open_home_details(&details);
            snprintf(name, sizeof(name), "details-special-%d", state);
            failed |= save_preview(directory, "matrix", name, &details, dark != 0);
        }
        PtcUiModel model = *baseline;
        model.view = PTC_UI_ERROR;
        model.error_code = 306;
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SYSTEM_ENVIRONMENT_CHANGED_PARENT_RE_CHECK_REQUIRED));
        failed |= save_preview(directory, "support", "error-page", &model, dark != 0);
    }
    return failed;
}

static int render_setup_previews(const char *directory, const PtcUiModel *baseline, bool dark)
{
    int failed = 0;
    PtcUiModel model = *baseline;
    model.view = PTC_UI_SETUP;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
    model.message[0] = '\0';
    model.setup_pin_ready = true;
    model.environment_available = model.environment_atmosphere = true;
    snprintf(model.environment_hos, sizeof(model.environment_hos), "22.5.0");
    snprintf(model.environment_model, sizeof(model.environment_model), "mariko-oled");
    snprintf(model.environment_atmosphere_version, sizeof(model.environment_atmosphere_version), "1.11.2");
    for (int step = 1; step <= PTC_UI_SETUP_CONFIRM; ++step) {
        char name[32];
        model.setup_step = step;
        snprintf(name, sizeof(name), "setup-step-%d", step);
        failed |= save_preview(directory, "setup", name, &model, dark);
        if (step == PTC_UI_SETUP_PARENT) {
            model.setup_focus = 6;
            failed |= save_preview(directory, "setup", "setup-notifications", &model, dark);
            model.setup_focus = 0;
        }
    }
    model.setup_step = PTC_UI_SETUP_PREPARE;
    model.setup_focus = 2;
    ptc_ui_open_setup_pctl_help(&model);
    failed |= save_preview(directory, "setup", "setup-pctl-help", &model, dark);
    ptc_ui_cancel_overlay(&model);
    model.setup_focus = 0;
    model.setup_time_help = true;
    model.restriction_enabled_available = false;
    model.environment_available = false;
    failed |= save_preview(directory, "setup", "setup-time-help", &model, dark);
    model.setup_step = PTC_UI_SETUP_PARENT;
    model.setup_more = true;
    model.setup_focus = 3;
    failed |= save_preview(directory, "setup", "setup-more", &model, dark);
    model.setup_step = PTC_UI_SETUP_CONFIRM;
    model.setup_pin_ready = model.status_loaded = false;
    ptc_ui_setup_record_issue(&model, PTC_UI_SETUP_ISSUE_PROGRESS, PTC_ERR_STORAGE_WRITE_FAILED);
    snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_SAVE_SESSION_ONLY));
    failed |= save_preview(directory, "setup", "setup-error", &model, dark);
    {
        PtcUiModel review = *baseline;
        review.view = PTC_UI_SETUP;
        review.overlay = PTC_UI_OVERLAY_NONE;
        review.setup_options_loaded = review.setup_review_active = review.setup_wizard_completed = true;
        review.setup_review_selection = 0;
        memset(review.setup_option_versions, 0, sizeof(review.setup_option_versions));
        for (int i = 0; i < PTC_UI_SETUP_OPTION_NOTIFICATIONS; ++i)
            review.setup_option_versions[i] = ptc_ui_setup_option_revision(i);
        review.message[0] = '\0';
        failed |= save_preview(directory, "setup", "setup-review", &review, dark);
    }
    return failed;
}

static int render_support_guide_previews(const char *directory, const PtcUiModel *baseline, bool dark)
{
    int failed = 0;
    PtcUiModel guide = *baseline;
    guide.view = PTC_UI_PARENT;
    guide.parent_page = PTC_UI_PARENT_SUPPORT;
    ptc_ui_open_support_guide(&guide);
    for (int page = 0; page < 4; ++page) {
        char name[64];
        snprintf(name, sizeof(name), "support-guide-%d", page + 1);
        failed |= save_preview(directory, "support", name, &guide, dark);
        ptc_ui_support_guide_change_page(&guide, 1);
    }
    guide.restriction_enabled_available = false;
    failed |= save_preview(directory, "support", "support-guide-unknown", &guide, dark);
    guide.restriction_enabled_available = true;
    guide.restriction_enabled = false;
    failed |= save_preview(directory, "support", "support-guide-pctl-off", &guide, dark);
    guide.restriction_enabled = true;
    guide.status_updated_at = 879;
    failed |= save_preview(directory, "support", "support-guide-stale", &guide, dark);
    return failed;
}

/* Sample an unobstructed part of the top conclusion hero banner ({40, 72, 1200, 70}).
 * This catches the stale-state regression where all cards were unknown but the hero was green. */
static int check_rules_gate_color(uint32_t color)
{
    if (preview_pixels[78 * 1280 + 1000] == resolve_color(color)) return 0;
    fprintf(stderr, "FAIL: rendered rule gate has the wrong semantic state\n");
    return 1;
}

static int check_today_detail_text(const PtcUiModel *model, bool dark, const char *note, const char *short_range)
{
    PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    PtcUiModel settled = *model;
    settled.rendered_overlay = settled.overlay;
    settled.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
    PtcUiRect prediction = ptc_ui_today_details_panel_rect(model, 2);
    PtcUiRect sleep = ptc_ui_today_details_panel_rect(model, 1);
    bool saw_short_range = short_range == NULL;
    action_trace.enabled = true;
    action_trace.count = 0;
    ptc_ui_graphics_draw(&settled, &theme);
    action_trace.enabled = false;
    char actual[420] = "";
    for (int i = 0; i < action_trace.count; ++i) {
        UiRect b = action_trace.bounds[i];
        if (short_range && b.x >= sleep.x + 24 && b.x + b.width <= sleep.x + sleep.w - 24 &&
            b.y > sleep.y + 108 && b.y + b.height <= sleep.y + sleep.h &&
            strcmp(action_trace.text[i], short_range) == 0) {
            saw_short_range = true;
        }
        if (b.x != prediction.x + 20 || b.y < prediction.y + prediction.h - 50 ||
            b.y + b.height >= prediction.y + prediction.h || b.height != 12) continue;
        size_t used = strlen(actual);
        snprintf(actual + used, sizeof(actual) - used, "%s%s", used ? " " : "", action_trace.text[i]);
    }
    char expected[420], displayed[420];
    size_t j = 0, k = 0;
    for (size_t i = 0; note[i]; ++i) if (note[i] != ' ') expected[j++] = note[i];
    for (size_t i = 0; actual[i]; ++i) if (actual[i] != ' ') displayed[k++] = actual[i];
    expected[j] = displayed[k] = '\0';
    if (!saw_short_range) {
        fprintf(stderr, "FAIL: missing full bedtime range below track: %s\n", short_range);
        return 1;
    }
    if (strcmp(displayed, expected) == 0) return 0;
    fprintf(stderr, "FAIL: today detail note dark=%d expected=[%s] actual=[%s]\n", dark, note, actual);
    return 1;
}

static int render_today_details_previews(const char *directory, const PtcUiModel *baseline, bool dark)
{
    int failed = 0;
    PtcUiModel today = *baseline;
    today.view = PTC_UI_PARENT;
    today.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
    today.home_details_preview_second = 16 * 3600;
    today.home_details_page = 0;
    today.home_details_focus = 0;
    today.dock_policy = (PtcDockPolicy){false, true, 30};
    today.dock_dirty = false; today.bedtime_dirty = false; today.eye_care_dirty = false;
    today.dock_available = today.undocked_usage_available = true;
    today.dock_status_available = today.bedtime_status_available = true;
    today.bedtime_status_enabled = true;
    today.undocked_used_minutes = 12; today.undocked_remaining_minutes = 18;
    today.dock_restriction_active = today.dock_waived_today = false;
    snprintf(today.operation_mode, sizeof(today.operation_mode), "undocked");
    today.eye_care_policy = (PtcEyeCarePolicy){true, 40, 10};
    today.eye_care_used_minutes = 25;
    snprintf(today.eye_care_phase, sizeof(today.eye_care_phase), "playing");
    today.bedtime_policy.enabled = true;
    for (int i = 0; i < 7; ++i)
        today.bedtime_policy.week[i] = (PtcBedtimeWindow){true, 21 * 60 + 30, 7 * 60};
    today.bedtime_active = today.bedtime_skipped = today.bedtime_skipped_window_available = false;
    today.bedtime_next_available = true;
    today.bedtime_next_start_day_index = today.day_index;
    today.bedtime_next_start_minute = 21 * 60 + 30;
    today.bedtime_next_end_minute = 7 * 60;
    today.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(today.day_index, 21 * 60 + 30);
    failed |= save_preview(directory, "today", "today-planning", &today, dark);
    char expected_note[384];
    if (preview_no_write) {
        snprintf(expected_note, sizeof(expected_note), ptc_ui_text(PTC_UI_T_DETAIL_SIM_FOOTER_FMT), 33u);
        failed |= check_today_detail_text(&today, dark, expected_note, NULL);
        PtcUiModel narrow = today;
        narrow.bedtime_policy.week[ptc_weekday_from_day_index(narrow.day_index)].start_minute = 23 * 60 + 55;
        failed |= check_today_detail_text(&narrow, dark, expected_note, "23:55 - 24:00");
    }
    {
        PtcUiModel variant = today;
        snprintf(variant.operation_mode, sizeof(variant.operation_mode), "docked");
        failed |= save_preview(directory, "today", "today-tv", &variant, dark);
        variant.forecast[0].mode = PTC_RULE_MODE_UNLIMITED;
        variant.current_week[ptc_weekday_from_day_index(variant.day_index)].mode = PTC_RULE_MODE_UNLIMITED;
        variant.unrestricted_today = 1;
        variant.daily_buffer_available = false;
        failed |= save_preview(directory, "today", "today-unlimited-tv", &variant, dark);
        variant = today;
        snprintf(variant.eye_care_phase, sizeof(variant.eye_care_phase), "resting");
        variant.eye_care_rest_remaining_seconds = 600; variant.eye_care_break_id = 99;
        variant.remaining_minutes = 0; variant.restricted_now = variant.blocked_today = 1;
        failed |= save_preview(directory, "today", "today-resting", &variant, dark);
        variant = today;
        variant.bedtime_skipped_window_available = true;
        variant.bedtime_skipped_window_instance_id = ptc_bedtime_window_instance_id(variant.day_index, 21 * 60 + 30);
        failed |= save_preview(directory, "today", "today-skipped", &variant, dark);
        variant = today;
        variant.recovery_active = true;
        failed |= save_preview(directory, "today", "today-recovery", &variant, dark);
        variant = today;
        variant.eye_care_policy.enabled = variant.bedtime_policy.enabled = variant.bedtime_status_enabled = false;
        variant.dock_policy.force_docked = variant.dock_policy.undocked_limit_enabled = false;
        variant.daily_buffer_minutes = 0; variant.daily_buffer_available = false;
        variant.usage_present = true; variant.usage_captured_at = variant.status_updated_at;
        variant.forecast[0].mode = PTC_RULE_MODE_UNLIMITED; variant.forecast[0].minutes = 0;
        failed |= save_preview(directory, "today", "today-policies-off", &variant, dark);
        variant.status_updated_at = 879; variant.usage_captured_at = 879;
        failed |= save_preview(directory, "today", "today-policies-off-stale", &variant, dark);
    }
    today.home_details_page = 1;
    failed |= save_preview(directory, "today", "today-rules", &today, dark);
    failed |= check_rules_gate_color(UI_SUCCESS_SOFT);
    {
        PtcUiModel variant = today;
        variant.rules_dialog_open = true;
        failed |= save_preview(directory, "today", "today-rules-explanation", &variant, dark);
        variant = today;
        variant.status_updated_at = 879;
        failed |= save_preview(directory, "today", "today-rules-stale", &variant, dark);
        failed |= check_rules_gate_color(UI_WARNING_SOFT);
        variant = today;
        variant.disable_flag_present = true;
        variant.forecast[0].mode = PTC_RULE_MODE_UNLIMITED;
        variant.current_week[ptc_weekday_from_day_index(variant.day_index)].mode = PTC_RULE_MODE_UNLIMITED;
        variant.unrestricted_today = 1;
        variant.daily_buffer_available = false;
        variant.eye_care_policy.enabled = variant.bedtime_policy.enabled = false;
        variant.dock_policy.force_docked = variant.dock_policy.undocked_limit_enabled = false;
        failed |= save_preview(directory, "today", "today-rules-control-off", &variant, dark);
        failed |= check_rules_gate_color(UI_WARNING_SOFT);
        variant = today;
        variant.home_details_page = 0;
        variant.forecast[0].mode = PTC_RULE_MODE_UNLIMITED;
        variant.current_week[ptc_weekday_from_day_index(variant.day_index)].mode = PTC_RULE_MODE_UNLIMITED;
        variant.unrestricted_today = 1;
        variant.daily_buffer_available = false;
        variant.eye_care_policy.play_minutes = variant.eye_care_policy.rest_minutes = 1;
        variant.eye_care_used_minutes = 0;
        failed |= save_preview(directory, "today", "today-planning-dense", &variant, dark);
    }

    {
        PtcUiModel history = today;
        history.usage_direct_present = true;
        history.usage_direct_days_7 = 3; history.usage_direct_days_30 = 8;
        history.usage_direct_minutes_7 = 234; history.usage_direct_minutes_30 = 901;
        history.usage_latest_available = true;
        failed |= save_preview(directory, "today", "history-mixed", &history, dark);
        history.usage_latest_available = false;
        failed |= save_preview(directory, "today", "history-read-failed", &history, dark);
        history.usage_direct_days_7 = history.usage_direct_days_30 = 0;
        history.usage_direct_minutes_7 = history.usage_direct_minutes_30 = 0;
        history.usage_summary_available = false;
        failed |= save_preview(directory, "today", "history-unknown", &history, dark);
    }
    today.home_details_data_expanded = true; today.home_details_scroll = 280;
    failed |= save_preview(directory, "today", "today-data", &today, dark);
    today.home_details_focus = 6;
    failed |= save_preview(directory, "today", "today-data-focus", &today, dark);
    today.home_details_focus = 0;
    today.view = PTC_UI_CHILD; today.home_details_scroll = 160;
    failed |= save_preview(directory, "today", "today-child-data", &today, dark);
    today.view = PTC_UI_PARENT; today.home_details_page = 0;
    today.status_updated_at = 879;
    failed |= save_preview(directory, "today", "today-stale", &today, dark);
    if (preview_no_write) failed |= check_today_detail_text(&today, dark, ptc_ui_text(PTC_UI_T_DETAIL_ESTIMATE), NULL);
    today.status_updated_at = 998;
    today.home_details_refresh_failed = true;
    failed |= save_preview(directory, "today", "today-refresh-failed", &today, dark);
    today.home_details_refresh_failed = false;
    today.daily_restriction_active = today.bedtime_active = today.dock_restriction_active = true;
    today.today_override_present = true;
    today.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 60};
    today.forecast[0].minutes = 60;
    today.forecast[0].rule_source = "today_override";
    snprintf(today.rule_source, sizeof(today.rule_source), "today_override");
    today.played_minutes = today.forecast[0].minutes;
    today.undocked_used_minutes = today.dock_policy.undocked_daily_minutes;
    today.undocked_remaining_minutes = 0;
    today.remaining_minutes = 0; today.restricted_now = today.blocked_today = 1;
    today.bedtime_start_minute = 16 * 60; today.bedtime_end_minute = 7 * 60;
    today.bedtime_policy.week[ptc_weekday_from_day_index(today.day_index)].start_minute = 16 * 60;
    today.bedtime_window_instance_id = ptc_bedtime_window_instance_id(today.day_index, 16 * 60);
    today.daily_buffer_available = false;
    snprintf(today.eye_care_phase, sizeof(today.eye_care_phase), "resting");
    today.eye_care_rest_remaining_seconds = 600; today.eye_care_break_id = 99;
    failed |= save_preview(directory, "today", "today-multiple-limits", &today, dark);
    if (preview_no_write) {
        char reasons[128];
        snprintf(reasons, sizeof(reasons), "%s / %s / %s",
                 ptc_ui_text(PTC_UI_T_DETAIL_STOP_BEDTIME), ptc_ui_text(PTC_UI_T_DETAIL_REST),
                 ptc_ui_text(PTC_UI_T_DETAIL_STOP_DAILY));
        snprintf(expected_note, sizeof(expected_note), ptc_ui_text(PTC_UI_T_DETAIL_SIM_TV_OTHER_FMT), reasons);
        failed |= check_today_detail_text(&today, dark, expected_note, NULL);
    }
    today.home_details_page = 1;
    failed |= save_preview(directory, "today", "parent-details-rules-restricted", &today, dark);
    failed |= check_rules_gate_color(UI_DANGER_SOFT);
    today = *baseline;
    today.view = PTC_UI_PARENT;
    today.overlay = PTC_UI_OVERLAY_DAY_DECISION;
    today.forecast_detail_day_offset = 0;
    failed |= save_preview(directory, "today", "date-decision-today", &today, dark);
    today.forecast_detail_day_offset = 1;
    failed |= save_preview(directory, "today", "date-decision-tomorrow", &today, dark);
    return failed;
}

static PtcUiModel school_preview(const PtcUiModel *baseline)
{
    PtcUiModel school = *baseline;
    (void)ptc_day_index_from_date(2026, 1, 1, &school.day_index);
    for (size_t i = 0; i < 7; ++i) {
        school.forecast[i].day_index = school.day_index + i;
        uint8_t weekday = ptc_weekday_from_day_index(school.forecast[i].day_index);
        school.school_status.forecast_count[i] = weekday >= 1 && weekday <= 5 ? 2 : 0;
    }
    school.school_status.available = school.school_status.enabled = true;
    school.school_status.current = (PtcScheduleWindow){
        .active = true, .start_day_index = school.day_index, .start_minute = 480, .end_minute = 720
    };
    return school;
}

static int render_all_previews(const char *directory, const PtcUiModel *baseline_ptr)
{
    PtcUiModel model;
    int failed = 0;
    const PtcUiModel baseline = *baseline_ptr;

    for (int dark = 0; dark <= 1; ++dark) {
        model = baseline;
        model.view = PTC_UI_CHILD;
        failed |= check_child_home_grid(dark);
        failed |= save_preview(directory, "child", "child", &model, dark);
        {
            PtcUiModel school = school_preview(&model);
            school.restricted_now = school.blocked_today = 1;
            school.daily_buffer_available = false;
            failed |= save_preview(directory, "child", "school-child", &school, dark);
        }
        {
            PtcUiModel claimed = model;
            claimed.daily_buffer_available = false;
            claimed.daily_buffer_claimed = true;
            failed |= save_preview(directory, "child", "child-buffer-claimed", &claimed, dark);
        }
        {
            PtcUiModel exhausted = model;
            exhausted.remaining_minutes = 0;
            exhausted.displayed_remaining_minutes = 0;
            exhausted.played_minutes = 120;
            exhausted.forecast[0].minutes = 120;
            exhausted.daily_restriction_active = true;
            exhausted.restricted_now = 1;
            exhausted.blocked_today = 1;
            exhausted.daily_buffer_available = false;
            failed |= save_preview(directory, "child", "child-exhausted", &exhausted, dark);
        }
        ptc_ui_open_home_details(&model);
        failed |= check_child_details_guide(dark);
        failed |= save_preview(directory, "child", "child-details", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        failed |= save_preview(directory, "today", "parent", &model, dark);
        {
            PtcUiModel direct = model;
            direct.usage_present = true;
            direct.usage_captured_at = direct.status_updated_at;
            direct.usage_ns = UINT64_C(4191000000000);
            direct.played_minutes_available = true;
            direct.played_minutes = 69;
            direct.remaining_minutes = direct.displayed_remaining_minutes = 110;
            direct.forecast[0].minutes = 180;
            failed |= save_preview(directory, "today", "direct-usage", &direct, dark);
            {
                PtcUiModel stale = direct;
                stale.usage_captured_at -= 121;
                failed |= save_preview(directory, "today", "direct-usage-stale", &stale, dark);
            }
            direct.remaining_minutes = direct.displayed_remaining_minutes = 0;
            direct.forecast[0].minutes = 60;
            direct.daily_restriction_active = true;
            failed |= save_preview(directory, "today", "direct-usage-overrun", &direct, dark);
            direct.overlay = PTC_UI_OVERLAY_CONFIRM;
            direct.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
            direct.draft_minutes = 15;
            direct.played_minutes = 100;
            direct.usage_ns = UINT64_C(6059000000000);
            snprintf(direct.overlay_title, sizeof(direct.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_RAPID_GRANT));
            failed |= save_preview(directory, "today", "direct-grant-overrun", &direct, dark);
            direct.forecast[0].minutes = 1435;
            direct.remaining_minutes = direct.displayed_remaining_minutes = 1334;
            failed |= save_preview(directory, "today", "direct-grant-partial", &direct, dark);
            direct.forecast[0].minutes = 1440;
            direct.remaining_minutes = direct.displayed_remaining_minutes = 1339;
            failed |= save_preview(directory, "today", "direct-grant-capped", &direct, dark);
        }
        model.today_override_present = true;
        model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 90};
        model.forecast[0].minutes = 90;
        model.forecast[0].rule_source = "today_override";
        snprintf(model.rule_source, sizeof(model.rule_source), "today_override");
        failed |= save_preview(directory, "today", "today-active", &model, dark);
        model.today_override_present = false;
        model.today_override_cleared_in_session = true;
        model.forecast[0].minutes = 120;
        model.forecast[0].rule_source = "weekly";
        snprintf(model.rule_source, sizeof(model.rule_source), "weekly");
        failed |= save_preview(directory, "today", "today-cleared", &model, dark);
        {
            PtcUiModel notice_model = baseline;
            notice_model.view = PTC_UI_PARENT;
            notice_model.parent_page = PTC_UI_PARENT_TODAY;
            notice_model.waiting = true;
            snprintf(notice_model.message, sizeof(notice_model.message), "%s", ptc_ui_text(PTC_UI_T_SYNCHRONIZING_PLEASE_WAIT));
            failed |= save_preview(directory, "today", "parent-notice-waiting", &notice_model, dark);
            notice_model = baseline;
            notice_model.view = PTC_UI_PARENT;
            notice_model.parent_page = PTC_UI_PARENT_TODAY;
            notice_model.remaining_minutes = 0;
            failed |= save_preview(directory, "today", "parent-notice-exhausted", &notice_model, dark);
            notice_model = baseline;
            notice_model.view = PTC_UI_PARENT;
            notice_model.parent_page = PTC_UI_PARENT_TODAY;
            snprintf(notice_model.result_status, sizeof(notice_model.result_status), "error");
            snprintf(notice_model.command_name, sizeof(notice_model.command_name), "%s", ptc_ui_text(PTC_UI_T_SET_TODAY_S_TOTAL_QUOTA));
            snprintf(notice_model.message, sizeof(notice_model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_TODAY_LIMIT_CHECK_AND));
            snprintf(notice_model.feedback_detail, sizeof(notice_model.feedback_detail),
                     "%s", ptc_ui_text(PTC_UI_T_DRAFT_RETAINED_REFRESH_STATUS_FIRST_OR_CHECK));
            failed |= save_preview(directory, "today", "parent-notice-failed", &notice_model, dark);
            if (!ptc_ui_open_notice_details(&notice_model)) return 1;
            failed |= save_preview(directory, "today", "parent-notice-details", &notice_model, dark);
        }
        model.today_override_cleared_in_session = false;
        model.bedtime_policy.enabled = true;
        model.bedtime_active = true;
        model.bedtime_window_instance_id = ptc_bedtime_window_instance_id(2380, 1260);
        model.bedtime_start_day_index = 2380;
        model.bedtime_start_minute = 1260;
        model.bedtime_end_minute = 420;
        snprintf(model.bedtime_source, sizeof(model.bedtime_source), "weekly");
        failed |= save_preview(directory, "today", "bedtime-current", &model, dark);
        model.bedtime_active = false;
        model.bedtime_next_available = true;
        model.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(2380, 1260);
        model.bedtime_next_start_day_index = 2380;
        model.bedtime_next_start_minute = 1260;
        model.bedtime_next_end_minute = 420;
        failed |= save_preview(directory, "today", "bedtime-tonight", &model, dark);
        model.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(2382, 1410);
        model.bedtime_next_start_day_index = 2382;
        model.bedtime_next_start_minute = 1410;
        model.bedtime_next_end_minute = 480;
        failed |= save_preview(directory, "today", "bedtime-future", &model, dark);
        model.bedtime_next_available = false;
        model.bedtime_skipped_window_available = true;
        model.bedtime_skipped_window_instance_id = ptc_bedtime_window_instance_id(2380, 1260);
        model.bedtime_skipped_start_day_index = 2380;
        model.bedtime_skipped_start_minute = 1260;
        model.bedtime_skipped_end_minute = 420;
        snprintf(model.bedtime_skipped_source, sizeof(model.bedtime_skipped_source), "weekly");
        failed |= save_preview(directory, "today", "bedtime-skipped", &model, dark);
        model.bedtime_policy.enabled = false;
        model.bedtime_skipped_window_available = false;
        failed |= save_preview(directory, "today", "bedtime-none", &model, dark);
        model = baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        ptc_ui_open_home_details(&model);
        failed |= save_preview(directory, "today", "parent-details-today", &model, dark);
        {
            PtcUiModel active_details = model;
            active_details.bedtime_policy.enabled = true;
            active_details.bedtime_active = true;
            active_details.bedtime_skipped = false;
            active_details.bedtime_start_day_index = active_details.day_index;
            active_details.bedtime_start_minute = 1260;
            active_details.bedtime_end_minute = 420;
            snprintf(active_details.bedtime_source, sizeof(active_details.bedtime_source), "weekly");
            failed |= save_preview(directory, "today", "parent-details-bedtime-active", &active_details, dark);
            active_details.home_details_page = 1;
            failed |= save_preview(directory, "today", "parent-details-rules-bedtime-active", &active_details, dark);
        }
        model.home_details_page = 1;
        failed |= save_preview(directory, "today", "parent-details-rules", &model, dark);
        failed |= render_today_details_previews(directory, &model, dark);

        ptc_ui_cancel_overlay(&model);
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.grant_hub_mode = 0;
        memset(model.qr_code, 0, sizeof(model.qr_code));
        model.redemption_history_available = true;
        model.redemption_history_count = 1;
        model.redemption_history[0] = (PtcRedemptionHistoryRecord){
            .day_index = model.day_index, .grant_minutes = 30, .effective_add_minutes = 30
        };
        failed |= save_preview(directory, "grant", "grant-entry", &model, dark);
        model.grant_hub_mode = 1;
        model.selected_index = 1;
        failed |= save_preview(directory, "grant", "grant-file-pairing", &model, dark);
        model.grant_hub_mode = 2;
        model.selected_index = 6;
        model.grant_minutes = 20;
        model.grant_max_minutes = 240;
        model.grant_has_code = false;
        failed |= save_preview(directory, "grant", "grant-empty", &model, dark);
        model.selected_index = 5;
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_GRANT_MINUTES, PTC_UI_OVERLAY_NONE,
            ptc_ui_text(PTC_UI_T_SET_CODE_DURATION), ptc_ui_text(PTC_UI_T_SELECT_A_VALID_TIER_SUPPORTED_BY_THE), 4, 1, 240, 20);
        failed |= save_preview(directory, "grant", "grant-duration-editor", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.grant_hub_mode = 2;
        model.selected_index = 6;
        model.grant_has_code = true;
        model.grant_issued_minutes = 20;
        model.grant_day_index = 2380;
        model.grant_estimate_available = true;
        model.grant_estimate_minutes = 71;
        model.grant_minutes = 240;
        snprintf(model.grant_code, sizeof(model.grant_code), "12345678");
        failed |= save_preview(directory, "grant", "grant-issued", &model, dark);
        model.played_minutes = 1430;
        model.remaining_minutes = 5;
        model.grant_estimate_minutes = 10;
        model.grant_estimate_capped = true;
        failed |= save_preview(directory, "grant", "grant-capped", &model, dark);
        model.status_updated_at = 879;
        failed |= save_preview(directory, "grant", "grant-stale", &model, dark);
        model.status_updated_at = 998;
        model.played_minutes = 69;
        model.remaining_minutes = 51;
        model.grant_estimate_minutes = 71;
        model.grant_estimate_capped = false;
        model.grant_status_refresh_failed = true;
        snprintf(model.grant_notice, sizeof(model.grant_notice), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_PLEASE_GO_BACK_AND));
        failed |= save_preview(directory, "grant", "grant-error", &model, dark);
        model.grant_status_refresh_failed = false;
        model.grant_notice[0] = '\0';
        ptc_ui_cancel_overlay(&model);
        model.view = PTC_UI_CHILD;
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_OFFLINE_CODE, PTC_UI_OVERLAY_NONE,
            ptc_ui_text(PTC_UI_T_ENTER_THE_EXTRA_TIME_CODE), ptc_ui_text(PTC_UI_T_ENTER_THE_8_DIGIT_CODE_GIVEN_TO), 8, 0, 0, 0);
        failed |= save_preview(directory, "child", "redeem-input-empty", &model, dark);
        snprintf(model.numpad_text, sizeof(model.numpad_text), "123");
        failed |= save_preview(directory, "child", "redeem-input-partial", &model, dark);
        snprintf(model.numpad_text, sizeof(model.numpad_text), "12345678");
        failed |= save_preview(directory, "child", "redeem-input", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.confirm_hold_required = false;
        model.operation = PTC_UI_OPERATION_REDEEM_OFFLINE_CODE;
        model.overlay = PTC_UI_OVERLAY_CONFIRM;
        model.code_grant_minutes = 30;
        model.code_preview_after_available = true;
        model.code_preview_after_minutes = 56;
        model.code_effective_add_minutes = 5;
        model.code_preview_capped = true;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_PLAYTIME_GRANT));
        failed |= save_preview(directory, "child", "redeem-confirm", &model, dark);
        model.confirm_hold_required = true;
        model.code_preview_after_minutes = 0;
        failed |= save_preview(directory, "child", "redeem-confirm-hold", &model, dark);
        model.confirm_hold_progress = 250;
        failed |= save_preview(directory, "child", "redeem-confirm-hold-progress", &model, dark);
        model.confirm_hold_progress = 0;
        model.code_preview_after_minutes = 56;
        model.overlay = PTC_UI_OVERLAY_CODE_RESULT;
        model.code_actual_add_available = true;
        model.code_actual_add_minutes = 5;
        model.remaining_minutes = 56;
        failed |= save_preview(directory, "child", "redeem-success-capped", &model, dark);
        model.code_actual_add_minutes = 30;
        failed |= save_preview(directory, "child", "redeem-success", &model, dark);
        model.status_updated_at = 880;
        failed |= save_preview(directory, "child", "redeem-age-120", &model, dark);
        model.status_updated_at = 879;
        failed |= save_preview(directory, "child", "redeem-old-result", &model, dark);
        model.status_updated_at = 998;
        model.code_actual_add_available = false;
        failed |= save_preview(directory, "child", "redeem-missing-record", &model, dark);
        model.code_result_pending = true;
        failed |= save_preview(directory, "child", "redeem-pending", &model, dark);
        model.code_result_pending = false;
        model.code_result_failed = true;
        snprintf(model.result_status, sizeof(model.result_status), "error");
        failed |= save_preview(directory, "child", "redeem-failed", &model, dark);
        model.error_code = 206;
        failed |= save_preview(directory, "child", "redeem-used", &model, dark);
        model.error_code = 205;
        failed |= save_preview(directory, "child", "redeem-wrong-date", &model, dark);
        model.error_code = 501;
        failed |= save_preview(directory, "child", "redeem-storage-error", &model, dark);
        model.error_code = 0;
        model.code_result_failed = false;
        snprintf(model.result_status, sizeof(model.result_status), "ok");
        model.remaining_minutes = 51;
        ptc_ui_cancel_overlay(&model);
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_MINUTES, PTC_UI_OVERLAY_NONE,
            ptc_ui_text(PTC_UI_T_SET_TODAY_S_TOTAL_QUOTA), ptc_ui_text(PTC_UI_T_THE_TOTAL_QUOTA_FOR_THE_WHOLE_DAY_3), 4, 1, 1440, 1440);
        failed |= save_preview(directory, "today", "quota-editor", &model, dark);
        model.today_limit_unlimited_draft = true;
        failed |= save_preview(directory, "today", "quota-unlimited-editor", &model, dark);
        model.today_limit_unlimited_draft = false;
        ptc_ui_cancel_overlay(&model);
        model.overlay = PTC_UI_OVERLAY_CONFIRM;
        model.confirm_hold_required = true;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_MAY_BE_RESTRICTED_IMMEDIATELY_AFTER_SETTING));
        snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_TOTAL_DAILY_QUOTA_INCLUDES_PLAYTIME_ALREADY_USED));
        failed |= save_preview(directory, "today", "confirmation", &model, dark);
        {
            PtcUiModel positive = model;
            positive.draft_minutes = 150;
            positive.confirm_hold_required = false;
            snprintf(positive.overlay_title, sizeof(positive.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_TODAY_LIMIT));
            failed |= save_preview(directory, "today", "quota-positive-confirm", &positive, dark);
            positive.quota_refresh_failed = true;
            failed |= save_preview(directory, "today", "quota-refresh-failed", &positive, dark);

            PtcUiModel quick_add = model;
            quick_add.operation = PTC_UI_OPERATION_ADD_TODAY_MINUTES;
            quick_add.draft_minutes = 30;
            quick_add.confirm_hold_required = false;
            snprintf(quick_add.overlay_title, sizeof(quick_add.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_RAPID_GRANT));
            snprintf(quick_add.overlay_body, sizeof(quick_add.overlay_body), "%s", ptc_ui_text(PTC_UI_T_VERIFY_REMAINING_TIME_BEFORE_INCREASING_TODAY_LIMIT));
            failed |= save_preview(directory, "today", "quick-add-confirm", &quick_add, dark);

            PtcUiModel unlimited = model;
            unlimited.operation = PTC_UI_OPERATION_DISABLE_TODAY_LIMIT;
            unlimited.confirm_hold_required = false;
            snprintf(unlimited.overlay_title, sizeof(unlimited.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_UNLIMITED_TODAY));
            snprintf(unlimited.overlay_body, sizeof(unlimited.overlay_body), "%s", ptc_ui_text(PTC_UI_T_NO_DAILY_PLAYTIME_LIMIT_FOR_TODAY));
            failed |= save_preview(directory, "today", "unlimited-confirm", &unlimited, dark);

            PtcUiModel unchanged = model;
            PtcEffectiveRule current = ptc_ui_plan_rule(&unchanged, PTC_UI_PLAN_SAVED);
            unchanged.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
            unchanged.draft_minutes = current.rule.minutes;
            unchanged.confirm_hold_required = false;
            snprintf(unchanged.overlay_title, sizeof(unchanged.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_TODAY_LIMIT));
            snprintf(unchanged.overlay_body, sizeof(unchanged.overlay_body), "%s", ptc_ui_text(PTC_UI_T_INPUT_MATCHES_CURRENT_LIMIT));
            failed |= save_preview(directory, "today", "quota-unchanged-confirm", &unchanged, dark);
        }
        ptc_ui_cancel_overlay(&model);
    }
    for (int dark = 0; dark <= 1; ++dark) {
        PtcRules rules;
        ptc_rules_default(&rules);
        model = baseline;
        model.view = PTC_UI_PARENT;
        memcpy(model.current_week, rules.week, sizeof(rules.week));
        memcpy(model.draft_week, rules.week, sizeof(rules.week));
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        model.bedtime_policy = model.draft_bedtime_policy = rules.bedtime;
        model.bedtime_policy.enabled = model.draft_bedtime_policy.enabled = true;
        for (int day = 0; day < 7; ++day) {
            model.bedtime_policy.week[day] = model.draft_bedtime_policy.week[day] =
                (PtcBedtimeWindow){true, 1260, 420};
            model.forecast[day] = (PtcResultForecastDay){
                .day_index = (uint16_t)(2380 + day),
                .mode = PTC_RULE_MODE_LIMIT,
                .minutes = (uint16_t)(day == 0 ? 120 : day == 1 ? 90 : 60),
                .rule_source = day == 0 ? "today_override" : day == 1 ? "scheduled_override" : "weekly"
            };
        }
        failed |= save_preview(directory, "plan", "plan-root", &model, dark);
        model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY;
        for (int slot = 0; slot < 7; ++slot)
            if (ptc_ui_weekday_for_display_slot(slot) == ptc_weekday_from_day_index(model.day_index)) model.weekly_grid_slot = slot;
        model.weekly_last_day_slot = model.weekly_grid_slot;
        model.editor_index = ptc_ui_weekday_for_display_slot(model.weekly_grid_slot);
        failed |= save_preview(directory, "plan", "plan-saved", &model, dark);
        {
            PtcUiModel confirmation = model;
            uint8_t other_day = (uint8_t)((ptc_weekday_from_day_index(confirmation.day_index) + 1) % 7);
            confirmation.draft_week[other_day].minutes = 90;
            confirmation.weekly_dirty = true;
            confirmation.operation = PTC_UI_OPERATION_SAVE_WEEKLY;
            confirmation.overlay = PTC_UI_OVERLAY_CONFIRM;
            confirmation.confirm_hold_required = false;
            snprintf(confirmation.overlay_title, sizeof(confirmation.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_TO_SAVE_WEEKLY_PLAN));
            failed |= save_preview(directory, "plan", "weekly-confirm-other-day", &confirmation, dark);
        }
        model.draft_week[ptc_weekday_from_day_index(model.day_index)].minutes = 90;
        model.weekly_dirty = true;
        failed |= save_preview(directory, "plan", "plan-draft-today", &model, dark);
        {
            PtcUiModel panel_state = model;
            panel_state.status_updated_at = 879;
            failed |= save_preview(directory, "plan", "plan-draft-unknown", &panel_state, dark);
            panel_state = model;
            panel_state.waiting = true;
            failed |= save_preview(directory, "plan", "plan-draft-waiting", &panel_state, dark);
            panel_state = model;
            panel_state.draft_week[ptc_weekday_from_day_index(panel_state.day_index)].minutes = 30;
            failed |= save_preview(directory, "plan", "plan-draft-danger", &panel_state, dark);
        }
        {
            PtcUiModel confirmation = model;
            confirmation.operation = PTC_UI_OPERATION_SAVE_WEEKLY;
            confirmation.overlay = PTC_UI_OVERLAY_CONFIRM;
            confirmation.confirm_hold_required = false;
            snprintf(confirmation.overlay_title, sizeof(confirmation.overlay_title), "%s", ptc_ui_text(PTC_UI_T_WEEKLY_PLANS_WILL_AFFECT_TODAY));
            failed |= save_preview(directory, "plan", "weekly-confirm-change", &confirmation, dark);
        }
        model.scheduled_override = (PtcScheduledOverride){true, 2380, 2386, {PTC_RULE_MODE_LIMIT, 120}};
        snprintf(model.rule_source, sizeof(model.rule_source), "scheduled_override");
        model.selected_index = 4;
        failed |= save_preview(directory, "plan", "plan-covered", &model, dark);
        {
            PtcUiModel confirmation = model;
            confirmation.operation = PTC_UI_OPERATION_SAVE_WEEKLY;
            confirmation.overlay = PTC_UI_OVERLAY_CONFIRM;
            confirmation.confirm_hold_required = false;
            snprintf(confirmation.overlay_title, sizeof(confirmation.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CONFIRM_TO_SAVE_WEEKLY_PLAN));
            failed |= save_preview(directory, "plan", "weekly-confirm-covered", &confirmation, dark);
        }
        {
            PtcUiModel confirmation = model;
            confirmation.scheduled_override.enabled = false;
            snprintf(confirmation.rule_source, sizeof(confirmation.rule_source), "weekly");
            confirmation.draft_week[ptc_weekday_from_day_index(confirmation.day_index)].minutes = 30;
            confirmation.operation = PTC_UI_OPERATION_SAVE_WEEKLY;
            confirmation.overlay = PTC_UI_OVERLAY_CONFIRM;
            confirmation.confirm_hold_required = true;
            snprintf(confirmation.overlay_title, sizeof(confirmation.overlay_title), "%s", ptc_ui_text(PTC_UI_T_WEEKLY_PLANS_WILL_AFFECT_TODAY));
            failed |= save_preview(directory, "plan", "weekly-confirm-danger", &confirmation, dark);
            confirmation.status_updated_at = 879;
            failed |= save_preview(directory, "plan", "weekly-confirm-unknown", &confirmation, dark);
        }
        model.editor_index = ptc_weekday_from_day_index(model.day_index);
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_WEEKLY_MINUTES, PTC_UI_OVERLAY_NONE,
            ptc_ui_text(PTC_UI_T_ADJUST_WEEKLY_PLAN_LIMITS), ptc_ui_text(PTC_UI_T_UPDATES_DRAFT_ON_INPUT_APPLIED_ONLY_AFTER), 4, 1, 1440, 90);
        failed |= save_preview(directory, "plan", "plan-minute-editor", &model, dark);
        ptc_ui_cancel_overlay(&model);
        {
            PtcUiModel friday_editor = model;
            if (!ptc_day_index_from_date(2026, 9, 18, &friday_editor.day_index)) return 1;
            friday_editor.scheduled_override.enabled = false;
            friday_editor.editor_index = 5;
            friday_editor.weekly_grid_slot = friday_editor.weekly_last_day_slot = 4;
            memcpy(friday_editor.draft_week, friday_editor.current_week, sizeof(friday_editor.draft_week));
            friday_editor.current_week[5] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
            friday_editor.draft_week[5] = friday_editor.current_week[5];
            snprintf(friday_editor.rule_source, sizeof(friday_editor.rule_source), "weekly");
            ptc_ui_numpad_open(&friday_editor, PTC_UI_NUMPAD_WEEKLY_MINUTES, PTC_UI_OVERLAY_NONE,
                ptc_ui_text(PTC_UI_T_SET_FRIDAY_LIMIT), ptc_ui_text(PTC_UI_T_UPDATES_DRAFT_ON_INPUT_APPLIED_ONLY_AFTER), 4, 1, 1440, 90);
            failed |= save_preview(directory, "plan", "weekly-friday-duration-editor", &friday_editor, dark);
        }
        snprintf(model.result_status, sizeof(model.result_status), "error");
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_FAILED_TO_SAVE_PLAN_CHANGES_RETAINED_CHECK));
        model.error_code = 501;
        failed |= save_preview(directory, "plan", "plan-failed", &model, dark);
        model.error_code = 0;
        snprintf(model.result_status, sizeof(model.result_status), "ok");
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SAVED_PLAN_LOADED));
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY;
        model.calendar_builtin = true;
        model.holiday_rule = model.draft_holiday_rule = rules.holiday_rule;
        model.makeup_workday_rule = model.draft_makeup_workday_rule = rules.makeup_workday_rule;
        model.draft_holiday_enabled = true;
        model.holiday_dirty = true;
        model.selected_index = 1;
        failed |= save_preview(directory, "plan", "holiday-draft", &model, dark);
        {
            PtcUiModel panel_state = model;
            panel_state.waiting = true;
            failed |= save_preview(directory, "plan", "holiday-waiting", &panel_state, dark);
            panel_state = model;
            snprintf(panel_state.result_status, sizeof(panel_state.result_status), "error");
            snprintf(panel_state.message, sizeof(panel_state.message), "%s", ptc_ui_text(PTC_UI_T_SAVE_FAILED_DRAFT_RETAINED_CHECK_AND_RETRY));
            panel_state.error_code = 501;
            failed |= save_preview(directory, "plan", "holiday-failed", &panel_state, dark);
        }
        {
            PtcUiModel makeup_editor = model;
            if (!ptc_day_index_from_date(2026, 9, 20, &makeup_editor.day_index)) return 1;
            makeup_editor.holiday_enabled = makeup_editor.draft_holiday_enabled = true;
            makeup_editor.holiday_rule = makeup_editor.draft_holiday_rule;
            makeup_editor.makeup_workday_rule = makeup_editor.draft_makeup_workday_rule;
            makeup_editor.current_week[ptc_weekday_from_day_index(makeup_editor.day_index)] =
                (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
            makeup_editor.draft_week[ptc_weekday_from_day_index(makeup_editor.day_index)] =
                makeup_editor.current_week[ptc_weekday_from_day_index(makeup_editor.day_index)];
            ptc_ui_numpad_open(&makeup_editor, PTC_UI_NUMPAD_MAKEUP_MINUTES, PTC_UI_OVERLAY_NONE,
                ptc_ui_text(PTC_UI_T_SET_THE_AMOUNT_OF_REST_WORK_DAYS), ptc_ui_text(PTC_UI_T_UPDATES_DRAFT_ON_INPUT_APPLIED_ONLY_AFTER), 4, 1, 1440, 75);
            failed |= save_preview(directory, "plan", "holiday-makeup-duration-editor", &makeup_editor, dark);
        }
        {
            PtcUiModel confirmation = model;
            if (!ptc_day_index_from_date(2026, 1, 1, &confirmation.day_index)) return 1;
            confirmation.scheduled_override.enabled = false;
            confirmation.holiday_enabled = false;
            confirmation.draft_holiday_enabled = true;
            confirmation.current_week[ptc_weekday_from_day_index(confirmation.day_index)] =
                (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
            confirmation.draft_week[ptc_weekday_from_day_index(confirmation.day_index)] =
                confirmation.current_week[ptc_weekday_from_day_index(confirmation.day_index)];
            confirmation.operation = PTC_UI_OPERATION_SAVE_HOLIDAY;
            confirmation.overlay = PTC_UI_OVERLAY_CONFIRM;
            confirmation.confirm_hold_required = false;
            snprintf(confirmation.overlay_title, sizeof(confirmation.overlay_title),
                     "%s", ptc_ui_text(PTC_UI_T_NATIONAL_HOLIDAY_SETTING_WILL_AFFECT_TODAY));
            failed |= save_preview(directory, "plan", "holiday-confirm", &confirmation, dark);
        }
        model.disable_flag_present = true;
        failed |= save_preview(directory, "plan", "holiday-disabled", &model, dark);
        model.disable_flag_present = false;
        model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
        model.bedtime_editor_day = 1;
        model.draft_bedtime_policy.enabled = true;
        model.draft_bedtime_policy.week[1] = (PtcBedtimeWindow){true, 1327, 420};
        model.bedtime_dirty = true;
        for (int section = PTC_UI_BEDTIME_WEEKLY; section <= PTC_UI_BEDTIME_SCHEDULED; ++section) {
            char name[48];
            model.bedtime_section = (PtcUiBedtimeSection)section;
            model.selected_index = 0;
            snprintf(name, sizeof(name), "bedtime-section-%d", section);
            failed |= save_preview(directory, "plan", name, &model, dark);
        }
        {
            PtcUiModel school = school_preview(&model);
            school.bedtime_section = PTC_UI_BEDTIME_SCHOOL;
            school.bedtime_dirty = false;
            school.bedtime_policy.enabled = true;
            for (int day = 0; day < 7; ++day)
                school.bedtime_policy.week[day] = (PtcBedtimeWindow){true, 1320, 420};
            school.school_editor_day = ptc_weekday_from_day_index(school.day_index);
            school.selected_index = PTC_UI_SCHOOL_ENABLE;
            school.draft_school_policy.enabled = true;
            for (int day = 1; day <= 5; ++day)
                school.draft_school_policy.week[day] = (PtcSchoolDay){2, {{480, 720}, {840, 1020}}};
            failed |= save_preview(directory, "plan", "school-week", &school, dark);
            school.draft_school_policy.date_mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
            school.draft_school_policy.date_start = school.day_index + 4;
            school.draft_school_policy.date_end = school.day_index + 6;
            school.draft_school_policy.date_windows = (PtcSchoolDay){1, {{540, 690}}};
            school.school_edit_date = school.school_dirty = true;
            school.selected_index = PTC_UI_SCHOOL_DATE_MODE;
            failed |= save_preview(directory, "plan", "school-date", &school, dark);
            school.overlay = PTC_UI_OVERLAY_BEDTIME_LEAVE;
            school.bedtime_switch_pending = true;
            snprintf(school.overlay_title, sizeof(school.overlay_title),
                ptc_ui_text(PTC_UI_T_SAVE_S_DRAFT_BEFORE_SWITCHING), ptc_ui_text(PTC_UI_T_SCHOOL_TITLE));
            snprintf(school.overlay_body, sizeof(school.overlay_body), "%s",
                ptc_ui_text(PTC_UI_T_SAVE_AND_SWITCH_ABANDON_AND_SWITCH_OR));
            failed |= save_preview(directory, "plan", "school-leave", &school, dark);
        }
        {
            PtcUiModel pending_off = model;
            pending_off.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
            pending_off.draft_bedtime_policy.enabled = false;
            pending_off.bedtime_dirty = true;
            failed |= save_preview(directory, "plan", "bedtime-master-pending-off", &pending_off, dark);
        }
        {
            PtcUiModel danger = model;
            int64_t preview_now = ptc_ui_render_now();
            uint16_t preview_minute = ptc_ui_render_minute_of_day(preview_now);
            PtcBedtimeWindow danger_window = {true, 1260, 600};
            /* Keep the preview inside a valid bedtime window at any build time. */
            if (preview_minute >= 600 && preview_minute < 1260)
                danger_window = (PtcBedtimeWindow){true, (uint16_t)(preview_minute - 1), 480};
            danger.draft_bedtime_policy.enabled = true;
            danger.draft_bedtime_policy.calendar_enabled = false;
            danger.draft_bedtime_policy.scheduled_override.present = false;
            for (int day = 0; day < 7; ++day)
                danger.draft_bedtime_policy.week[day] = danger_window;
            danger.bedtime_dirty = true;
            danger.bedtime_section = PTC_UI_BEDTIME_WEEKLY;
            danger.selected_index = 10;
            danger.status_loaded = true;
            danger.status_updated_at = (int64_t)preview_now;
            danger.bedtime_active = false;
            danger.bedtime_skipped = false;
            if (ptc_ui_bedtime_save_impact(&danger, preview_minute, (int64_t)preview_now) !=
                PTC_UI_BEDTIME_IMPACT_RESTRICT) return 1;
            failed |= save_preview(directory, "plan", "bedtime-save-danger", &danger, dark);
            danger.overlay = PTC_UI_OVERLAY_CONFIRM;
            danger.operation = PTC_UI_OPERATION_SAVE_BEDTIME;
            danger.confirm_hold_required = true;
            danger.overlay_selection = 1;
            snprintf(danger.overlay_title, sizeof(danger.overlay_title), "%s", ptc_ui_text(PTC_UI_T_ENTER_BEDTIME_RESTRICTION_NOW));
            snprintf(danger.overlay_body, sizeof(danger.overlay_body),
                "%s", ptc_ui_text(PTC_UI_T_THE_CURRENT_TIME_IS_INSIDE_THE_BEDTIME));
            failed |= save_preview(directory, "plan", "bedtime-save-danger-confirm", &danger, dark);
        }
        snprintf(model.result_status, sizeof(model.result_status), "error");
        snprintf(model.command_name, sizeof(model.command_name), "%s", ptc_ui_text(PTC_UI_T_SAVE_BEDTIME_SCHEDULE));
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SAVE_FAILED_DRAFT_RETAINED_CHECK_AND_RETRY));
        model.error_code = 501;
        failed |= save_preview(directory, "plan", "bedtime-feedback-error", &model, dark);
        model.error_code = 0;
        snprintf(model.result_status, sizeof(model.result_status), "ok");
        snprintf(model.command_name, sizeof(model.command_name), "%s", ptc_ui_text(PTC_UI_T_REFRESH_STATUS));
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SAVED_PLAN_LOADED));
        model.overlay = PTC_UI_OVERLAY_BEDTIME_WINDOW;
        model.bedtime_editor_day = 1;
        model.overlay_selection = 1;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_EDIT_WEEKLY_BEDTIME_WINDOWS));
        snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_SET_THE_NO_PLAY_PERIOD_FROM_THAT));
        failed |= save_preview(directory, "plan", "bedtime-window-input", &model, dark);
        model.overlay = PTC_UI_OVERLAY_BEDTIME_SPECIAL;
        model.bedtime_special_kind = 2;
        model.overlay_selection = 0;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_EDIT_SPECIFIC_DATE_BEDTIME_RULES));
        snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_SELECT_INHERIT_CLOSE_OR_CUSTOM_CUSTOM_WINDOWS));
        model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_INHERIT;
        failed |= save_preview(directory, "plan", "bedtime-special-inherit", &model, dark);
        model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_DISABLED;
        failed |= save_preview(directory, "plan", "bedtime-special-closed", &model, dark);
        model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
        model.draft_bedtime_policy.scheduled_override.rule.window = (PtcBedtimeWindow){true, 1350, 450};
        model.overlay_selection = 1;
        failed |= save_preview(directory, "plan", "bedtime-special-custom", &model, dark);
        model.overlay = PTC_UI_OVERLAY_BEDTIME_WINDOW;
        model.overlay_selection = 1;
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_BEDTIME_TIME, PTC_UI_OVERLAY_BEDTIME_WINDOW,
            ptc_ui_text(PTC_UI_T_SET_BEDTIME_START_TIME), ptc_ui_text(PTC_UI_T_SELECT_HOURS_OR_MINUTES_ADJUST_THE_RIGHT), 4, 0, 1439, 1327);
        failed |= save_preview(directory, "plan", "bedtime-time-editor", &model, dark);
        ptc_ui_cancel_overlay(&model);
        ptc_ui_cancel_overlay(&model);
        {
            PtcUiModel autonomy = baseline;
            autonomy.view = PTC_UI_PARENT;
            autonomy.overlay = PTC_UI_OVERLAY_AUTONOMY;
            autonomy.overlay_selection = 2;
            autonomy.draft_autonomy_policy.daily_buffer_minutes = 10;
            snprintf(autonomy.overlay_title, sizeof(autonomy.overlay_title), "%s", ptc_ui_text(PTC_UI_T_TODAY_S_INDEPENDENT_BUFFERING));
            snprintf(autonomy.overlay_body, sizeof(autonomy.overlay_body),
                     "%s", ptc_ui_text(PTC_UI_T_CHILD_CAN_CLAIM_ONCE_DAILY_ON_LIMITED));
            failed |= save_preview(directory, "plan", "autonomy-policy", &autonomy, dark);
        }
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        model.draft_scheduled_override = model.scheduled_override;
        model.draft_scheduled_override.rule.minutes = 90;
        model.overlay = PTC_UI_OVERLAY_SCHEDULED;
        model.overlay_selection = 1;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_SPECIFIED_DATE_QUOTA));
        snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_SCHEDULE_DAILY_LIMITS_FOR_A_DATE_RANGE));
        failed |= save_preview(directory, "plan", "scheduled-draft", &model, dark);
        ptc_ui_numpad_open(&model, PTC_UI_NUMPAD_SCHEDULED_MINUTES, PTC_UI_OVERLAY_SCHEDULED,
            ptc_ui_text(PTC_UI_T_SET_THE_QUOTA_FOR_THE_SPECIFIED_DATE), ptc_ui_text(PTC_UI_T_ENTER_HOURS_AND_MINUTES_SEPARATELY), 4, 1, 1440, 90);
        failed |= save_preview(directory, "plan", "scheduled-duration-editor", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.draft_scheduled_override.end_day_index = 2745;
        model.draft_scheduled_override.rule.mode = PTC_RULE_MODE_UNLIMITED;
        failed |= save_preview(directory, "plan", "scheduled-long", &model, dark);
        ptc_ui_cancel_overlay(&model);
        failed |= save_preview(directory, "plan", "scheduled-leave", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.error_code = 501;
        snprintf(model.result_status, sizeof(model.result_status), "error");
        failed |= save_preview(directory, "plan", "scheduled-failed", &model, dark);
        model = baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.selected_index = 3;
        failed |= save_preview(directory, "settings", "settings-root", &model, dark);
        {
            PtcUiModel settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_PIN;
            snprintf(settings_dlg.pin_title, sizeof(settings_dlg.pin_title), "%s", ptc_ui_text(PTC_UI_T_CHANGE_PIN));
            snprintf(settings_dlg.pin_guide, sizeof(settings_dlg.pin_guide), "%s", ptc_ui_text(PTC_UI_T_CONTINUE_CURRENT_OPERATION_AFTER_VERIFICATION));
            snprintf(settings_dlg.pin_text, sizeof(settings_dlg.pin_text), "1234");
            failed |= save_preview(directory, "settings", "settings-pin", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_THEME;
            settings_dlg.overlay_selection = 3;
            /* 单选草稿：模式与风格各有一项选中；预览按已保存状态绘制，不显示待保存提示。 */
            settings_dlg.theme_draft_valid = true;
            settings_dlg.theme_draft_preference = dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT;
            settings_dlg.theme_draft_style = PTC_UI_THEME_STYLE_SLATE;
            settings_dlg.theme_saved_preference = settings_dlg.theme_draft_preference;
            settings_dlg.theme_saved_style = settings_dlg.theme_draft_style;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_APPEARANCE_THEME));
            failed |= save_preview(directory, "settings", "settings-theme", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_LANGUAGE;
            settings_dlg.overlay_selection = 0;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_UI_LANGUAGE));
            failed |= save_preview(directory, "settings", "settings-language", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
            settings_dlg.reason_notifications_enabled = true;
            settings_dlg.reason_overlay_installed = true;
            settings_dlg.reason_external_notifications = 0;
            snprintf(settings_dlg.reason_overlay_shortcut, sizeof(settings_dlg.reason_overlay_shortcut), "L＋↓");
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_ALERT_PREFERENCES));
            snprintf(settings_dlg.overlay_body, sizeof(settings_dlg.overlay_body), "%s", ptc_ui_text(PTC_UI_T_REASON_NOTICE_EXPERIMENT));
            failed |= save_preview(directory, "settings", "settings-notifications", &settings_dlg, dark);
            settings_dlg.reason_external_notifications = 1;
            settings_dlg.reason_detail_ready = true;
            failed |= save_preview(directory, "settings", "settings-notifications-ready", &settings_dlg, dark);
            settings_dlg.reason_notifications_enabled = false;
            failed |= save_preview(directory, "settings", "settings-notifications-off", &settings_dlg, dark);
            settings_dlg.reason_notifications_enabled = true;
            settings_dlg.reason_detail_ready = true;
            settings_dlg.notification_preview = 1;
            settings_dlg.overlay_selection = PTC_UI_NOTIFICATION_TEST;
            snprintf(settings_dlg.reason_test_message, sizeof(settings_dlg.reason_test_message), "%s",
                ptc_ui_text(PTC_UI_T_NOTICE_TEST_SENT));
            failed |= save_preview(directory, "settings", "settings-notifications-test-sent", &settings_dlg, dark);
            settings_dlg.reason_detail_ready = false;
            snprintf(settings_dlg.reason_test_message, sizeof(settings_dlg.reason_test_message), "%s",
                ptc_ui_text(PTC_UI_T_NOTICE_TEST_FAILED));
            failed |= save_preview(directory, "settings", "settings-notifications-test-failed", &settings_dlg, dark);
            settings_dlg.notification_preview = 0;
            settings_dlg.overlay_selection = PTC_UI_NOTIFICATION_TOGGLE;
            settings_dlg.reason_test_message[0] = '\0';
            settings_dlg.reason_external_notifications = -1;
            settings_dlg.reason_overlay_installed = false;
            settings_dlg.reason_overlay_shortcut[0] = '\0';
            failed |= save_preview(directory, "settings", "settings-notifications-unknown", &settings_dlg, dark);
            settings_dlg.notification_preview = 1;
            failed |= save_preview(directory, "settings", "settings-notifications-short", &settings_dlg, dark);
            settings_dlg.notification_preview = 0;
            settings_dlg.reason_overlay_installed = settings_dlg.reason_preload_supported = true;
            settings_dlg.reason_external_notifications = 1;
            snprintf(settings_dlg.reason_manager_label, sizeof(settings_dlg.reason_manager_label), "Ultrahand");
            failed |= save_preview(directory, "settings", "settings-notifications-no-shortcut", &settings_dlg, dark);
            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_SHORTCUT_MANAGER;
            settings_dlg.setup_shortcut_index = 0;
            settings_dlg.shortcut_draft_enabled = true;
            settings_dlg.shortcut_draft_show_hint = true;
            snprintf(settings_dlg.shortcut_draft_label, sizeof(settings_dlg.shortcut_draft_label), "Minus");
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_PARENT_SHORTCUT));
            failed |= save_preview(directory, "settings", "settings-shortcut", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_ALBUM_MANAGER;
            settings_dlg.album_restriction_state = 1;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_HOMEBREW_ACCESS));
            failed |= save_preview(directory, "settings", "settings-album", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
            settings_dlg.activity_overlay_tab = 0;
            settings_dlg.usage_history_range = 0;
            settings_dlg.usage_history_selected_offset = 0;
            settings_dlg.usage_history_today = 2380;
            settings_dlg.usage_history_available = true;
            {
                static const uint16_t sample_mins[7] = {65, 45, 80, 0, 50, 95, 70};
                for (int age = 0; age < 7; ++age) {
                    settings_dlg.usage_days[age].day_index = (uint16_t)(2380 - age);
                    settings_dlg.usage_days[age].total_known = (age != 3);
                    settings_dlg.usage_days[age].direct_source = true;
                    settings_dlg.usage_days[age].total_minutes = sample_mins[age];
                }
                settings_dlg.usage_days[0].timeline_available = true;
                settings_dlg.usage_days[0].unattributed_seconds = 180;
                settings_dlg.usage_days[0].slot_seconds[20] = 900;
                settings_dlg.usage_days[0].slot_seconds[21] = 1500;
                settings_dlg.usage_days[0].slot_seconds[32] = 1200;
                settings_dlg.usage_days[0].slot_seconds[33] = 1800;
                settings_dlg.usage_days[0].slot_seconds[45] = 600;
            }
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITY_RECORD));
            failed |= save_preview(directory, "settings", "settings-usage", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
            settings_dlg.activity_overlay_tab = 1;
            settings_dlg.activity_history_available = true;
            settings_dlg.activity_history_count = 3;
            settings_dlg.activity_history[0] = (PtcActivityHistoryRecord){.occurred_at = 998, .day_index = 2380, .action = "today_limit", .minutes = 120, .effective_minutes = 120};
            settings_dlg.activity_history[1] = (PtcActivityHistoryRecord){.occurred_at = 950, .day_index = 2380, .action = "offline_grant", .minutes = 30, .effective_minutes = 30};
            settings_dlg.activity_history[2] = (PtcActivityHistoryRecord){.occurred_at = 900, .day_index = 2380, .action = "today_unlimited", .minutes = 0, .effective_minutes = 0};
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_FAMILY_ACTIVITIES));
            failed |= save_preview(directory, "settings", "settings-activity", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_REDEMPTION_HISTORY;
            settings_dlg.redemption_history_available = true;
            settings_dlg.redemption_history_count = 2;
            settings_dlg.redemption_history[0] = (PtcRedemptionHistoryRecord){.redeemed_at = 998, .day_index = 2380, .token_version = 1, .grant_minutes = 30, .effective_add_minutes = 30, .remaining_after_available = true, .remaining_after_minutes = 60};
            settings_dlg.redemption_history[1] = (PtcRedemptionHistoryRecord){.redeemed_at = 950, .day_index = 2379, .token_version = 1, .grant_minutes = 60, .effective_add_minutes = 45, .remaining_after_available = true, .remaining_after_minutes = 45};
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_USAGE_HISTORY));
            failed |= save_preview(directory, "settings", "settings-redemption", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_GRANT_MANAGER;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_GRANT_SETTINGS));
            failed |= save_preview(directory, "settings", "grant-manager", &settings_dlg, dark);

            settings_dlg = model;
            settings_dlg.overlay = PTC_UI_OVERLAY_SOFTWARE_INFO;
            snprintf(settings_dlg.software_version, sizeof(settings_dlg.software_version), "v0.9.0");
            snprintf(settings_dlg.app_release_id, sizeof(settings_dlg.app_release_id), "playwise-nro-release");
            snprintf(settings_dlg.backend_release_id, sizeof(settings_dlg.backend_release_id), "playwise-sysmodule-release");
            snprintf(settings_dlg.repository_url, sizeof(settings_dlg.repository_url), "https://github.com/selfuppen/NX-PlayWise");
            snprintf(settings_dlg.gitee_repository_url, sizeof(settings_dlg.gitee_repository_url), "https://gitee.com/selfuppen/nx-playwise");
            settings_dlg.software_info_repo_source = (ptc_ui_language_get_resolved() == PTC_UI_LANGUAGE_ENGLISH) ? 0 : 1;
            snprintf(settings_dlg.pwa_url, sizeof(settings_dlg.pwa_url), "https://selfuppen.github.io/NX-PlayWise/");
            settings_dlg.hot_reload_status = PTC_UI_HOT_RELOAD_CURRENT;
            settings_dlg.update_check_on_startup = true;
            settings_dlg.update_status = PTC_UPDATE_CURRENT;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_SOFTWARE_INFO));
            failed |= save_preview(directory, "support", "settings-software-info", &settings_dlg, dark);
            settings_dlg.overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
            settings_dlg.update_check_on_startup = true;
            settings_dlg.update_status = 3;
            snprintf(settings_dlg.update_installed_version, sizeof(settings_dlg.update_installed_version), "3.1.2-alpha");
            snprintf(settings_dlg.update_version, sizeof(settings_dlg.update_version), "3.2.0-beta.10");
            settings_dlg.update_size_kib = 3715;
            settings_dlg.update_source = 1;
            snprintf(settings_dlg.update_notes, sizeof(settings_dlg.update_notes), "%s", ptc_ui_text(PTC_UI_T_UPDATE_TRUST));
            failed |= save_preview(directory, "support", "settings-online-update", &settings_dlg, dark);
            settings_dlg.update_repo_qr_open = true;
            failed |= save_preview(directory, "support", "settings-update-repo-qr", &settings_dlg, dark);
            settings_dlg.update_repo_qr_open = false;
            settings_dlg.update_requires_reboot = true;
            failed |= save_preview(directory, "support", "settings-online-update-reboot", &settings_dlg, dark);
            settings_dlg.update_requires_reboot = false;
            {
                PtcUiModel upg_dlg = settings_dlg;
                upg_dlg.overlay = PTC_UI_OVERLAY_UPGRADE_FLOW;
                upg_dlg.upgrade_flow_stage = PTC_UI_UPGRADE_FLOW_DONE;
                upg_dlg.upgrade_flow_from_hot_reload = true;
                upg_dlg.hot_reload_capture_restart = false;
                upg_dlg.update_requires_reboot = true;
                upg_dlg.update_overlay_changed = false;
                upg_dlg.upgrade_flow_detail[0] = '\0';
                failed |= save_preview(directory, "support", "settings-upgrade-flow-done-reboot", &upg_dlg, dark);
            }
            settings_dlg.update_notes_open = true;
            settings_dlg.update_notes[0] = '\0';
            for (int note = 0; note < 28; ++note) {
                const char *line = ptc_ui_text(PTC_UI_T_UPDATE_TRUST);
                size_t n = strlen(settings_dlg.update_notes), length = strlen(line);
                if (n + length + 2 >= sizeof(settings_dlg.update_notes)) break;
                memcpy(settings_dlg.update_notes + n, line, length);
                settings_dlg.update_notes[n + length] = '\n'; settings_dlg.update_notes[n + length + 1] = '\0';
            }
            failed |= save_preview(directory, "support", "settings-online-update-notes", &settings_dlg, dark);
            settings_dlg.update_notes_page = 1;
            failed |= save_preview(directory, "support", "settings-online-update-notes-next", &settings_dlg, dark);
            settings_dlg.update_notes_open = false;
            snprintf(settings_dlg.update_notes, sizeof(settings_dlg.update_notes), "%s", ptc_ui_text(PTC_UI_T_UPDATE_TRUST));
            settings_dlg.update_busy = true; settings_dlg.update_status = 6; settings_dlg.update_received_kib = 2048;
            failed |= save_preview(directory, "support", "settings-online-update-downloading", &settings_dlg, dark);
            settings_dlg.update_busy = false; settings_dlg.update_status = 14;
            failed |= save_preview(directory, "support", "settings-online-update-recovery", &settings_dlg, dark);
            settings_dlg.update_busy = true;
            settings_dlg.update_status = PTC_UPDATE_INSTALLING;
            settings_dlg.update_progress_stage = 3;
            settings_dlg.update_progress_step = 7;
            settings_dlg.update_progress_total = 13;
            failed |= save_preview(directory, "support", "settings-online-update-installing", &settings_dlg, dark);
            settings_dlg.update_status = PTC_UPDATE_RECOVERING;
            settings_dlg.update_progress_stage = 4;
            settings_dlg.update_progress_step = 5;
            settings_dlg.update_progress_total = 13;
            failed |= save_preview(directory, "support", "settings-online-update-recovering", &settings_dlg, dark);
            settings_dlg.update_busy = false;
            settings_dlg.overlay = PTC_UI_OVERLAY_UPDATE_BACKUPS;
            settings_dlg.update_backup_count = 2;
            snprintf(settings_dlg.update_backup_labels[0], sizeof(settings_dlg.update_backup_labels[0]), "2026-10-28 12:00 / %s\nplaywise-3.1.2-alpha+0123456789ab", ptc_ui_text(PTC_UI_T_UPDATE_BACKUP_VERIFIED));
            snprintf(settings_dlg.update_backup_labels[1], sizeof(settings_dlg.update_backup_labels[1]), "2026-10-27 12:00 / %s\nplaywise-3.1.1-beta.1+abcdef012345", ptc_ui_text(PTC_UI_T_UPDATE_BACKUP_VERIFIED));
            failed |= save_preview(directory, "support", "settings-update-backups", &settings_dlg, dark);
            settings_dlg.overlay = PTC_UI_OVERLAY_SOFTWARE_INFO;
            settings_dlg.hot_reload_status = PTC_UI_HOT_RELOAD_PENDING;
            settings_dlg.hot_reload_capture_restart = true;
            snprintf(settings_dlg.backend_release_id, sizeof(settings_dlg.backend_release_id), "%s", settings_dlg.app_release_id);
            snprintf(settings_dlg.hot_reload_detail, sizeof(settings_dlg.hot_reload_detail), "%s", ptc_ui_text(PTC_UI_T_CAPTURE_RESTART_READY));
            failed |= save_preview(directory, "settings", "settings-capture-restart", &settings_dlg, dark);
            settings_dlg.overlay = PTC_UI_OVERLAY_CONFIRM;
            settings_dlg.operation = PTC_UI_OPERATION_HOT_RELOAD;
            settings_dlg.overlay_selection = 1;
            snprintf(settings_dlg.overlay_title, sizeof(settings_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_CAPTURE_RESTART_TITLE));
            snprintf(settings_dlg.overlay_body, sizeof(settings_dlg.overlay_body), "%s", ptc_ui_text(PTC_UI_T_CAPTURE_RESTART_BODY));
            failed |= save_preview(directory, "settings", "settings-capture-restart-confirm", &settings_dlg, dark);
        }
        model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.selected_index = 4;
        failed |= save_preview(directory, "support", "support-healthy", &model, dark);
        failed |= render_support_guide_previews(directory, &model, dark);
        snprintf(model.setup_phase, sizeof(model.setup_phase), "pending");
        failed |= save_preview(directory, "support", "support-incomplete", &model, dark);
        snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
        model.disable_flag_present = true;
        model.selected_index = 0;
        failed |= save_preview(directory, "support", "support-disabled", &model, dark);
        snprintf(model.setup_phase, sizeof(model.setup_phase), "failed");
        model.selected_index = 1;
        model.recent_events_available = true;
        model.recent_event_count = 3;
        for (int i = 0; i < 3; ++i) {
            snprintf(model.recent_events[i], sizeof(model.recent_events[i]), "%s", ptc_ui_text(PTC_UI_T_RULE_SAVE_INCOMPLETE_PLEASE_VIEW_DETAILS));
            model.recent_event_timestamps[i] = 998;
        }
        failed |= save_preview(directory, "support", "support-failed", &model, dark);
        {
            PtcUiModel support_dlg = model;
            support_dlg.overlay = PTC_UI_OVERLAY_SUPPORT_EVENT;
            snprintf(support_dlg.overlay_title, sizeof(support_dlg.overlay_title), "%s", ptc_ui_text(PTC_UI_T_SUPPORT_EVENT_DETAILS));
            failed |= save_preview(directory, "support", "support-event-details", &support_dlg, dark);
        }
        model.waiting = true;
        failed |= save_preview(directory, "support", "support-waiting", &model, dark);
        failed |= render_setup_previews(directory, &baseline, dark);
    }
    model = baseline;
    model.view = PTC_UI_CHILD;
    model.remaining_minutes = 0;
    model.temporary_unlocked_available = model.temporary_unlocked = true;
    snprintf(model.result_status, sizeof(model.result_status), "error");
    snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_INCOMPLETE_PLEASE_WAIT_FOR_STATUS_SYNCHRONIZATION));
    snprintf(model.feedback_detail, sizeof(model.feedback_detail), "%s", ptc_ui_text(PTC_UI_T_DO_NOT_SUBMIT_REPEATEDLY_REFRESH_AND_DIAGNOSTICS));
    failed |= save_preview(directory, "child", "child-error", &model, false);
    failed |= save_preview(directory, "child", "child-error", &model, true);
    failed |= render_visual_matrix(directory, &baseline);
    return failed;
}

static int render_eye_care_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark <= 1; ++dark) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        model.eye_care_policy.enabled = true;
        model.eye_care_policy.play_minutes = 40;
        model.eye_care_policy.rest_minutes = 10;
        model.eye_care_used_minutes = 12;
        snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "playing");
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE;
        model.draft_eye_care_policy = model.eye_care_policy;
        model.eye_care_field_focus = 0;
        failed |= save_preview(directory, "plan", "eye-care-switch-on", &model, dark);
        {
            PtcUiModel off = model;
            off.eye_care_policy.enabled = false;
            off.draft_eye_care_policy.enabled = false;
            snprintf(off.eye_care_phase, sizeof(off.eye_care_phase), "off");
            failed |= save_preview(directory, "plan", "eye-care-switch-off", &off, dark);
        }
        model.parent_page = PTC_UI_PARENT_TODAY;
        if (!ptc_ui_open_home_details(&model)) return 1;
        failed |= save_preview(directory, "today", "parent-details-eye-care-playing", &model, dark);
        ptc_ui_cancel_overlay(&model);
        snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "resting");
        model.eye_care_break_id = 123;
        model.eye_care_rest_remaining_seconds = 94;
        model.blocked_today = 1;
        model.restricted_now = 1;
        model.remaining_available = true;
        model.remaining_minutes = 0;
        model.daily_restriction_active = false;
        failed |= save_preview(directory, "today", "eye-care-resting", &model, dark);
        {
            PtcUiModel protected = model;
            protected.disable_flag_present = true;
            protected.eye_care_rest_remaining_seconds = 0;
            protected.selected_index = 6;
            failed |= save_preview(directory, "today", "eye-care-protected-expired", &protected, dark);
        }
        {
            PtcUiModel editor = model;
            editor.parent_page = PTC_UI_PARENT_PLAN;
            editor.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE;
            editor.eye_care_field_focus = 4;
            failed |= save_preview(directory, "plan", "eye-care-skip", &editor, dark);
        }
        if (!ptc_ui_open_home_details(&model)) return 1;
        failed |= save_preview(directory, "today", "parent-details-eye-care-resting", &model, dark);
    }
    return failed;
}


static int render_dock_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_DOCK;
        model.dock_available = model.dock_supported_available = model.dock_supported = true;
        model.undocked_usage_available = true;
        model.dock_policy.undocked_limit_enabled = true;
        model.dock_policy.undocked_daily_minutes = 30;
        model.draft_dock_policy = model.dock_policy;
        model.undocked_used_minutes = 12;
        model.undocked_remaining_minutes = 18;
        snprintf(model.operation_mode, sizeof(model.operation_mode), "undocked");
        failed |= save_preview(directory, "plan", "dock-policy", &model, dark);
        model.view = PTC_UI_CHILD;
        failed |= save_preview(directory, "child", "dock-handheld", &model, dark);
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        model.selected_index = 7;
        failed |= save_preview(directory, "today", "dock-today-waiver", &model, dark);
        {
            const char *names[] = {"today-status-eye", "today-status-bedtime", "today-status-tv"};
            for (int i = 8; i <= 10; ++i) {
                PtcUiModel shortcut = model;
                shortcut.selected_index = i;
                failed |= save_preview(directory, "today", names[i - 8], &shortcut, dark);
                if (!ptc_ui_open_today_settings(&shortcut, i)) return 1;
                failed |= save_preview(directory, "plan", names[i - 8], &shortcut, dark);
            }
        }
        model.dock_waived_today = true;
        failed |= save_preview(directory, "today", "dock-today-waived", &model, dark);
        model.dock_waived_today = false;
        model.dock_available = false;
        failed |= save_preview(directory, "today", "dock-today-unknown", &model, dark);
        model.dock_available = true;
        if (!ptc_ui_open_home_details(&model)) return 1;
        failed |= save_preview(directory, "today", "dock-today-details", &model, dark);
        ptc_ui_cancel_overlay(&model);
        model.view = PTC_UI_CHILD;
        model.dock_restriction_active = true;
        model.blocked_today = model.restricted_now = 1;
        model.remaining_minutes = 0;
        model.undocked_used_minutes = 30;
        model.undocked_remaining_minutes = 0;
        failed |= save_preview(directory, "child", "dock-restricted", &model, dark);
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_DOCK;
        model.draft_dock_policy.force_docked = model.dock_dirty = true;
        model.dock_field_focus = 3;
        failed |= save_preview(directory, "plan", "dock-force-draft", &model, dark);
        model.dock_supported = false;
        failed |= save_preview(directory, "plan", "dock-lite", &model, dark);
        model.dock_supported = true;
        model.eden_mode_controls = true;
        failed |= save_preview(directory, "plan", "dock-eden-simulation", &model, dark);
        model.eden_mode_controls = false;
        model.undocked_usage_available = false;
        snprintf(model.operation_mode, sizeof(model.operation_mode), "unknown");
        failed |= save_preview(directory, "plan", "dock-unknown", &model, dark);
    }
    return failed;
}

static int render_pairing_qr_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.grant_hub_mode = 0;
        model.selected_index = 0;
        snprintf(model.pairing_base_url, sizeof(model.pairing_base_url), "%s", PTC_PAIRING_BASE_URL);
        model.demo_secret_enabled = true;
        if (!ptc_build_pairing_url("kid-switch", PTC_DEMO_GRANT_SECRET, model.pairing_url, sizeof(model.pairing_url)) ||
            !qrcodegen_encodeText(model.pairing_url, temp, model.qr_code,
                qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return 1;
        failed |= save_preview(directory, "grant", "pairing-qr-demo", &model, dark);
    }
    return failed;
}

static int render_policy_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    const char *names[] = {"policy-pending", "policy-active", "policy-skipped", "policy-tv-empty", "policy-unknown", "policy-none-today"};
    for (int dark = 0; dark < 2; ++dark) for (int scene = 0; scene < 6; ++scene) {
        PtcUiModel model = *baseline;
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.bedtime_policy.enabled = true;
        model.bedtime_next_available = true;
        model.bedtime_next_start_day_index = model.day_index;
        model.bedtime_next_start_minute = 540;
        model.bedtime_next_end_minute = 420;
        model.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(model.day_index, 540);
        model.eye_care_policy.enabled = true;
        model.eye_care_policy.play_minutes = 40;
        model.eye_care_policy.rest_minutes = 10;
        model.eye_care_used_minutes = 10;
        snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "playing");
        model.dock_policy.undocked_limit_enabled = true;
        model.dock_policy.undocked_daily_minutes = 30;
        model.undocked_usage_available = true;
        model.undocked_used_minutes = 12;
        model.undocked_remaining_minutes = 18;
        if (scene == 1) {
            model.bedtime_active = true;
            model.bedtime_start_day_index = model.day_index - 1;
            model.bedtime_start_minute = 1260;
            model.bedtime_end_minute = 526;
            model.bedtime_window_instance_id = ptc_bedtime_window_instance_id(model.day_index - 1, 1260);
        } else if (scene == 2) {
            model.bedtime_skipped_window_available = true;
            model.bedtime_skipped_start_day_index = model.day_index;
            model.bedtime_skipped_start_minute = 540;
            model.bedtime_skipped_end_minute = 420;
            model.bedtime_skipped_window_instance_id = model.bedtime_next_window_instance_id;
        } else if (scene == 3) {
            model.undocked_used_minutes = 30;
            model.undocked_remaining_minutes = 0;
            snprintf(model.operation_mode, sizeof(model.operation_mode), "docked");
        } else if (scene == 4) {
            model.status_updated_at = 1;
        } else if (scene == 5) {
            model.bedtime_next_start_day_index++;
            model.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(model.day_index + 1, 540);
        }
        model.view = PTC_UI_CHILD;
        failed |= save_preview(directory, "child", names[scene], &model, dark);
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        failed |= save_preview(directory, "today", names[scene], &model, dark);
    }
    return failed;
}

static int render_config_backup_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.overlay = PTC_UI_OVERLAY_NONE; model.selected_index = 3;
        failed |= save_preview(directory, "support", "settings-backup-entry", &model, dark);
        model.overlay = PTC_UI_OVERLAY_CONFIG_BACKUP;
        model.config_backup_tab = 0; model.overlay_selection = 13;
        model.config_backup_ready = true;
        model.setup_snapshot_available = true;
        snprintf(model.config_metadata, sizeof(model.config_metadata), "kid-switch / 2026-10-06 12:00");
        failed |= save_preview(directory, "support", "config-backup-create", &model, dark);
        model.config_backup_tab = 1; model.overlay_selection = 14;
        model.config_today_available = model.config_pin_available = true;
        model.config_passcodes_available = true;
        model.config_groups = 511;
        snprintf(model.config_preview, sizeof(model.config_preview), ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_PREVIEW),
            120u, ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_APPLY));
        failed |= save_preview(directory, "support", "config-backup", &model, dark);
        model.config_today_available = false; model.config_groups = 2043;
        snprintf(model.config_preview, sizeof(model.config_preview), "%s", ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_NEW_KEY));
        failed |= save_preview(directory, "support", "config-backup-security", &model, dark);
        model.config_backup_ready = false; model.config_groups = 0;
        snprintf(model.config_preview, sizeof(model.config_preview), "%s", ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_INVALID));
        failed |= save_preview(directory, "support", "config-backup-invalid", &model, dark);
    }
    return failed;
}

static bool action_trace_has_text(const char *needle)
{
    if (!needle) return false;
    for (int i = 0; i < action_trace.count; ++i) {
        if (strcmp(action_trace.text[i], needle) == 0) return true;
    }
    return false;
}

static int check_child_balance_fit(int language)
{
    PtcUiRect balance = ptc_ui_child_balance_rect();
    int width = balance.w - 40;
    int radius = (balance.h - 20 - 8) / 2;
    int inner = radius * 2 - 8 - 8;
    int side = width - (radius * 2 + 8) - 12;
    int failed = 0;
    const unsigned values[] = {51, 111, 1440};
    const unsigned totals[] = {120, 180, 1440};
    for (int i = 0; i < 3; ++i) {
        char number[16], fraction[64], played[64];
        snprintf(number, sizeof(number), "%u", values[i]);
        snprintf(fraction, sizeof(fraction), ptc_ui_text(PTC_UI_T_CHILD_BAL_FRAC), values[i], totals[i]);
        snprintf(played, sizeof(played), ptc_ui_text(PTC_UI_T_CHILD_PLAYED_SHORT), (int)(totals[i] - values[i]));
        draw_ring_progress(preview_pixels, SCREEN_WIDTH, balance.x + 61, balance.y + 51, radius, 8,
            (float)values[i] / totals[i], UI_RAISED, UI_ACCENT);
        int ring_size = 38;
        while (ring_size > 12 && measure_text(number, ring_size) + 1 > inner) --ring_size;
        int row = measure_text(ptc_ui_text(PTC_UI_T_CHILD_BAL_SHORT), 14) + 10 + measure_text(fraction, 18) + 1;
        int lower = measure_text(played, 13) + 10 + measure_text(ui_rule_source_label("scheduled_override"), 13);
        int size = ui_large_value_size(number, ptc_ui_text(PTC_UI_T_MIN), 20, 272, 58, 10);
        fprintf(stderr, "Child lang=%d left=%u ring=%dpx center=%dpx at38=%dpx side=%dpx bar=%d,%d/%dpx hero=%dpx\n",
            language, values[i], ring_size, inner, measure_text(number, 38) + 1, side, row, lower, width, size);
        if (balance.h != 102 || row > width || lower > width || size <= 0) ++failed;
    }
    return failed;
}

static int check_child_scene(const PtcUiModel *baseline, const PtcUiThemeView *theme, int scene,
                             double *main_min, double *secondary_min)
{
    PtcUiModel m = *baseline;
    m.eye_care_policy = (PtcEyeCarePolicy){true, 20, 5};
    strcpy(m.eye_care_phase, "playing");
    switch (scene) {
    case 1: m.eye_care_policy.enabled = false; break;
    case 2: m.eye_care_used_minutes = 17; break;
    case 3:
        strcpy(m.eye_care_phase, "resting");
        m.eye_care_break_id = 9;
        m.eye_care_rest_remaining_seconds = 254;
        break;
    case 4:
        m.home_details_preview_second = 16 * 3600;
        m.dock_policy = (PtcDockPolicy){false, true, 30};
        m.undocked_usage_available = true;
        m.undocked_remaining_minutes = 18;
        m.eye_care_policy = (PtcEyeCarePolicy){true, 40, 10};
        m.eye_care_used_minutes = 25;
        break;
    case 5: m.played_minutes = 120; break;
    case 6:
        m.bedtime_active = m.bedtime_status_enabled = m.bedtime_policy.enabled = true;
        m.bedtime_start_day_index = m.day_index - 1;
        m.bedtime_start_minute = 1320;
        m.bedtime_end_minute = 540;
        m.bedtime_window_instance_id = ptc_bedtime_window_instance_id(m.day_index - 1, 1320);
        m.school_status.current = (PtcScheduleWindow){.active=true, .start_day_index=m.day_index, .end_minute=600};
        break;
    case 7: m.status_updated_at = 879; break;
    case 8: m.forecast[0].minutes = 180; break;
    case 9: m.eye_care_policy = (PtcEyeCarePolicy){true, 1, 1}; break;
    case 10:
        m.forecast[0].minutes = 1440;
        m.played_minutes = 0;
        m.eye_care_policy.enabled = false;
        m.weekly_baseline_available = false;
        break;
    case 11: m.forecast[0].minutes = 0; break;
    case 12: m.forecast[0].mode = PTC_RULE_MODE_UNLIMITED; break;
    case 13: m.played_minutes_available = false; break;
    case 14: m.played_minutes = 120; m.disable_flag_present = true; break;
    case 15: m.dock_restriction_active = m.dock_policy.force_docked = true; break;
    case 16: m.temporary_unlocked = true; m.unrestricted_today = 1; break;
    case 17: m.apply_pending_confirmation = true; break;
    case 18: m.recovery_active = true; break;
    case 19: m.waiting = true; break;
    case 20:
        m.school_policy.enabled = m.school_status.enabled = m.school_status.available = true;
        m.school_status.current = (PtcScheduleWindow){.active=true, .start_day_index=m.day_index, .end_minute=600};
        break;
    case 21:
        m.played_minutes = 120;
        strcpy(m.eye_care_phase, "resting");
        m.eye_care_break_id = 9;
        m.eye_care_rest_remaining_seconds = 254;
        break;
    case 22:
        m.dock_restriction_active = m.dock_policy.force_docked = true;
        m.bedtime_active = true;
        break;
    case 23:
        m.forecast[0].minutes = 1440;
        m.played_minutes = 0;
        m.eye_care_policy = (PtcEyeCarePolicy){true, 1, 1};
        m.home_details_preview_second = 1;
        break;
    }
    memset(&action_trace, 0, sizeof(action_trace));
    action_trace.enabled = true;
    ptc_ui_graphics_draw(&m, theme);
    action_trace.enabled = false;
    int failed = 0;
    PtcUiRect hero = ptc_ui_child_hero_rect();
    PtcUiRect balance = ptc_ui_child_balance_rect();
    for (int y = hero.y + 1; y < hero.y + hero.h - 1; ++y) {
        /* Just outside the text column, inside the two rounded corners. */
        double bg = pixel_luminance(preview_pixels[y * SCREEN_WIDTH + hero.x + 18]) + 0.05;
        double primary = (pixel_luminance(resolve_color(UI_ON_HERO)) + 0.05) / bg;
        double secondary = (pixel_luminance(resolve_color(UI_HERO_SECONDARY)) + 0.05) / bg;
        if (primary < *main_min) *main_min = primary;
        if (secondary < *secondary_min) *secondary_min = secondary;
        if (primary < 4.5 || secondary < 4.5) ++failed;
    }
    const char *digits[] = {"20", "51", "3", "04:12", "15"};
    if (scene <= 4 && !action_trace_has_text(digits[scene])) ++failed;
    if (scene == 0 && (!action_trace_has_text("08:36") || !action_trace_has_text("08:41") ||
        !action_trace_has_text("09:17") || !action_trace_has_text(ptc_ui_text(PTC_UI_T_CHILD_BASELINE)))) ++failed;
    if (scene == 1 && !action_trace_has_text("09:07")) ++failed;
    if (scene == 3 && !action_trace_has_text("08:20:12")) ++failed;
    if (scene == 4 && (!action_trace_has_text("16:15") || !action_trace_has_text("16:25") ||
        !action_trace_has_text("16:28"))) ++failed;
    if (scene == 6 && !action_trace_has_text("09:00")) ++failed;
    if (scene == 20 && !action_trace_has_text("10:00")) ++failed;
    if (scene == 23 && !action_trace_has_text("24:00")) ++failed;
    if (scene == 9 || scene == 23) {
        int play = 0, rest = 0, hatch = 0;
        for (int x = hero.x + balance.w + 20; x < hero.x + hero.w - 20; ++x) {
            for (int y = hero.y + 52; y < hero.y + 94; ++y) {
                uint32_t pixel = preview_pixels[y * SCREEN_WIDTH + x];
                play += pixel == resolve_color(UI_ACCENT);
                rest += pixel == resolve_color(UI_RGB(0xFFB743));
                hatch += pixel == resolve_color(UI_RGB(0xFFCF75));
            }
        }
        if (play < 16000 || rest < 9000 || hatch < 4000 || play + rest + hatch != 828 * 42) ++failed;
    }
    if (scene == 7 && !action_trace_has_text(ptc_ui_text(PTC_UI_T_CHILD_REFRESH))) ++failed;
    if (scene == 10 && (!action_trace_has_text(ptc_ui_text(PTC_UI_T_UNKNOWN_2)) || !action_trace_has_text("24:00"))) ++failed;
    if (scene == 8 || scene == 10 || scene == 16) {
        char fraction[64], rem[64];
        unsigned total = m.forecast[0].minutes, left = total - m.played_minutes;
        snprintf(fraction, sizeof(fraction), ptc_ui_text(PTC_UI_T_CHILD_BAL_FRAC), left, total);
        snprintf(rem, sizeof(rem), ptc_ui_text(PTC_UI_T_CHILD_DAY_REM_FMT), left);
        if (!action_trace_has_text(fraction) || !action_trace_has_text(rem)) ++failed;
    }
    if (scene == 7 || scene == 11 || scene == 12 || scene == 13) {
        int row = (balance.y + 49) * SCREEN_WIDTH + balance.x;
        if (preview_pixels[row + 90] != preview_pixels[row + 18]) ++failed;
    }
    PtcUiRect code = ptc_ui_child_action_rect(0);
    bool strong = preview_pixels[(code.y + 8) * SCREEN_WIDTH + code.x + code.w / 2] == resolve_color(UI_ACCENT);
    if (strong != (scene == 5 || scene == 11)) ++failed;
    for (int i = 0; i < action_trace.count; ++i) {
        UiRect a = action_trace.bounds[i];
        int baseline_y = a.y + a.height;
        if (baseline_y > hero.y && baseline_y < hero.y + hero.h && a.x < balance.x + balance.w &&
            (a.x < balance.x + 16 || a.x + a.width > balance.x + balance.w - 16)) ++failed;
        if ((scene == 9 || scene == 23) && baseline_y > hero.y + 52 && baseline_y < hero.y + 94 && a.x >= balance.x + balance.w)
            ++failed;
        if (a.x == hero.x + 22 && baseline_y == hero.y + 128 && theme->palette == ptc_ui_theme_style_palette(PTC_UI_RESOLVED_LIGHT, 0))
            fprintf(stderr, "Child hero lang=%d scene=%d size=%d width=%d value=%s\n",
                ptc_ui_language_get_resolved(), scene, a.height, a.width, action_trace.text[i]);
        if (baseline_y > 442 && baseline_y < 574) {
            int column = (a.x - ptc_ui_child_forecast_day_rect(0, 1).x) / 166;
            PtcUiRect card = ptc_ui_child_forecast_day_rect(column, 1);
            if (a.x < card.x || a.x + a.width > card.x + card.w) ++failed;
        }
    }
    if (scene == 0 || scene == 4 || scene == 6 || scene == 22) {
        ptc_ui_open_home_details(&m);
        m.rendered_overlay = m.overlay;
        m.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        memset(&action_trace, 0, sizeof(action_trace));
        action_trace.enabled = true;
        draw_details_overlay_surface(preview_pixels, SCREEN_WIDTH, &m);
        action_trace.enabled = false;
        if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_DETAIL_SLEEP)) ||
            !action_trace_has_text(ptc_ui_text(PTC_UI_T_DOCK_HANDHELD_BADGE))) ++failed;
        if (scene == 0 && (!action_trace_has_text("08:36") || !action_trace_has_text("08:41") ||
            !action_trace_has_text("09:17"))) ++failed;
        if (scene == 4 && (!action_trace_has_text("16:15") || !action_trace_has_text("16:25") ||
            !action_trace_has_text("16:28"))) ++failed;
        if (scene == 6 || scene == 22) {
            char all[192];
            snprintf(all, sizeof(all), "%s / %s", ptc_ui_text(PTC_UI_T_DETAIL_STOP_BEDTIME),
                ptc_ui_text(scene == 6 ? PTC_UI_T_DETAIL_STOP_SCHOOL : PTC_UI_T_DETAIL_STOP_DOCK));
            if (!action_trace_has_text(all)) ++failed;
        }
    }
    if (failed) fprintf(stderr, "FAIL child scene=%d lang=%d issues=%d\n", scene, ptc_ui_language_get_resolved(), failed);
    return failed;
}

static int check_child_controls(const PtcUiModel *baseline, const PtcUiThemeView *theme)
{
    PtcUiModel m = *baseline;
    int failed = 0;
    m.child_actions_focused = true;
    for (int focus = 0; focus < 4; ++focus) {
        m.child_action_focus = focus;
        ptc_ui_graphics_draw(&m, theme);
        for (int index = 0; index < 4; ++index) {
            PtcUiRect r = ptc_ui_child_action_rect(index);
            for (int d = 1; d <= 3; ++d) {
                bool ring = preview_pixels[(r.y - d) * SCREEN_WIDTH + r.x + r.w / 2] == resolve_color(UI_FOCUS);
                if (ring != (focus == index)) ++failed;
            }
        }
    }
    m.child_actions_focused = false;
    m.child_forecast_focus = 2;
    PtcUiRect day = ptc_ui_child_forecast_day_rect(1, 1);
    ptc_ui_graphics_draw(&m, theme);
    int sample = (day.y + 6) * SCREEN_WIDTH + day.x + day.w / 2;
    uint32_t idle = preview_pixels[sample];
    ptc_ui_note_touch(day);
    ptc_ui_graphics_draw(&m, theme);
    if (preview_pixels[sample] == idle || preview_pixels[sample - 8 * SCREEN_WIDTH] != resolve_color(UI_FOCUS)) ++failed;
    ptc_ui_note_touch((PtcUiRect){0});
    ptc_ui_open_home_details(&m);
    for (int focus = 0; focus < 3; ++focus) {
        m.home_details_focus = focus;
        draw_details_overlay_surface(preview_pixels, SCREEN_WIDTH, &m);
        for (int index = 0; index < 3; ++index) {
            PtcUiRect r = ptc_ui_home_details_action_rect(&m, index);
            bool ring = preview_pixels[(r.y - 2) * SCREEN_WIDTH + r.x + r.w / 2] == resolve_color(UI_FOCUS);
            if (ring != (focus == index)) ++failed;
        }
    }
    if (failed) fprintf(stderr, "FAIL child I01 focus or touch feedback: %d\n", failed);
    return failed;
}

static int check_child_scenes(const PtcUiModel *baseline)
{
    int failed = 0;
    double main_min = 21.0, secondary_min = 21.0;
    PtcUiLanguagePreference saved = ptc_ui_language_get_resolved();
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        ui_glyph_cache_clear();
        failed += check_child_balance_fit(lang);
        for (int dark = 0; dark < 2; ++dark) {
            for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
                PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                    (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                failed += check_child_controls(baseline, &theme);
                for (int scene = 0; scene < 24; ++scene) {
                    failed += check_child_scene(baseline, &theme, scene, &main_min, &secondary_min);
                }
            }
        }
    }
    ptc_ui_language_set_resolved(saved);
    fprintf(stderr, "%s child C01-C07 contrast primary=%.2f secondary=%.2f\n", failed ? "FAIL" : "PASS", main_min, secondary_min);
    return failed;
}

static int check_action_text(UiRect card, const char *required_title)
{
    int failed = 0;
    bool title = required_title == NULL;
    for (int i = 0; i < action_trace.count; ++i) {
        UiRect a = action_trace.bounds[i];
        if (a.x < card.x || a.x >= card.x + card.width || a.y < card.y || a.y >= card.y + card.height) continue;
        if (required_title && !strcmp(action_trace.text[i], required_title)) title = a.height >= 14;
        if (a.x + a.width > card.x + card.width - 8 || a.y + a.height > card.y + card.height - 6) {
            fprintf(stderr, "FAIL: action card text bounds '%s'\n", action_trace.text[i]); ++failed;
        }
        for (int j = i + 1; j < action_trace.count; ++j) {
            UiRect b = action_trace.bounds[j];
            if (a.x < b.x + b.width && a.x + a.width > b.x && a.y < b.y + b.height && a.y + a.height > b.y) {
                fprintf(stderr, "FAIL: action card overlaps '%s' / '%s'\n", action_trace.text[i], action_trace.text[j]);
                ++failed;
            }
        }
    }
    if (!title) fprintf(stderr, "FAIL: missing required title '%s'\n", required_title);
    return failed + !title;
}

static int check_today_quick_add(const PtcUiModel *baseline, int dark, int style)
{
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    PtcUiModel m = *baseline;
    m.view = PTC_UI_PARENT;
    m.parent_page = PTC_UI_PARENT_TODAY;
    m.selected_index = 1;
    m.today_quick_add_option = 1;
    m.eye_care_policy = (PtcEyeCarePolicy){true, 20, 5};
    strcpy(m.eye_care_phase, "playing");
    m.bedtime_status_enabled = m.bedtime_policy.enabled = m.bedtime_next_available = true;
    m.bedtime_next_start_day_index = m.day_index;
    m.bedtime_next_start_minute = 1290;
    m.bedtime_next_end_minute = 420;
    m.bedtime_next_window_instance_id = ptc_bedtime_window_instance_id(m.day_index, 1290);
    m.school_policy.enabled = m.school_status.enabled = m.school_status.available = true;
    m.school_status.next = (PtcScheduleWindow){.active=true, .start_day_index=m.day_index,
        .start_minute=540, .end_minute=720};
    memset(&action_trace, 0, sizeof(action_trace));
    action_trace.enabled = true;
    ptc_ui_graphics_draw(&m, &theme);
    action_trace.enabled = false;

    int failed = check_action_text(to_uirect(ptc_ui_home_summary_rect(true)), NULL);
    PtcUiRect block = ptc_ui_today_status_rect(9);
    failed += check_action_text(to_uirect(block), ptc_ui_text(PTC_UI_T_PLAY_BLOCK_SCHEDULE));
    bool merged = false;
    for (int i = 0; i < action_trace.count; ++i) {
        UiRect a = action_trace.bounds[i];
        if (ptc_ui_rect_contains(block, a.x, a.y) && strstr(action_trace.text[i], "21:30") &&
            strstr(action_trace.text[i], " | ") && strstr(action_trace.text[i], "09:00") &&
            strstr(action_trace.text[i], "12:00")) merged = true;
    }
    double muted = pixel_luminance(resolve_color(UI_MUTED)) + 0.05;
    double surface = pixel_luminance(preview_pixels[(block.y + block.h / 2) * SCREEN_WIDTH + block.x + 6]) + 0.05;
    if (!merged || (muted > surface ? muted / surface : surface / muted) < 4.5) ++failed;
    const char *labels[] = {"+15", "+30", "+60", ptc_ui_text(PTC_UI_T_CUSTOM)};
    const int balances[] = {66, 81, 111};
    for (int option = 0; option < 4; ++option) {
        UiRect box = to_uirect(ptc_ui_today_quick_add_rect(option));
        char detail[128];
        if (option == 3) snprintf(detail, sizeof(detail), "%s", ptc_ui_text(PTC_UI_T_TODAY_ADD_CUSTOM));
        else snprintf(detail, sizeof(detail), ptc_ui_text(PTC_UI_T_TODAY_ADD_LEFT), balances[option]);
        failed += check_action_text(box, labels[option]);
        bool found = false;
        for (int i = 0; i < action_trace.count; ++i) {
            UiRect a = action_trace.bounds[i];
            if (a.x >= box.x + 8 && a.x < box.x + box.width && a.y >= box.y && a.y < box.y + box.height &&
                !strcmp(action_trace.text[i], detail)) found = true;
        }
        double ink = pixel_luminance(resolve_color(UI_INK)) + 0.05;
        double bg = pixel_luminance(preview_pixels[(box.y + box.height / 2) * SCREEN_WIDTH + box.x + 6]) + 0.05;
        if (!found || (ink > bg ? ink / bg : bg / ink) < 4.5) ++failed;
    }
    if (failed) fprintf(stderr, "FAIL today quick add lang=%d dark=%d style=%d merged=%d errors=%d\n",
        ptc_ui_language_get_resolved(), dark, style, merged, failed);
    return failed;
}

static int check_modal_action_text(UiRect dialog, const char *modal_title)
{
    int start = -1;
    for (int i = 0; i < action_trace.count; ++i) {
        if (strcmp(action_trace.text[i], modal_title) == 0) {
            start = (i > 0 && action_trace.bounds[i - 1].y < action_trace.bounds[i].y) ? i - 1 : i;
            break;
        }
    }
    if (start > 0) {
        int keep = action_trace.count - start;
        memmove(action_trace.bounds, action_trace.bounds + start, (size_t)keep * sizeof(action_trace.bounds[0]));
        memmove(action_trace.text, action_trace.text + start, (size_t)keep * sizeof(action_trace.text[0]));
        action_trace.count = keep;
    }
    return check_action_text(dialog, modal_title);
}

static bool plan_focus_ring(PtcUiRect rect)
{
    int center = rect.x + rect.w / 2;
    for (int px = 1; px <= 3; ++px)
        if (preview_pixels[(rect.y - px) * SCREEN_WIDTH + center] != resolve_color(UI_FOCUS)) return false;
    return true;
}

static double plan_contrast(uint32_t foreground, uint32_t background)
{
    double a = pixel_luminance(foreground) + 0.05, b = pixel_luminance(background) + 0.05;
    return a > b ? a / b : b / a;
}

static int check_plan_focus(PtcUiRect rect, bool expected)
{
    if (plan_focus_ring(rect) == expected) return 0;
    fprintf(stderr, "FAIL I01 focus at %d,%d expected=%d\n", rect.x, rect.y, expected);
    return 1;
}

static int check_plan_root(const PtcUiModel *baseline, bool dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    PtcUiModel model = *baseline;
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_PLAN;
    model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
    model.today_override_present = true;
    model.today_override_rule = (PtcDayRule){PTC_RULE_MODE_LIMIT, 1440};
    model.scheduled_override = (PtcScheduledOverride){true, model.day_index, model.day_index, {PTC_RULE_MODE_LIMIT, 90}};
    model.school_status.available = true;
    for (int i = 0; i < 7; ++i) {
        model.school_status.forecast_count[i] = 2;
        model.forecast[i] = (PtcResultForecastDay){.day_index=model.day_index + i,
            .mode=i % 2 ? PTC_RULE_MODE_UNLIMITED : PTC_RULE_MODE_LIMIT, .minutes=1440,
            .rule_source=i ? "weekly" : "today_override"};
    }
    for (int focus = 0; focus < 14; ++focus) {
        model.selected_index = focus;
        model.status_updated_at = focus == 6 ? 879 : 998;
        memset(&action_trace, 0, sizeof(action_trace));
        action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        for (int i = 0; i < 7; ++i) {
            PtcUiRect card = ptc_ui_plan_card_rect(i), row = ptc_ui_forecast_day_row_rect(i);
            failed += check_plan_focus(card, focus == i);
            failed += check_plan_focus(row, focus == 7 + i);
            failed += check_action_text(to_uirect(card), NULL);
            failed += check_action_text(to_uirect(row), NULL);
            uint32_t bg = preview_pixels[(card.y + card.h / 2) * SCREEN_WIDTH + card.x + 6];
            if (plan_contrast(resolve_color(UI_INK), bg) < 4.5) ++failed;
        }
        if (focus == 6) {
            if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_TO_BE_CONFIRMED))) ++failed;
        } else if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_DETAIL_RULES_OVERRIDDEN_BADGE)) ||
                   !action_trace_has_text(ptc_ui_text(PTC_UI_T_TODAY_S_ADJUSTMENT_WILL_BE_USED_FIRST))) ++failed;
        if (plan_contrast(resolve_color(UI_FOCUS), resolve_color(UI_PAGE)) < 3.0) ++failed;
    }
    if (failed) fprintf(stderr, "FAIL I01 root lang=%d dark=%d style=%d errors=%d\n",
                        ptc_ui_language_get_resolved(), dark, style, failed);
    return failed;
}

static int check_weekly_page_text(const PtcUiModel *baseline, bool dark, int style)
{
    int failed = 0;
    for (int state = 0; state < 13; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_WEEKLY; model.overlay = PTC_UI_OVERLAY_NONE;
        model.parent_footer_focused = false;
        if (state >= 8) {
            while (ptc_weekday_from_day_index(model.day_index) != 2) ++model.day_index;
        }
        model.editor_index = ptc_weekday_from_day_index(model.day_index);
        model.current_week[model.editor_index] = (PtcDayRule){PTC_RULE_MODE_LIMIT, 120};
        for (int slot = 0; slot < 7; ++slot)
            if (ptc_ui_weekday_for_display_slot(slot) == model.editor_index)
                model.weekly_grid_slot = model.weekly_last_day_slot = slot;
        memcpy(model.draft_week, model.current_week, sizeof(model.draft_week));
        model.weekly_dirty = state != 0;
        if (state) model.draft_week[model.editor_index].minutes = 90;
        if (state == 2) model.scheduled_override = (PtcScheduledOverride){true, model.day_index, model.day_index, {PTC_RULE_MODE_LIMIT, 120}};
        if (state == 3) model.status_updated_at = 879;
        if (state == 4) model.disable_flag_present = true;
        if (state == 5) model.waiting = true;
        if (state == 6) snprintf(model.result_status, sizeof(model.result_status), "error");
        if (state == 7) model.draft_week[model.editor_index].mode = PTC_RULE_MODE_UNLIMITED;
        if (state == 8) {
            model.current_week[3].minutes = 90;
            model.draft_week[2].minutes = 135;
            model.draft_week[3].minutes = 60;
        }
        if (state == 9 || state == 10) {
            const int minutes[] = {120, 120, 90, 60, 60, 60, 120};
            for (int i = 0; i < 7; ++i)
                model.draft_week[i] = (PtcDayRule){state == 10 || i == 0 || i == 6
                    ? PTC_RULE_MODE_UNLIMITED : PTC_RULE_MODE_LIMIT, minutes[i]};
        }
        if (state == 11) model.draft_week[2].minutes = 1440;
        if (state == 12) model.played_minutes_available = false;
        model.selected_index = state;
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
            (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        int before = failed;
        PtcUiRect controls[] = {ptc_ui_weekly_day_rect(model.weekly_grid_slot), ptc_ui_weekly_page_mode_rect(),
            ptc_ui_weekly_bulk_rect(), ptc_ui_weekly_discard_rect(), ptc_ui_weekly_save_rect(),
            ptc_ui_weekly_page_minutes_rect(), ptc_ui_weekly_preset_rect(0), ptc_ui_weekly_preset_rect(1),
            ptc_ui_weekly_preset_rect(2), ptc_ui_weekly_preset_rect(3), ptc_ui_weekly_preset_rect(4),
            ptc_ui_weekly_step_rect(0), ptc_ui_weekly_step_rect(1)};
        for (int i = 0; i < 13; ++i) failed += check_plan_focus(controls[i], model.selected_index == i);
        for (int i = 0; i < 7; ++i) {
            PtcUiRect card = ptc_ui_weekly_day_rect(i);
            if (i != model.weekly_grid_slot) failed += check_plan_focus(card, false);
            if (state == 8) {
                bool dot = preview_pixels[(card.y + 12) * SCREEN_WIDTH + card.x + card.w - 12] == resolve_color(UI_WARNING);
                if (dot != (i == 1 || i == 2)) ++failed;
            }
        }
        char expected[160];
        snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_WEEKLY_EDITING_DAY_FMT),
                 ptc_ui_weekday_label(model.editor_index));
        if (!action_trace_has_text(expected) || !action_trace_has_text(ptc_ui_text(PTC_UI_T_TODAY_4))) ++failed;
        if (state == 8) {
            char saved[32], draft[32];
            snprintf(saved, sizeof(saved), ptc_ui_text(PTC_UI_T_U_MIN), 120u);
            snprintf(draft, sizeof(draft), ptc_ui_text(PTC_UI_T_U_MIN), 135u);
            snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_WEEKLY_DIFF_PILL_FMT), saved, draft);
            if (!action_trace_has_text(expected)) ++failed;
        }
        if (state == 9 || state == 10) {
            snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_WEEKLY_SUMMARY_MIX_FMT),
                     state == 9 ? 5 : 0, state == 9 ? 2 : 7);
            if (!action_trace_has_text(expected)) ++failed;
            snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_WEEKLY_SUMMARY_TOTAL_FMT), 6, 30, 78);
            if (action_trace_has_text(expected) != (state == 9) ||
                action_trace_has_text(ptc_ui_text(PTC_UI_T_WEEKLY_SUMMARY_ALL_UNLIMITED)) != (state == 10)) ++failed;
        }
        snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_EST_REMAINING_D_MIN), 21);
        if (state == 1 && !action_trace_has_text(expected)) ++failed;
        if (state == 2 && (action_trace_has_text(expected) ||
            !action_trace_has_text(ptc_ui_text(PTC_UI_T_TODAY_S_QUOTA_UNCHANGED)))) ++failed;
        if (state == 12 && !action_trace_has_text(ptc_ui_text(PTC_UI_T_STATUS_PENDING_HOLD_A_TO_CONFIRM))) ++failed;
        if (plan_contrast(resolve_color(UI_ON_ACCENT), resolve_color(UI_ACCENT)) < 4.5) ++failed;
        for (int slot = 0; slot < 7; ++slot) failed += check_action_text(to_uirect(ptc_ui_weekly_day_rect(slot)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_editor_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_page_mode_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_step_rect(0)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_page_minutes_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_step_rect(1)), NULL);
        for (int p = 0; p < 5; ++p) failed += check_action_text(to_uirect(ptc_ui_weekly_preset_rect(p)), NULL);
        failed += check_action_text((UiRect){838, 176, 388, 372}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_bulk_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_discard_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_weekly_save_rect()), NULL);
        if (before != failed) fprintf(stderr, "FAIL weekly state=%d lang=%d dark=%d style=%d errors=%d\n",
            state, ptc_ui_language_get_resolved(), dark, style, failed - before);
    }
    return failed;
}

static int check_batch3_pages_text(const PtcUiModel *baseline, bool dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);

    /* 1. Holiday Plan B across on/off/unlimited/stale/read-only states */
    for (int state = 0; state < 4; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_HOLIDAY; model.overlay = PTC_UI_OVERLAY_NONE;
        model.draft_holiday_enabled = (state != 1);
        model.holiday_dirty = (state != 0);
        if (state == 2) model.draft_holiday_rule.mode = PTC_RULE_MODE_UNLIMITED;
        if (state == 3) { model.disable_flag_present = true; model.status_updated_at = 879; }
        model.selected_index = state == 0 ? 0 : (state == 1 ? 6 : 1);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_holiday_card_rect(0)), NULL);
        failed += check_action_text((UiRect){54, 314, 396, 260}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_holiday_card_rect(1)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_holiday_card_rect(2)), NULL);
        failed += check_action_text((UiRect){466, 398, 760, 176}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_holiday_card_rect(4)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_holiday_card_rect(5)), NULL);
    }

    /* 2. Scheduled Quota Plan B across active/unlimited/disabled/stale states */
    for (int state = 0; state < 4; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_SCHEDULED;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.draft_scheduled_override = (PtcScheduledOverride){
            state != 2, (uint16_t)(model.day_index + (state == 3 ? 3 : 0)),
            (uint16_t)(model.day_index + (state == 3 ? 9 : 6)),
            {state == 1 ? PTC_RULE_MODE_UNLIMITED : PTC_RULE_MODE_LIMIT, 90}
        };
        model.overlay_selection = state;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_plan_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 174, 748, 250}, NULL);
        failed += check_action_text((UiRect){54, 436, 748, 200}, NULL);
        failed += check_action_text((UiRect){820, 174, 406, 396}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_discard_rect(PTC_UI_OVERLAY_SCHEDULED)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_confirm_rect(PTC_UI_OVERLAY_SCHEDULED)), NULL);
    }

    /* 3. Bedtime Plan A across all 3 tabs + master off */
    for (int sec = 0; sec < 3; ++sec) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_BEDTIME; model.overlay = PTC_UI_OVERLAY_NONE;
        model.bedtime_section = (PtcUiBedtimeSection)sec;
        model.bedtime_editor_day = 1;
        model.draft_bedtime_policy.enabled = true;
        model.draft_bedtime_policy.week[1] = (PtcBedtimeWindow){true, 1320, 420};
        model.draft_bedtime_policy.calendar_enabled = true;
        model.draft_bedtime_policy.holiday_rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
        model.draft_bedtime_policy.holiday_rule.window = (PtcBedtimeWindow){true, 1350, 450};
        model.draft_bedtime_policy.scheduled_override.present = true;
        model.draft_bedtime_policy.scheduled_override.start_day_index = model.day_index;
        model.draft_bedtime_policy.scheduled_override.end_day_index = (uint16_t)(model.day_index + 6);
        model.draft_bedtime_policy.scheduled_override.rule.mode = PTC_BEDTIME_OVERRIDE_CUSTOM;
        model.draft_bedtime_policy.scheduled_override.rule.window = (PtcBedtimeWindow){true, 1320, 420};
        model.bedtime_dirty = true;
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_bedtime_master_switch_rect()), NULL);
        for (int t = 0; t < 3; ++t) failed += check_action_text(to_uirect(ptc_ui_bedtime_section_rect(t)), NULL);
        failed += check_action_text((UiRect){838, 172, 388, 394}, NULL);
        if (sec == PTC_UI_BEDTIME_WEEKLY) {
            for (int d = 0; d < 7; ++d) failed += check_action_text(to_uirect(ptc_ui_bedtime_field_rect(0, d)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_bedtime_inline_editor_rect()), NULL);
        } else if (sec == PTC_UI_BEDTIME_CALENDAR) {
            for (int f = 0; f < 3; ++f) failed += check_action_text(to_uirect(ptc_ui_bedtime_field_rect(1, f)), NULL);
        } else {
            failed += check_action_text((UiRect){54, 228, 768, 178}, NULL);
            failed += check_action_text(to_uirect(ptc_ui_bedtime_field_rect(2, 3)), NULL);
        }
    }
    return failed;
}

static int check_batch4_pages_text(const PtcUiModel *baseline, int dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);

    /* 1. Eye Care Plan A across playing/resting/off + rules modal */
    for (int state = 0; state < 3; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE; model.overlay = PTC_UI_OVERLAY_NONE;
        model.eye_care_policy = (PtcEyeCarePolicy){state != 2, 40, 10};
        model.draft_eye_care_policy = (PtcEyeCarePolicy){state != 2, state == 0 ? 30 : 40, 10};
        model.eye_care_dirty = (state == 0);
        model.eye_care_used_minutes = 12;
        model.eye_care_rest_remaining_seconds = 380;
        model.eye_care_break_id = state == 1 ? 42 : 0;
        snprintf(model.eye_care_phase, sizeof(model.eye_care_phase), "%s",
                 state == 1 ? "resting" : (state == 2 ? "off" : "playing"));
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_eye_care_page_master_rect()), NULL);
        failed += check_action_text((UiRect){54, 250, 748, 152}, NULL);
        failed += check_action_text((UiRect){54, 412, 748, 224}, NULL);
        failed += check_action_text((UiRect){818, 174, 408, 396}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_eye_care_page_discard_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_eye_care_page_save_rect()), NULL);
    }
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_EYE_CARE;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_EYE_CARE_RULES;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_plan_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(1000, 560)), NULL);
    }

    /* 2. Dock / TV Mode Plan A across handheld/danger/waived/lite */
    for (int state = 0; state < 4; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_DOCK; model.overlay = PTC_UI_OVERLAY_NONE;
        model.dock_available = model.undocked_usage_available = true;
        model.dock_supported_available = true;
        model.dock_supported = (state != 3);
        model.undocked_used_minutes = 12;
        model.undocked_remaining_minutes = 18;
        model.dock_policy = (PtcDockPolicy){false, true, 30};
        model.draft_dock_policy = (PtcDockPolicy){state == 1, true, state == 0 ? 45 : 30};
        model.dock_dirty = (state == 0 || state == 1);
        model.dock_waived_today = (state == 2);
        snprintf(model.operation_mode, sizeof(model.operation_mode), "undocked");
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 174, 744, 422}, NULL);
        failed += check_action_text((UiRect){814, 174, 412, 266}, NULL);
        failed += check_action_text((UiRect){814, 450, 412, 120}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_dock_field_rect(9)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_dock_field_rect(3)), NULL);
    }

    /* 3. Autonomy Plan A full-page across available/claimed/off/unlimited */
    for (int state = 0; state < 4; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
        model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_AUTONOMY;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.autonomy_policy.daily_buffer_minutes = state == 2 ? 0 : 10;
        model.draft_autonomy_policy.daily_buffer_minutes = state == 0 ? 15 : model.autonomy_policy.daily_buffer_minutes;
        model.daily_buffer_claimed = (state == 1);
        model.daily_buffer_available = (state == 0);
        model.unrestricted_today = (state == 3) ? 1 : 0;
        model.overlay_selection = model.draft_autonomy_policy.daily_buffer_minutes / 5;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_plan_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 174, 748, 72}, NULL);
        for (int i = 0; i < 4; ++i) failed += check_action_text(to_uirect(ptc_ui_autonomy_option_rect(i)), NULL);
        failed += check_action_text((UiRect){818, 174, 408, 396}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_discard_rect(PTC_UI_OVERLAY_AUTONOMY)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_confirm_rect(PTC_UI_OVERLAY_AUTONOMY)), NULL);
    }
    return failed;
}

static int check_plan_scenes(const PtcUiModel *baseline)
{
    int failed = 0, combinations = 0;
    PtcUiLanguagePreference saved = ptc_ui_language_get_resolved();
    PtcUiThemeStyle saved_style = ptc_ui_theme_get_style();
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        ui_glyph_cache_clear();
        for (int dark = 0; dark < 2; ++dark) {
            for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
                ptc_ui_theme_set_style((PtcUiThemeStyle)style);
                failed += check_plan_root(baseline, dark, style);
                failed += check_weekly_page_text(baseline, dark, style);
                failed += check_batch3_pages_text(baseline, dark, style);
                failed += check_batch4_pages_text(baseline, dark, style);
                ++combinations;
            }
        }
    }
    ptc_ui_theme_set_style(saved_style);
    ptc_ui_language_set_resolved(saved);
    ui_glyph_cache_clear();
    if (combinations != 24) ++failed;
    fprintf(stderr, "%s plan P01-P04 / I01: %d combinations, %d errors\n",
            failed ? "FAIL" : "PASS", combinations, failed);
    return failed;
}

static int check_batch5_pages_text(const PtcUiModel *baseline, int dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);

    /* 1. Parent PIN workbench (1080x620) & Auth Error / Cooldown (820x400) */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_PIN;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        snprintf(model.pin_title, sizeof(model.pin_title), "%s", ptc_ui_text(PTC_UI_T_PARENT_PIN_VERIFICATION));
        memset(model.pin_text, '7', PTC_UI_PIN_MAX_DIGITS);
        model.pin_text[PTC_UI_PIN_MAX_DIGITS] = '\0';
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_pin_dialog_rect()), NULL);
        failed += check_plan_focus(ptc_ui_pin_confirm_rect(), true);
        for (int digit = 0; digit < 10; ++digit) {
            failed += check_plan_focus(ptc_ui_pin_key_rect(digit), false);
        }
        char mask[PTC_UI_PIN_MAX_DIGITS + 1];
        ptc_ui_pin_format_mask(&model, mask, sizeof(mask));
        if (!action_trace_has_text(mask) || action_trace_has_text(model.pin_text)) {
            fprintf(stderr, "FAIL S01 64-digit PIN mask\n");
            ++failed;
        }
        UiRect key = to_uirect(ptc_ui_pin_key_rect(7));
        int sample = (key.y + 10) * SCREEN_WIDTH + key.x + key.width / 2;
        uint32_t idle = preview_pixels[sample];
        ptc_ui_note_touch(ptc_ui_pin_key_rect(7));
        draw_overlay(preview_pixels, SCREEN_WIDTH, &model);
        if (preview_pixels[sample] == idle) {
            fprintf(stderr, "FAIL S01 PIN key press surface\n");
            ++failed;
        }
        ptc_ui_note_touch((PtcUiRect){0});
    }
    for (int cd = 0; cd < 2; ++cd) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_AUTH_ERROR;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.auth_error_parent_entry = true;
        model.auth_cooldown_seconds = cd ? 30 : 0;
        model.overlay_selection = cd ? 0 : 2;
        snprintf(model.auth_error_title, sizeof(model.auth_error_title), "%s",
                 ptc_ui_text(cd ? PTC_UI_T_PIN_TEMPORARILY_LOCKED : PTC_UI_T_PIN_IS_INCORRECT));
        snprintf(model.auth_error_message, sizeof(model.auth_error_message), "%s",
                 ptc_ui_text(cd ? PTC_UI_T_TOO_MANY_PIN_ERRORS_PLEASE_WAIT_FOR : PTC_UI_T_PARENT_PIN_ERROR_CHOICE));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(820, 400)), NULL);
        failed += check_plan_focus(ptc_ui_confirm_rect(model.overlay), !cd);
        failed += check_plan_focus(ptc_ui_cancel_rect(model.overlay), cd != 0);
    }

    /* 2. Redeem 3-step closed loop: Input (1040x610), Confirm (860x476), Result (860x476) */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NUMPAD;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
        model.numpad_max_digits = 8;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_REDEEM_STEP_1));
        snprintf(model.numpad_title, sizeof(model.numpad_title), "%s", ptc_ui_text(PTC_UI_T_REDEEM_STEP_1));
        snprintf(model.numpad_text, sizeof(model.numpad_text), "12345678");
        snprintf(model.numpad_error, sizeof(model.numpad_error), "%s",
                 ptc_ui_text(PTC_UI_T_THE_ADDITIONAL_TIME_CODE_MUST_BE_8));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(1040, 610)), NULL);
        for (int key = 0; key < 12; ++key) {
            failed += check_plan_focus(ptc_ui_numpad_key_rect(key), key == model.numpad_cursor);
        }
        for (int digit = 0; digit < 8; ++digit)
            failed += check_action_text(to_uirect(ptc_ui_code_slot_rect(digit)), NULL);
    }
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_CONFIRM;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.operation = PTC_UI_OPERATION_REDEEM_OFFLINE_CODE;
        model.confirm_hold_required = true;
        model.confirm_hold_progress = 450;
        snprintf(model.pending_code, sizeof(model.pending_code), "12345678");
        model.code_grant_minutes = 30;
        model.code_effective_add_minutes = 30;
        model.code_preview_after_available = true;
        model.code_preview_after_minutes = 81;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_REDEEM_STEP_2));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(860, 476)), NULL);
    }
    for (int failed_case = 0; failed_case < 4; ++failed_case) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_CODE_RESULT;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        snprintf(model.pending_code, sizeof(model.pending_code), "12345678");
        model.code_grant_minutes = 30;
        model.code_effective_add_minutes = 30;
        model.code_result_failed = failed_case == 1 || failed_case == 2;
        model.code_result_pending = failed_case == 3;
        model.error_code = failed_case == 2 ? PTC_ERR_USED_TOKEN : PTC_ERR_STORAGE_WRITE_FAILED;
        model.code_actual_add_available = failed_case == 0;
        model.code_actual_add_minutes = 5;
        model.code_completed_at = 1000;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s",
                 ptc_ui_text(failed_case ? PTC_UI_T_GRANT_FAILED : PTC_UI_T_GRANT_SUCCESSFUL));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(860, 476)), NULL);
        const PtcUiTextId outcomes[] = {PTC_UI_T_REDEEM_SUCCESS_BADGE, PTC_UI_T_REDEEM_NOT_CONSUMED_BADGE,
                                       PTC_UI_T_GRANT_FAILED, PTC_UI_T_REDEEM_PENDING_BADGE};
        failed += !action_trace_has_text(ptc_ui_text(outcomes[failed_case]));
        failed += action_trace_has_text(ptc_ui_text(PTC_UI_T_REDEEM_SUCCESS_BADGE)) != (failed_case == 0);
        failed += action_trace_has_text(ptc_ui_text(PTC_UI_T_REDEEM_NOT_CONSUMED_BADGE)) != (failed_case == 1);
        failed += action_trace_has_text(ptc_ui_text(PTC_UI_T_ACTUAL_INCREASE)) != (failed_case == 0);
    }

    /* 3. Grant Hub 3-in-1 Main Page: Mode 0 masked, Mode 1 file, Mode 2 local, Mode 0 QR revealed */
    for (int mode = 0; mode < 4; ++mode) {
        uint8_t qr_tmp[qrcodegen_BUFFER_LEN_MAX];
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NONE;
        model.grant_hub_mode = (mode == 3) ? 0 : mode;
        model.selected_index = model.grant_hub_mode;
        const char *base = "https://example.test/";
        size_t prefix = strlen(base);
        memcpy(model.pairing_base_url, base, prefix);
        memset(model.pairing_base_url + prefix, 'W', PTC_PAIRING_BASE_URL_MAX_LEN - prefix);
        model.pairing_base_url[PTC_PAIRING_BASE_URL_MAX_LEN] = '\0';
        snprintf(model.pairing_url, sizeof(model.pairing_url), "https://selfuppen.github.io/NX-PlayWise/#demo");
        memset(model.qr_code, 0, sizeof(model.qr_code));
        if (mode == 3) {
            (void)qrcodegen_encodeText(model.pairing_url, qr_tmp, model.qr_code,
                                       qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                       qrcodegen_Mask_AUTO, true);
        }
        model.grant_minutes = 45;
        model.grant_has_code = true;
        model.grant_issued_minutes = 30;
        snprintf(model.grant_code, sizeof(model.grant_code), "58291406");
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_parent(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        for (int m = 0; m < 3; ++m)
            failed += check_action_text(to_uirect(ptc_ui_grant_hub_mode_rect(m)), NULL);
        for (int t = 0; t < 2; ++t)
            failed += check_action_text(to_uirect(ptc_ui_grant_type_tab_rect(t)), NULL);
        for (int a = 0; a < 2; ++a)
            failed += check_action_text(to_uirect(ptc_ui_grant_aux_rect(a)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_qr_panel_rect(1)), NULL);
        if (model.grant_hub_mode == 2) {
            for (int d = 0; d < 3; ++d)
                failed += check_action_text(to_uirect(ptc_ui_grant_local_date_rect(d)), NULL);
        }
        if (model.grant_hub_mode == 0) {
            PtcUiRect qr = ptc_ui_qr_code_rect();
            PtcUiRect address = ptc_ui_qr_address_rect();
            char rendered_url[PTC_PAIRING_BASE_URL_MAX_LEN + 1] = "";
            size_t used = 0;
            for (int i = 0; i < action_trace.count; ++i) {
                UiRect b = action_trace.bounds[i];
                if (b.x == address.x + 12 && b.y + b.height >= address.y + 24 &&
                    b.y + b.height < address.y + address.h) {
                    int n = snprintf(rendered_url + used, sizeof(rendered_url) - used, "%s", action_trace.text[i]);
                    if (n < 0 || (size_t)n >= sizeof(rendered_url) - used) { ++failed; break; }
                    used += (size_t)n;
                }
            }
            if (strcmp(rendered_url, model.pairing_base_url) != 0) {
                fprintf(stderr, "FAIL S03 URL drawn length=%zu expected=%zu\n", used, strlen(model.pairing_base_url));
                ++failed;
            }
            uint32_t paper = preview_pixels[(qr.y + 10) * SCREEN_WIDTH + qr.x + 10];
            failed += (paper == resolve_color(UI_QR_PAPER)) != (mode == 3);
            if (mode == 3) {
                int size = qrcodegen_getSize(model.qr_code);
                int scale = qr.w / (size + 8);
                int finder = (qr.w - (size + 8) * scale) / 2 + 4 * scale;
                failed += preview_pixels[(qr.y + finder) * SCREEN_WIDTH + qr.x + finder] != resolve_color(UI_QR_MODULE);
            }
        }
        if (model.grant_hub_mode == 1) {
            failed += check_action_text(to_uirect(ptc_ui_grant_offline_qr_card_rect()), NULL);
            failed += check_action_text(to_uirect(ptc_ui_grant_offline_source_rect(0)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_grant_offline_source_rect(1)), NULL);
        }
    }

    /* Phase 2: in-memory bounds checks for passcode hub, editor overlay and blind stick keypad */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NONE;
        model.grant_hub_mode = 3;
        model.selected_index = 14;
        model.passcodes_loaded = true;
        model.passcodes.count = 2;
        model.passcodes.next_id = 3;
        model.passcodes.items[0].id = 1;
        snprintf(model.passcodes.items[0].label, sizeof(model.passcodes.items[0].label), "Kid A");
        snprintf(model.passcodes.items[0].code, sizeof(model.passcodes.items[0].code), "11223344");
        model.passcodes.items[0].minutes = 30;
        model.passcodes.items[0].enabled = true;
        model.passcodes.items[0].start_day_index = model.day_index;
        model.passcodes.items[1].id = 2;
        snprintf(model.passcodes.items[1].label, sizeof(model.passcodes.items[1].label), "Kid B");
        snprintf(model.passcodes.items[1].code, sizeof(model.passcodes.items[1].code), "55667788");
        model.passcodes.items[1].minutes = 20;
        model.passcodes.items[1].enabled = false;
        model.passcodes.items[1].start_day_index = model.day_index;
        model.passcode_used_today[0] = true;
        for (int revealed = 0; revealed < 2; ++revealed) {
            model.passcodes_revealed = revealed != 0;
            ptc_ui_graphics_draw(&model, &theme);
            memset(&action_trace, 0, sizeof(action_trace));
            action_trace.enabled = true;
            draw_parent(preview_pixels, 1280, &model);
            action_trace.enabled = false;
            failed += check_action_text(to_uirect(ptc_ui_passcode_action_rect(0)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_passcode_action_rect(1)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_passcode_action_rect(2)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_passcode_row_rect(0)), NULL);
            failed += check_action_text(to_uirect(ptc_ui_passcode_row_rect(1)), NULL);
        }
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_PASSCODE_EDITOR;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        memset(&model.passcode_draft, 0, sizeof(model.passcode_draft));
        model.passcode_draft.id = 0;
        snprintf(model.passcode_draft.label, sizeof(model.passcode_draft.label), "Kid A");
        snprintf(model.passcode_draft.code, sizeof(model.passcode_draft.code), "11223344");
        model.passcode_draft.minutes = 30;
        model.passcode_draft.enabled = true;
        model.passcode_draft.start_day_index = model.day_index;
        model.passcode_editor_field = 0;
        model.passcode_validity_preset = 0;
        ptc_ui_graphics_draw(&model, &theme);
        draw_overlay(preview_pixels, SCREEN_WIDTH, &model);

        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NUMPAD;
        model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
        model.numpad_max_digits = 8;
        snprintf(model.numpad_text, sizeof(model.numpad_text), "1234");
        model.numpad_code_masked = true;
        model.numpad_code_stick_mode = true;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace));
        action_trace.enabled = true;
        draw_overlay(preview_pixels, SCREEN_WIDTH, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_numpad_mode_toggle_rect(0)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_numpad_mode_toggle_rect(1)), NULL);
    }

    for (int state = 0; state < 3; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_PARENT_EXPORT_RESULT;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.parent_export_succeeded = state != 0;
        model.parent_export_html_written = state == 2;
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(state
            ? PTC_UI_T_CONFIGURATION_FILE_HAS_BEEN_EXPORTED : PTC_UI_T_FAILED_TO_WRITE_TO_THE_SD_CARD));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace));
        action_trace.enabled = true;
        draw_overlay(preview_pixels, SCREEN_WIDTH, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(800, 420)), NULL);
        failed += action_trace_has_text(ptc_ui_text(PTC_UI_T_THE_CONFIGURATION_FILE_HAS_BEEN_WRITTEN_TO)) != (state == 2);
        failed += action_trace_has_text(PLAYWISE_SD_ROOT "/playwise-offline.html") != (state != 0);
    }

    /* 4. Today Quota Editor (960x630) & Today Quota Confirm (860x476) */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_TODAY;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_MINUTE_EDITOR;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.numpad_purpose = PTC_UI_NUMPAD_MINUTES;
        model.operation = PTC_UI_OPERATION_SET_TODAY_LIMIT;
        model.numpad_minimum = 0;
        model.numpad_maximum = 1440;
        snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_SET_TODAY_LIMIT));
        ptc_ui_duration_set_minutes(&model, 90);
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(960, 630)), NULL);
    }
    return failed;
}

static int check_batch6_pages_text(const PtcUiModel *baseline, int dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);

    /* 1. Support & Recovery right health panel + 4-step full-page Troubleshooting Guide */
    for (int state = 0; state < 3; ++state) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.disable_flag_present = (state == 1);
        model.recent_events_available = (state == 1);
        model.recent_event_count = (state == 1) ? 2 : 0;
        if (state == 2) model.hot_reload_status = PTC_UI_HOT_RELOAD_PENDING;
        if (state == 1) {
            snprintf(model.recent_events[0], sizeof(model.recent_events[0]), "%s", ptc_ui_text(PTC_UI_T_RULE_SAVE_INCOMPLETE_PLEASE_VIEW_DETAILS));
            snprintf(model.recent_events[1], sizeof(model.recent_events[1]), "%s", ptc_ui_text(PTC_UI_T_EMERGENCY_DEACTIVATION_CONTROL));
            model.recent_event_timestamps[0] = 950;
            model.recent_event_timestamps[1] = 990;
        }
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){842, 176, 384, 452}, NULL);
        if (state == 2)
            failed += check_action_text(to_uirect(ptc_ui_support_card_rect(5)), ptc_ui_text(PTC_UI_T_SUPPORT_LOAD_BACKEND));
    }
    for (int page = 0; page < 4; ++page) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_SUPPORT_GUIDE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.support_guide_page = page;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        for (int s = 0; s < 4; ++s)
            failed += check_action_text(to_uirect(ptc_ui_support_guide_step_rect(s)), NULL);
        failed += check_action_text((UiRect){54, 228, 1172, 54}, NULL);
        failed += check_action_text((UiRect){54, 294, 1172, 344}, NULL);
    }

    /* 2. Config Backup & Import (Tab 0 Create + Danger Zone, Tab 1 Restore + Before/After) */
    for (int tab = 0; tab < 2; ++tab) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_CONFIG_BACKUP;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.config_backup_tab = tab;
        model.config_backup_ready = true;
        model.config_today_available = true;
        model.config_pin_available = true;
        model.setup_snapshot_available = true;
        model.config_groups = tab == 1 ? 0x103u : 0u;
        snprintf(model.config_metadata, sizeof(model.config_metadata), "kid-switch / 2026-11-22 18:30");
        snprintf(model.config_preview, sizeof(model.config_preview), "%s", ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_APPLY));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_overlay(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 172, 744, 474}, NULL);
        failed += check_action_text((UiRect){824, 172, 402, 474}, NULL);
    }

    /* 3. Parent Shortcut 2-Step & Album Anti-Bypass */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_SHORTCUT_MANAGER;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.shortcut_draft_enabled = true;
        model.custom_shortcut_enabled = true;
        model.setup_shortcut_index = 2;
        snprintf(model.custom_shortcut_label, sizeof(model.custom_shortcut_label), "L + R");
        snprintf(model.shortcut_draft_label, sizeof(model.shortcut_draft_label), "%s", ptc_ui_shortcut_common_label(2));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 172, 738, 466}, NULL);
        failed += check_action_text((UiRect){810, 172, 416, 466}, NULL);
    }
    for (int st = 0; st < 2; ++st) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ALBUM_MANAGER;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.album_restriction_state = st;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 174, 1172, 68}, NULL);
        failed += check_action_text(to_uirect(ptc_ui_album_action_rect(0)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_album_action_rect(1)), NULL);
    }

    /* 4. Family Activity & Redemption History unified full-page ledgers */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
        model.activity_overlay_tab = 1;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.activity_history_available = true;
        model.activity_history_count = 6;
        model.activity_history[0] = (PtcActivityHistoryRecord){.occurred_at=940, .minutes=30, .effective_minutes=30};
        snprintf(model.activity_history[0].action, sizeof(model.activity_history[0].action), "offline_grant");
        model.activity_history[1] = (PtcActivityHistoryRecord){.occurred_at=950, .minutes=10, .effective_minutes=10};
        snprintf(model.activity_history[1].action, sizeof(model.activity_history[1].action), "eye_care_rest_start");
        model.activity_history[2] = (PtcActivityHistoryRecord){.occurred_at=960, .minutes=0, .effective_minutes=0};
        snprintf(model.activity_history[2].action, sizeof(model.activity_history[2].action), "bedtime_start");
        model.activity_history[3] = (PtcActivityHistoryRecord){.occurred_at=970, .minutes=0, .effective_minutes=0};
        snprintf(model.activity_history[3].action, sizeof(model.activity_history[3].action), "school_start");
        model.activity_history[4] = (PtcActivityHistoryRecord){.occurred_at=980, .minutes=30, .effective_minutes=30};
        snprintf(model.activity_history[4].action, sizeof(model.activity_history[4].action), "dock_limit_start");
        model.activity_history[5] = (PtcActivityHistoryRecord){.occurred_at=990, .minutes=0, .effective_minutes=0};
        snprintf(model.activity_history[5].action, sizeof(model.activity_history[5].action), "emergency_disabled");
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_account_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 172, 1172, 468}, NULL);
    }
    /* 4b. Usage Statistics tab (7-day and 30-day ranges + 48-slot timeline) */
    for (int range = 0; range < 2; ++range) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
        model.activity_overlay_tab = 0;
        model.usage_history_range = range;
        model.activity_focus_zone = range == 0 ? PTC_UI_ACTIVITY_FOCUS_RANGE : PTC_UI_ACTIVITY_FOCUS_FOOTER;
        model.activity_focus_index = range == 0 ? 0 : 3;
        model.usage_history_selected_offset = 0;
        model.usage_history_today = 2380;
        model.usage_history_available = true;
        for (int age = 0; age < 30; ++age) {
            model.usage_days[age].day_index = (uint16_t)(2380 - age);
            model.usage_days[age].total_known = (age % 5 != 3);
            model.usage_days[age].direct_source = (age < 15);
            model.usage_days[age].total_minutes = (uint16_t)(25 + (age * 13) % 75);
        }
        model.usage_days[0].timeline_available = true;
        model.usage_days[0].unattributed_seconds = 180;
        model.usage_days[0].slot_seconds[20] = 900;
        model.usage_days[0].slot_seconds[21] = 1500;
        model.usage_days[0].slot_seconds[32] = 1200;
        model.usage_days[0].slot_seconds[33] = 1800;
        model.usage_days[0].slot_seconds[45] = 600;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_account_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 116, 1172, 46}, NULL);
        failed += check_action_text((UiRect){54, 172, 1172, 468}, NULL);
    }
    /* 4c. 7-day average dashed line clears bar-top label safety zone */
    {
        static const uint16_t mins7[7] = {120, 120, 60, 40, 40, 20, 20};
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ACTIVITY_HISTORY;
        model.activity_overlay_tab = 0;
        model.usage_history_range = 0;
        model.usage_history_selected_offset = 0;
        model.usage_history_today = 2380;
        model.usage_history_available = true;
        for (int i = 0; i < 7; ++i) {
            int off = 6 - i;
            model.usage_days[off].day_index = (uint16_t)(2380 - off);
            model.usage_days[off].total_known = true;
            model.usage_days[off].direct_source = true;
            model.usage_days[off].total_minutes = mins7[i];
        }
        ptc_ui_graphics_draw(&model, &theme);
        draw_account_overlay_surface(preview_pixels, 1280, &model);
        /* max=120, avg=60, baseline_y=386, max_bar_h=72 => avg_y=350.
         * Slot 3 has mins=40 => bar_h=24, label_y=343 => safety y=[341,361].
         * draw_line(width=1) applies 1.25px SDF feathering, so blended pixels are close
         * to UI_SUCCESS rather than bit-equal. */
        const int avg_y = 350;
        const uint32_t dash_color = resolve_color(UI_SUCCESS);
        PtcUiRect slot3 = ptc_ui_usage_day_bar_rect(0, 3);
        const uint32_t bg_color = preview_pixels[(avg_y + 3) * 1280 + slot3.x];
        int tw = measure_text("40", 12);
        int cx = slot3.x + slot3.w / 2;
        int safe_x0 = cx - tw / 2 - 6;
        int safe_x1 = cx + (tw + 1) / 2 + 6;
        int safe_left_end = cx - tw / 2 - 2;
        int safe_right_start = cx + (tw + 1) / 2 + 2;
        for (int x = safe_x0; x <= safe_x1; ++x) {
            if (x > safe_left_end && x < safe_right_start) continue;
            uint32_t px = preview_pixels[avg_y * 1280 + x];
            int dr = (int)((px >> 16) & 255) - (int)((dash_color >> 16) & 255);
            int dg = (int)((px >> 8) & 255) - (int)((dash_color >> 8) & 255);
            int db = (int)(px & 255) - (int)(dash_color & 255);
            int br = (int)((px >> 16) & 255) - (int)((bg_color >> 16) & 255);
            int bg = (int)((px >> 8) & 255) - (int)((bg_color >> 8) & 255);
            int bb = (int)(px & 255) - (int)(bg_color & 255);
            if (dr * dr + dg * dg + db * db < br * br + bg * bg + bb * bb) {
                fprintf(stderr, "FAIL: 7-day average dashed line crossed label safety zone at x=%d (dark=%d style=%d)\n",
                        x, dark, style);
                ++failed;
                break;
            }
        }
        bool saw_dash = false;
        for (int x = slot3.x; x < safe_x0; ++x) {
            uint32_t px = preview_pixels[avg_y * 1280 + x];
            int dr = (int)((px >> 16) & 255) - (int)((dash_color >> 16) & 255);
            int dg = (int)((px >> 8) & 255) - (int)((dash_color >> 8) & 255);
            int db = (int)(px & 255) - (int)(dash_color & 255);
            int br = (int)((px >> 16) & 255) - (int)((bg_color >> 16) & 255);
            int bg = (int)((px >> 8) & 255) - (int)((bg_color >> 8) & 255);
            int bb = (int)(px & 255) - (int)(bg_color & 255);
            if (dr * dr + dg * dg + db * db < br * br + bg * bg + bb * bb) {
                saw_dash = true;
                break;
            }
        }
        if (!saw_dash) {
            fprintf(stderr, "FAIL: 7-day average dashed line missing outside label safety zone (dark=%d style=%d)\n",
                    dark, style);
            ++failed;
        }
    }
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_REDEMPTION_HISTORY;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.redemption_history_available = true;
        model.redemption_history_count = 2;
        model.redemption_history[0] = (PtcRedemptionHistoryRecord){
            .redeemed_at=960, .day_index=2380, .grant_minutes=30, .effective_add_minutes=30,
            .remaining_after_available=true, .remaining_after_minutes=81, .token_version=2};
        model.redemption_history[1] = (PtcRedemptionHistoryRecord){
            .redeemed_at=990, .day_index=2380, .grant_minutes=60, .effective_add_minutes=15,
            .remaining_after_available=true, .remaining_after_minutes=96, .token_version=2};
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_account_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 172, 1172, 468}, NULL);
    }
    return failed;
}

static int check_batch8_pages_text(const PtcUiModel *baseline, int dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);

    /* 1. Safety & Preferences root (Scheme A: grouped console + UI Language bar + right dynamic preview for all 7 items) */
    for (int sel = 0; sel < 7; ++sel) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = PTC_UI_OVERLAY_NONE;
        model.selected_index = sel;
        model.activity_history_available = true;
        model.activity_history_count = 2;
        model.activity_history[0] = (PtcActivityHistoryRecord){.occurred_at = 950, .minutes = 30, .effective_minutes = 30};
        snprintf(model.activity_history[0].action, sizeof(model.activity_history[0].action), "offline_grant");
        model.activity_history[1] = (PtcActivityHistoryRecord){.occurred_at = 980, .minutes = 0, .effective_minutes = 0};
        snprintf(model.activity_history[1].action, sizeof(model.activity_history[1].action), "protection");
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        for (int c = 0; c < 6; ++c)
            failed += check_action_text(to_uirect(ptc_ui_settings_card_rect(c)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_settings_language_rect()), NULL);
        failed += check_action_text((UiRect){840, 174, 386, 454}, NULL);
    }

    /* 1b. Header language switcher badge on Child Home & all 5 Parent root tabs */
    for (int page = -1; page <= PTC_UI_PARENT_SUPPORT; ++page) {
        for (int focused = 0; focused < 2; ++focused) {
            PtcUiModel model = *baseline;
            model.view = (page < 0) ? PTC_UI_CHILD : PTC_UI_PARENT;
            model.parent_page = (page < 0) ? PTC_UI_PARENT_TODAY : page;
            model.plan_page = PTC_UI_PLAN_PAGE_ROOT;
            model.overlay = PTC_UI_OVERLAY_NONE;
            model.header_language_focused = focused != 0;
            memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
            ptc_ui_graphics_draw(&model, &theme);
            action_trace.enabled = false;
            failed += check_action_text(to_uirect(ptc_ui_header_language_rect()), NULL);
        }
    }

    /* 2. Interface Language (Scheme B: 4 full-width vertical cards side-by-side) */
    for (int sel = 0; sel < 4; ++sel) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_LANGUAGE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.overlay_selection = sel;
        model.language_preference = PTC_UI_LANGUAGE_SIMPLIFIED;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        for (int c = 0; c < 4; ++c)
            failed += check_action_text(to_uirect(ptc_ui_language_option_rect(c)), NULL);
    }

    /* 3. Unified Version & Update page: idle/current/available/failed + Repo QR modal */
    for (int scenario = 0; scenario < 4; ++scenario) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        snprintf(model.software_version, sizeof(model.software_version), "v0.9.0");
        snprintf(model.app_release_id, sizeof(model.app_release_id), "playwise-0.9.0");
        snprintf(model.backend_release_id, sizeof(model.backend_release_id), "playwise-0.9.0");
        model.hot_reload_status = PTC_UI_HOT_RELOAD_CURRENT;
        snprintf(model.repository_url, sizeof(model.repository_url), "https://github.com/selfuppen/NX-PlayWise");
        snprintf(model.gitee_repository_url, sizeof(model.gitee_repository_url), "https://gitee.com/selfuppen/nx-playwise");
        if (scenario == 0) {
            model.update_status = PTC_UPDATE_IDLE;
            model.update_check_on_startup = false;
            model.overlay_selection = 0;
        } else if (scenario == 1) {
            model.update_status = PTC_UPDATE_CURRENT;
            model.update_check_on_startup = true;
            model.overlay_selection = 0;
        } else if (scenario == 2) {
            model.update_status = PTC_UPDATE_AVAILABLE;
            model.update_check_on_startup = true;
            snprintf(model.update_version, sizeof(model.update_version), "0.3.0");
        } else {
            model.update_status = PTC_UPDATE_FAILED;
            model.update_check_on_startup = false;
            model.overlay_selection = 0;
        }
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_update_repo_qr_button_rect()), NULL);
        failed += check_action_text((UiRect){54, 170, 1172, 198}, NULL);
        failed += check_action_text((UiRect){54, 380, 1172, 126}, NULL);
        if (action_trace_has_text(ptc_ui_text(PTC_UI_T_A_CLOSE))) {
            fprintf(stderr, "FAIL: unified version & update must not show A Close button\n");
            ++failed;
        }
        if (scenario == 0 && (action_trace_has_text(ptc_ui_text(PTC_UI_T_SW_INFO_UP_TO_DATE)) ||
                              action_trace_has_text(ptc_ui_text(PTC_UI_T_MUTED)))) {
            fprintf(stderr, "FAIL: unified version & update idle state text mismatch\n");
            ++failed;
        }
    }
    for (int repo_src = 0; repo_src < 2; ++repo_src) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.update_repo_qr_open = true;
        model.software_info_repo_source = repo_src;
        snprintf(model.repository_url, sizeof(model.repository_url), "https://github.com/selfuppen/NX-PlayWise");
        snprintf(model.gitee_repository_url, sizeof(model.gitee_repository_url), "https://gitee.com/selfuppen/nx-playwise");
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_modal_action_text(to_uirect(ptc_ui_update_repo_qr_dialog_rect()),
                                          ptc_ui_text(PTC_UI_T_UPDATE_REPO_QR_TITLE));
    }
    /* 4. Online Update startup toggle off & segmented release track check */
    {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.update_status = PTC_UPDATE_IDLE;
        model.update_check_on_startup = false;
        model.update_stable_only = true;
        model.overlay_selection = 1;
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_update_action_rect(2)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_update_action_rect(3)), NULL);
        failed += check_action_text(to_uirect(ptc_ui_update_action_rect(4)), NULL);
        if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_OFF)) || action_trace_has_text(ptc_ui_text(PTC_UI_T_MUTED))) {
            fprintf(stderr, "FAIL: online update startup toggle off text mismatch\n");
            ++failed;
        }
    }
    /* 5. Reboot & overlay-changed update guidance + locked install/recover modals */
    for (int mode = 0; mode < 2; ++mode) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_ONLINE_UPDATE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.update_status = PTC_UPDATE_AVAILABLE;
        model.update_check_on_startup = true;
        model.update_size_kib = 3715;
        model.update_source = 1;
        model.update_requires_reboot = (mode == 0);
        model.update_overlay_changed = (mode == 1);
        snprintf(model.update_installed_version, sizeof(model.update_installed_version), "3.1.2-alpha");
        snprintf(model.update_version, sizeof(model.update_version), "3.2.0-beta.10");
        snprintf(model.update_notes, sizeof(model.update_notes), "%s", ptc_ui_text(PTC_UI_T_UPDATE_TRUST));
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text((UiRect){54, 170, 1172, 198}, NULL);
        failed += check_action_text((UiRect){54, 380, 1172, 126}, NULL);
        if (!action_trace_has_text(ptc_ui_text(mode == 0 ? PTC_UI_T_UPDATE_REBOOT_PILL : PTC_UI_T_UPDATE_OVERLAY_RELOAD_PILL))) {
            fprintf(stderr, "FAIL: online update reboot/overlay pill missing mode=%d\n", mode);
            ++failed;
        }
        if (mode == 0) {
            model.update_notes_open = true;
            model.update_notes_page = 0;
            ptc_ui_graphics_draw(&model, &theme);
            memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
            draw_support_overlay_surface(preview_pixels, 1280, &model);
            action_trace.enabled = false;
            failed += check_action_text((UiRect){54, 174, 340, 464}, NULL);
            model.update_notes_open = false;
            model.update_busy = true;
            model.update_status = PTC_UPDATE_INSTALLING;
            model.update_progress_stage = 3;
            model.update_progress_step = 7;
            model.update_progress_total = 13;
            ptc_ui_graphics_draw(&model, &theme);
            memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
            draw_support_overlay_surface(preview_pixels, 1280, &model);
            action_trace.enabled = false;
            failed += check_modal_action_text(to_uirect(ptc_ui_dialog_rect(860, 476)),
                                              ptc_ui_text(PTC_UI_T_UPDATE_MODAL_TITLE_INSTALL));
            model.update_status = PTC_UPDATE_RECOVERING;
            model.update_progress_stage = 4;
            model.update_progress_step = 5;
            ptc_ui_graphics_draw(&model, &theme);
            memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
            draw_support_overlay_surface(preview_pixels, 1280, &model);
            action_trace.enabled = false;
            failed += check_modal_action_text(to_uirect(ptc_ui_dialog_rect(860, 476)),
                                              ptc_ui_text(PTC_UI_T_UPDATE_MODAL_TITLE_RECOVER));
        }
    }
    for (int mode = 0; mode < 3; ++mode) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SUPPORT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_UPGRADE_FLOW;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.upgrade_flow_stage = PTC_UI_UPGRADE_FLOW_DONE;
        model.upgrade_flow_from_hot_reload = true;
        model.hot_reload_capture_restart = false;
        model.update_requires_reboot = (mode == 1);
        model.update_overlay_changed = (mode == 2);
        ptc_ui_graphics_draw(&model, &theme);
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        draw_support_overlay_surface(preview_pixels, 1280, &model);
        action_trace.enabled = false;
        failed += check_action_text(to_uirect(ptc_ui_dialog_rect(860, 476)), NULL);
        if (mode == 1 && !action_trace_has_text(ptc_ui_text(PTC_UI_T_UPGRADE_FLOW_REBOOT_TITLE))) {
            fprintf(stderr, "FAIL: upgrade flow done reboot title missing\n");
            ++failed;
        }
        if (mode == 2 && !action_trace_has_text(ptc_ui_text(PTC_UI_T_UPGRADE_FLOW_OVERLAY_TITLE))) {
            fprintf(stderr, "FAIL: upgrade flow done overlay reload title missing\n");
            ++failed;
        }
    }
    return failed;
}

static int check_child_school_next(const PtcUiModel *baseline, int dark, int style)
{
    int failed = 0;
    PtcUiModel model = *baseline;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    static const unsigned offsets[] = {0, 1, 3};
    model.school_policy.enabled = true;
    model.school_status.available = model.school_status.enabled = true;
    model.school_status.next = (PtcScheduleWindow){.active = true, .start_minute = 480, .end_minute = 720};
    for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        unsigned offset = offsets[i];
        model.school_status.next.start_day_index = model.day_index + offset;
        char expected[64];
        if (offset > 1) {
            uint16_t year;
            uint8_t month, day;
            if (!ptc_date_from_day_index(model.day_index + offset, &year, &month, &day)) return 1;
            snprintf(expected, sizeof(expected), ptc_ui_text(PTC_UI_T_CHILD_RULE_SCHOOL_DATE_FMT), (unsigned)month, (unsigned)day, 8u, 0u);
        } else {
            snprintf(expected, sizeof(expected), ptc_ui_text(offset == 1 ? PTC_UI_T_CHILD_RULE_SCHOOL_TOMORROW_FMT :
                 PTC_UI_T_CHILD_RULE_SCHOOL_NEXT_FMT), 8u, 0u);
        }
        memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        bool shown = false;
        for (int j = 0; j < action_trace.count; ++j) {
            UiRect bounds = action_trace.bounds[j];
            if (strcmp(action_trace.text[j], expected) == 0 && bounds.x >= 0 && bounds.x + bounds.width <= 1280)
                shown = true;
        }
        if (!shown) {
            fprintf(stderr, "FAIL: missing full child school next period '%s'\n", expected);
            ++failed;
        }
    }
    return failed;
}

static int check_school_details(const PtcUiModel *baseline, int dark, int style)
{
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    char school_range[64];
    snprintf(school_range, sizeof(school_range), ptc_ui_text(PTC_UI_T_DETAIL_RULE_SCHOOL_RANGE),
        8u, 0u, 12u, 0u);
    int failed = 0;
    const struct {
        PtcUiView view;
        int page;
        const char *expected;
    } cases[] = {
        {PTC_UI_CHILD, 0, "08:00-12:00"},
        {PTC_UI_PARENT, 0, "08:00-12:00"},
        {PTC_UI_PARENT, 1, school_range},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        PtcUiModel model = *baseline;
        model.view = cases[i].view;
        model.parent_page = PTC_UI_PARENT_TODAY;
        model.school_policy.enabled = true;
        model.school_status.available = model.school_status.enabled = true;
        model.school_policy.week[ptc_weekday_from_day_index(model.day_index)] =
            (PtcSchoolDay){1, {{480, 720}}};
        if (!ptc_ui_open_home_details_page(&model, cases[i].page)) {
            fprintf(stderr, "FAIL: cannot open school details view=%d page=%d\n", model.view, cases[i].page);
            ++failed;
            continue;
        }
        model.rendered_overlay = model.overlay;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        memset(&action_trace, 0, sizeof(action_trace));
        action_trace.enabled = true;
        ptc_ui_graphics_draw(&model, &theme);
        action_trace.enabled = false;
        if (!action_trace_has_text(cases[i].expected)) {
            fprintf(stderr, "FAIL: missing school hours '%s' view=%d page=%d\n",
                cases[i].expected, model.view, cases[i].page);
            ++failed;
        }
    }
    return failed;
}

static int check_wrapped_paragraph_rendered(const char *paragraph, const char *context)
{
    char all[8192] = "";
    char compact[1024] = "";
    size_t used = 0, cu = 0;
    for (int i = 0; i < action_trace.count; ++i)
        for (const char *p = action_trace.text[i]; *p && used + 1 < sizeof(all); ++p)
            if (*p != ' ' && *p != '\n' && *p != '\t') all[used++] = *p;
    all[used] = '\0';
    for (const char *p = paragraph; *p && cu + 1 < sizeof(compact); ++p)
        if (*p != ' ' && *p != '\n' && *p != '\t') compact[cu++] = *p;
    compact[cu] = '\0';
    if (!strstr(all, compact)) {
        fprintf(stderr, "FAIL: wrapped paragraph missing/clipped (%s): %s\n", context, paragraph);
        return 1;
    }
    return 0;
}

static int check_lan_remote_scenes(const PtcUiModel *baseline)
{
    static const PtcUiTextId states[] = {PTC_UI_T_LAN_OFF, PTC_UI_T_LAN_INSTALL_MISSING,
        PTC_UI_T_LAN_WAIT_NETWORK, PTC_UI_T_LAN_LISTENING, PTC_UI_T_LAN_LISTENING,
        PTC_UI_T_LAN_VERSION_MISMATCH};
    uint8_t fixture[PTC_UI_LAN_QR_BUFFER_SIZE], scratch[PTC_UI_LAN_QR_BUFFER_SIZE];
    if (!qrcodegen_encodeText("http://192.168.1.25:8787/#d=fixture&k="
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            scratch, fixture, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
            PTC_UI_LAN_QR_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return 1;
    int failed = 0;
    PtcUiLanguagePreference saved_lang = ptc_ui_language_get_resolved();
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        for (int variant = 0; variant < 2 * PTC_UI_THEME_STYLE_COUNT; ++variant) {
            int dark = variant % 2;
            PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                (PtcUiThemeStyle)(variant / 2), PTC_UI_SYSTEM_THEME_UNAVAILABLE);
            PtcUiModel model = *baseline;
            model.view = PTC_UI_PARENT;
            model.parent_page = PTC_UI_PARENT_SETTINGS;
            model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NONE;
            model.lan_config_valid = true;
            model.lan_port = 8787;
            model.lan_nsp_installed = model.lan_web_ready = true;
            for (int index = 6; index <= 7; ++index) {
                model.selected_index = index;
                memset(&action_trace, 0, sizeof(action_trace));
                action_trace.enabled = true;
                failed += !ptc_ui_graphics_draw(&model, &theme);
                action_trace.enabled = false;
                failed += check_action_text(to_uirect(ptc_ui_settings_language_rect()), ptc_ui_text(PTC_UI_T_UI_LANGUAGE_BILINGUAL));
                failed += check_action_text(to_uirect(ptc_ui_settings_lan_rect()), ptc_ui_text(PTC_UI_T_LAN_QUICK_TITLE));
            }

            model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_LAN_REMOTE;
            model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
            for (unsigned state = 0; state < sizeof(states) / sizeof(states[0]); ++state) {
                model.lan_enabled = model.lan_boot2_enabled = state >= 2;
                model.lan_running = state >= 2 && state != 5;
                model.lan_nsp_installed = model.lan_web_ready = state != 1;
                model.lan_version_mismatch = state == 5;
                model.lan_qr_visible = state == 4;
                model.lan_qr_matrix = model.lan_qr_visible ? fixture : NULL;
                model.overlay_selection = PTC_UI_LAN_REMOTE_QR;
                snprintf(model.lan_display_url, sizeof(model.lan_display_url), "%s",
                         (state == 3 || state == 4) ? "http://192.168.1.25:8787/" : "");
                snprintf(model.lan_runtime_state, sizeof(model.lan_runtime_state), "%s",
                         state == 2 ? "waiting_network" : (state == 3 || state == 4) ? "listening" : "");
                snprintf(model.lan_feedback, sizeof(model.lan_feedback), "%s", ptc_ui_text(PTC_UI_T_LAN_RESTART_REQUIRED));
                failed += !ptc_ui_graphics_draw(&model, &theme);
                memset(&action_trace, 0, sizeof(action_trace));
                action_trace.enabled = true;
                draw_overlay(preview_pixels, SCREEN_WIDTH, &model);
                action_trace.enabled = false;
                PtcUiTextId titles[] = {PTC_UI_T_LAN_TOGGLE, PTC_UI_T_LAN_PORT,
                    model.lan_qr_visible ? PTC_UI_T_LAN_QR_HIDE : PTC_UI_T_LAN_QR_SHOW, PTC_UI_T_LAN_ROTATE};
                failed += check_action_text(to_uirect(ptc_ui_lan_remote_warning_rect()),
                                            ptc_ui_text(PTC_UI_T_LAN_EXPERIMENTAL_BADGE));
                failed += check_wrapped_paragraph_rendered(
                    ptc_ui_text(PTC_UI_T_LAN_EXPERIMENTAL_WARNING), "LAN overlay banner");
                for (int i = 0; i < PTC_UI_LAN_REMOTE_ACTION_COUNT; ++i)
                    failed += check_action_text(to_uirect(ptc_ui_lan_remote_action_rect(i)), ptc_ui_text(titles[i]));
                failed += check_action_text(to_uirect(ptc_ui_lan_remote_summary_rect()), NULL);
                failed += check_action_text(to_uirect(ptc_ui_lan_remote_pairing_rect()), ptc_ui_text(PTC_UI_T_LAN_PAIRING));
                if (!action_trace_has_text(ptc_ui_text(states[state]))) {
                    fprintf(stderr, "FAIL: LAN state not rendered, language=%d dark=%d state=%u\n", lang, dark, state);
                    ++failed;
                }
                for (int i = 0; i < action_trace.count; ++i) {
                    if (strstr(action_trace.text[i], "#d=") || strstr(action_trace.text[i], "&k=")) {
                        fprintf(stderr, "FAIL: pairing fragment rendered as text\n");
                        ++failed;
                    }
                }
                PtcUiRect qr = ptc_ui_lan_remote_qr_rect();
                int size = qrcodegen_getSize(fixture);
                int scale = qr.w / (size + 8);
                int x = qr.x + (qr.w - (size + 8) * scale) / 2;
                int y = qr.y + (qr.h - (size + 8) * scale) / 2;
                bool white_paper = preview_pixels[y * SCREEN_WIDTH + x] == resolve_color(UI_QR_PAPER);
                bool black_finder = preview_pixels[(y + 4 * scale) * SCREEN_WIDTH + x + 4 * scale] ==
                    resolve_color(UI_QR_MODULE);
                if (model.lan_qr_visible != (white_paper && black_finder)) {
                    fprintf(stderr, "FAIL: LAN QR visibility or polarity, language=%d dark=%d state=%u\n", lang, dark, state);
                    ++failed;
                }
            }
        }
    }
    ptc_ui_language_set_resolved(saved_lang);
    return failed;
}

static void capture_stage5_scene(PtcUiModel *model, const PtcUiThemeView *theme, bool overlay_only)
{
    model->rendered_overlay = model->overlay;
    model->overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
    memset(&action_trace, 0, sizeof(action_trace));
    action_trace.enabled = !overlay_only;
    ptc_ui_graphics_draw(model, theme);
    if (overlay_only) {
        action_trace.enabled = true;
        draw_overlay(preview_pixels, SCREEN_WIDTH, model);
    }
    action_trace.enabled = false;
}

static int check_stage5_settings_and_support(const PtcUiModel *baseline, bool dark, int style)
{
    int failed = 0;
    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
    PtcUiModel model = *baseline;
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SETTINGS;
    model.overlay = PTC_UI_OVERLAY_THEME;
    model.overlay_selection = 4;
    capture_stage5_scene(&model, &theme, true);
    for (int i = 0; i < 3; ++i) failed += check_plan_focus(ptc_ui_theme_option_rect(i), false);
    for (int i = 0; i < PTC_UI_THEME_STYLE_COUNT; ++i) {
        PtcUiRect card = ptc_ui_theme_style_rect(i);
        failed += check_plan_focus(card, i == 1);
        failed += check_action_text(to_uirect(card), NULL);
    }

    model.overlay = PTC_UI_OVERLAY_LANGUAGE;
    model.overlay_selection = PTC_UI_LANGUAGE_ENGLISH;
    capture_stage5_scene(&model, &theme, true);
    for (int i = 0; i < 4; ++i)
        failed += check_plan_focus(ptc_ui_language_option_rect(i), i == model.overlay_selection);

    model.view = PTC_UI_SETUP;
    model.overlay = PTC_UI_OVERLAY_NONE;
    model.setup_focus = 0;
    for (int step = PTC_UI_SETUP_PREPARE; step <= PTC_UI_SETUP_CONFIRM; ++step) {
        model.setup_step = (PtcUiSetupStep)step;
        ptc_ui_setup_record_issue(&model, PTC_UI_SETUP_ISSUE_PROGRESS, PTC_ERR_STORAGE_WRITE_FAILED);
        snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_SAVE_SESSION_ONLY));
        capture_stage5_scene(&model, &theme, false);
        failed += check_action_text(to_uirect(ptc_ui_setup_primary_rect()), NULL);
        failed += check_action_text(to_uirect(ptc_ui_setup_back_rect()), NULL);
        failed += check_plan_focus(ptc_ui_setup_primary_rect(), true);
        if (step == PTC_UI_SETUP_PARENT) {
            failed += check_action_text(to_uirect(ptc_ui_setup_eye_care_rect()),
                ptc_ui_text(PTC_UI_T_SETUP_EYE_CARE_LABEL));
            failed += check_action_text(to_uirect(ptc_ui_setup_bedtime_rect()),
                ptc_ui_text(PTC_UI_T_SETUP_BEDTIME_LABEL));
            failed += check_action_text(to_uirect(ptc_ui_setup_notifications_rect()),
                ptc_ui_text(PTC_UI_T_ALERT_PREFERENCES));
            failed += check_action_text(to_uirect(ptc_ui_setup_lan_remote_rect()),
                ptc_ui_text(PTC_UI_T_SETUP_LAN_TITLE));
            failed += check_wrapped_paragraph_rendered(
                ptc_ui_text(PTC_UI_T_SETUP_LAN_HINT), "Setup step 2 LAN card");
        }
    }
    model.setup_step = PTC_UI_SETUP_PREPARE;
    ptc_ui_open_setup_pctl_help(&model);
    capture_stage5_scene(&model, &theme, true);
    for (int i = 0; i < 6; ++i)
        failed += check_plan_focus(ptc_ui_setup_pctl_step_rect(i), i == model.overlay_selection);
    if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_SETUP_PCTL_HELP_TITLE))) {
        fprintf(stderr, "FAIL S04 parental controls help title\n");
        ++failed;
    }

    model = *baseline;
    model.view = PTC_UI_SETUP;
    model.setup_options_loaded = model.setup_review_active = model.setup_wizard_completed = true;
    model.setup_review_selection = 1;
    snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_REVIEW_UNSAVED));
    capture_stage5_scene(&model, &theme, false);
    failed += check_action_text((UiRect){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT}, ptc_ui_text(PTC_UI_T_SETUP_REVIEW_TITLE));
    failed += check_plan_focus(ptc_ui_setup_review_rect(0), false);
    failed += check_plan_focus(ptc_ui_setup_review_rect(1), true);

    model = *baseline;
    model.view = PTC_UI_ERROR;
    snprintf(model.result_type, sizeof(model.result_type), "offline_code");
    snprintf(model.message, sizeof(model.message), "%s", ptc_ui_text(PTC_UI_T_THE_REDEMPTION_WAS_UNSUCCESSFUL_AND_THE_GRANT));
    snprintf(model.feedback_detail, sizeof(model.feedback_detail), "%s",
             ptc_ui_text(PTC_UI_T_ENVIRONMENT_DETAILS_ARE_TEMPORARILY_UNAVAILABLE_DIAGNOSTICS_CA));
    capture_stage5_scene(&model, &theme, false);
    failed += check_action_text((UiRect){214, 148, 852, 444}, ptc_ui_text(PTC_UI_T_GRANT_CODE_PROCESSING_FAILED));

    model = *baseline;
    model.view = PTC_UI_PARENT;
    model.parent_page = PTC_UI_PARENT_SUPPORT;
    model.recent_events_available = false;
    model.recent_event_count = 0;
    model.update_status = PTC_UPDATE_AVAILABLE;
    snprintf(model.update_version, sizeof(model.update_version), "3.2.0-beta.10");
    snprintf(model.result_type, sizeof(model.result_type), "status");
    snprintf(model.result_status, sizeof(model.result_status), "error");
    capture_stage5_scene(&model, &theme, false);
    failed += check_action_text((UiRect){842, 176, 384, 452}, ptc_ui_text(PTC_UI_T_RECENT_EVENTS));
    if (!action_trace_has_text(ptc_ui_text(PTC_UI_T_UPDATE_BADGE)) ||
        !action_trace_has_text(ptc_ui_text(PTC_UI_T_SUPPORT_EVENTS_UNREAD_BADGE)) ||
        !action_trace_has_text(ptc_ui_text(PTC_UI_T_REFRESH_FAILED))) {
        fprintf(stderr, "FAIL S05 update badge or unread events\n");
        ++failed;
    }
    PtcUiRect badge = ptc_ui_update_badge_rect(&model);
    failed += check_action_text(to_uirect(badge), NULL);

    if (plan_contrast(resolve_color(UI_FOCUS), resolve_color(UI_PAGE)) < 3.0 ||
        plan_contrast(resolve_color(UI_DANGER), resolve_color(UI_DANGER_SOFT)) < 4.5 ||
        plan_contrast(resolve_color(UI_WARNING_TEXT), resolve_color(UI_WARNING_SOFT)) < 4.5 ||
        plan_contrast(resolve_color(UI_SUCCESS), resolve_color(UI_SUCCESS_SOFT)) < 4.5 ||
        plan_contrast(resolve_color(UI_ON_ACCENT), resolve_color(UI_ACCENT)) < 4.5) {
        fprintf(stderr, "FAIL I02 stage 5 semantic contrast\n");
        ++failed;
    }
    return failed;
}

static int check_stage5_scenes(const PtcUiModel *baseline)
{
    int failed = check_lan_remote_scenes(baseline);
    PtcUiLanguagePreference saved = ptc_ui_language_get_resolved();
    int combinations = 0;
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        for (int dark = 0; dark < 2; ++dark) {
            for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
                int grant = check_batch5_pages_text(baseline, dark, style);
                int support = check_batch6_pages_text(baseline, dark, style);
                int settings = check_batch8_pages_text(baseline, dark, style);
                int stage = check_stage5_settings_and_support(baseline, dark, style);
                int errors = grant + support + settings + stage;
                if (errors) fprintf(stderr, "FAIL stage 5 lang=%d dark=%d style=%d input/grant=%d support=%d settings=%d extra=%d\n",
                                    lang, dark, style, grant, support, settings, stage);
                failed += errors;
                ++combinations;
            }
        }
    }
    ptc_ui_language_set_resolved(saved);
    printf("%s stage 5 S01-S05 / I01-I02: %d combinations, %d errors\n",
           failed ? "FAIL" : "PASS", combinations, failed);
    return failed;
}

static int check_action_confirmations(const PtcUiModel *baseline, const char *directory)
{
    int failed = 0;
    ptc_mkdir(directory);
    for (int lang = PTC_UI_LANGUAGE_SIMPLIFIED; lang <= PTC_UI_LANGUAGE_ENGLISH; ++lang) {
        ptc_ui_language_set_resolved((PtcUiLanguagePreference)lang);
        char folder[512];
        snprintf(folder, sizeof(folder), "%s/lang-%d", directory, lang);
        ptc_mkdir(folder);
        for (int dark = 0; dark < 2; ++dark) {
            for (int style = 0; style < PTC_UI_THEME_STYLE_COUNT; ++style) {
                ptc_ui_theme_set_style((PtcUiThemeStyle)style);
                failed += check_today_quick_add(baseline, dark, style);
                failed += check_weekly_page_text(baseline, dark, style);
                failed += check_batch3_pages_text(baseline, dark, style);
                failed += check_batch4_pages_text(baseline, dark, style);
                failed += check_batch5_pages_text(baseline, dark, style);
                failed += check_batch6_pages_text(baseline, dark, style);
                failed += check_child_school_next(baseline, dark, style);
                failed += check_school_details(baseline, dark, style);
                failed += check_batch8_pages_text(baseline, dark, style);
                for (int state = 0; state < 5; ++state) {
                    PtcUiModel model = *baseline;
                    model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_SETTINGS;
                    model.overlay = PTC_UI_OVERLAY_NONE; model.selected_index = 0;
                    model.album_restriction_state = state;
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                    ptc_ui_graphics_draw(&model, &theme);
                    action_trace.enabled = false;
                    failed += check_action_text(to_uirect(ptc_ui_settings_card_rect(4)), ptc_ui_text(PTC_UI_T_HOMEBREW_ACCESS));
                    if (style == 0 && state == PTC_ALBUM_RESTRICTION_EXTERNAL)
                        failed |= save_preview(folder, "settings", "pin-and-homebrew", &model, dark);
                }
                for (int stale = 0; stale < 2; ++stale) {
                    PtcUiModel model = *baseline;
                    model.view = PTC_UI_PARENT; model.parent_page = PTC_UI_PARENT_PLAN;
                    model.plan_page = PTC_UI_PLAN_PAGE_ROOT; model.overlay = PTC_UI_OVERLAY_NONE;
                    model.status_loaded = !stale;
                    model.bedtime_active = model.dock_restriction_active = !stale;
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                    ptc_ui_graphics_draw(&model, &theme);
                    action_trace.enabled = false;
                    /* The first three cards also draw between-card priority
                     * annotations. Here exercise the four compact cards. */
                    for (int card = 3; card < 7; ++card)
                        failed += check_action_text(to_uirect(ptc_ui_plan_card_rect(card)), NULL);
                    if (style == 0) failed |= save_preview(folder, "settings", stale ? "compact-pending" : "compact-active", &model, dark);
                }
                for (int operation = 0; operation < 4; ++operation) {
                    PtcUiModel model = *baseline;
                    model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_CONFIRM;
                    model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
                    model.confirm_hold_required = true;
                    model.played_minutes_available = operation != 1;
                    model.played_minutes = 225;
                    model.operation = operation < 2 ? PTC_UI_OPERATION_RESTORE_CONFIG_BACKUP :
                        operation == 2 ? PTC_UI_OPERATION_SET_TODAY_LIMIT : PTC_UI_OPERATION_SAVE_BEDTIME;
                    model.draft_minutes = 60;
                    model.config_groups = 256;
                    snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(operation < 2 ?
                        PTC_UI_T_CONFIG_BACKUP_IMPORT : operation == 2 ? PTC_UI_T_SET_TODAY_LIMIT : PTC_UI_T_BEDTIME));
                    snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", operation < 2 ?
                        ptc_ui_text(PTC_UI_T_CONFIG_BACKUP_NON_POLICY) : "");
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                    ptc_ui_graphics_draw(&model, &theme);
                    action_trace.enabled = false;
                    bool generic = false, bedtime = false, limit = false;
                    for (int i = 0; i < action_trace.count; ++i) {
                        const char *text = action_trace.text[i];
                        generic |= !strcmp(text, ptc_ui_text(PTC_UI_T_PLEASE_MAKE_SURE_YOU_UNDERSTAND_THE_IMPACT));
                        bedtime |= !strcmp(text, ptc_ui_text(PTC_UI_T_ENTER_BEDTIME_RESTRICTIONS_IMMEDIATELY_AFTER_SAVING)) ||
                            !strcmp(text, ptc_ui_text(PTC_UI_T_MAY_ENTER_BEDTIME_RESTRICTIONS_IMMEDIATELY_AFTER_SAVING));
                        limit |= strstr(text, ptc_ui_text(PTC_UI_T_NEW_REMAINING)) != NULL;
                        if (operation < 2 && (!strcmp(text, ptc_ui_text(PTC_UI_T_THE_NEW_QUOTA_SHALL_NOT_BE_HIGHER)) ||
                            !strcmp(text, ptc_ui_text(PTC_UI_T_PLAY_MAY_BE_RESTRICTED_IMMEDIATELY_AFTER_OPERATION)))) ++failed;
                    }
                    if ((operation < 2 && !generic) || (operation == 2 && !limit) || (operation == 3 && !bedtime)) {
                        fprintf(stderr, "FAIL: confirmation lang=%d operation=%d generic=%d limit=%d bedtime=%d\n",
                            lang, operation, generic, limit, bedtime); ++failed;
                    }
                    if (style == 0 && operation != 1) {
                        const char *name = operation == 0 ? "preferences-confirm" : operation == 2 ? "limit-confirm" : "bedtime-confirm";
                        failed |= save_preview(folder, "settings", name, &model, dark);
                    }
                }
                for (int option = 0; option < PTC_UI_SETUP_OPTION_COUNT; ++option) {
                    PtcUiModel review = *baseline;
                    review.view = PTC_UI_SETUP;
                    review.overlay = PTC_UI_OVERLAY_NONE;
                    review.setup_options_loaded = review.setup_review_active = review.setup_wizard_completed = true;
                    review.setup_review_selection = option % 4;
                    memset(review.setup_option_versions, 0, sizeof(review.setup_option_versions));
                    for (int i = 0; i < option; ++i) review.setup_option_versions[i] = ptc_ui_setup_option_revision(i);
                    snprintf(review.message, sizeof(review.message), "%s", ptc_ui_text(PTC_UI_T_SETUP_REVIEW_UNSAVED));
                    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                    ptc_ui_graphics_draw(&review, &theme);
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    draw_setup(preview_pixels, 1280, &review);
                    action_trace.enabled = false;
                    failed += check_action_text((UiRect){0, 0, 1280, 720}, ptc_ui_text(PTC_UI_T_SETUP_REVIEW_TITLE));
                    if (option == PTC_UI_SETUP_OPTION_LAN_REMOTE)
                        failed += check_wrapped_paragraph_rendered(
                            ptc_ui_text(PTC_UI_T_LAN_EXPERIMENTAL_WARNING), "Setup review LAN warning");
                    if (style == 0 && option == PTC_UI_SETUP_OPTION_NOTIFICATIONS)
                        failed |= save_preview(folder, "setup", "setup-review", &review, dark);
                }
                PtcUiModel block = *baseline;
                block.view = PTC_UI_PARENT;
                block.parent_page = PTC_UI_PARENT_PLAN;
                block.plan_page = PTC_UI_PLAN_PAGE_BEDTIME;
                block.bedtime_section = PTC_UI_BEDTIME_SCHOOL;
                PtcUiThemeView block_theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                    (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                for (int date = 0; date < 2; ++date) {
                    block.draft_school_policy.date_mode = date ? PTC_BEDTIME_OVERRIDE_CUSTOM : PTC_BEDTIME_OVERRIDE_INHERIT;
                    ptc_ui_graphics_draw(&block, &block_theme);
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    draw_parent_plan_surface(preview_pixels, 1280, &block);
                    action_trace.enabled = false;
                    failed += check_action_text(to_uirect(ptc_ui_block_primary_track_rect()), NULL);
                    failed += check_action_text((UiRect){54, 172, 768, 460}, NULL);
                    failed += check_action_text((UiRect){838, 172, 388, 460}, NULL);
                    if (action_trace_has_text(ptc_ui_text(PTC_UI_T_SCHOOL_EDIT_DATES_SHORT)) != (date != 0)) {
                        fprintf(stderr, "FAIL: school date edit visibility lang=%d date=%d\n", lang, date);
                        ++failed;
                    }
                }
                block.overlay = block.rendered_overlay = PTC_UI_OVERLAY_BEDTIME_LEAVE;
                block.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
                block.bedtime_switch_pending = true;
                snprintf(block.overlay_title, sizeof(block.overlay_title),
                    ptc_ui_text(PTC_UI_T_SAVE_S_DRAFT_BEFORE_SWITCHING), ptc_ui_text(PTC_UI_T_SCHOOL_TITLE));
                snprintf(block.overlay_body, sizeof(block.overlay_body), "%s",
                    ptc_ui_text(PTC_UI_T_SAVE_AND_SWITCH_ABANDON_AND_SWITCH_OR));
                memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                draw_plan_overlay_surface(preview_pixels, 1280, &block);
                action_trace.enabled = false;
                failed += check_action_text(to_uirect(ptc_ui_dialog_for(block.overlay)), NULL);

                const PtcUiTextId notification_results[] = {PTC_UI_T_NOTICE_TEST_NEEDS_CONFIG,
                    PTC_UI_T_NOTICE_TEST_SENT, PTC_UI_T_NOTICE_PROBED, PTC_UI_T_NOTICE_TEST_FAILED,
                    PTC_UI_T_NOTICE_RESULT_IDLE, PTC_UI_T_REASON_NOTICE_PREPARE_FAILED,
                    PTC_UI_T_REASON_NOTICE_PREPARED, PTC_UI_T_REASON_NOTICE_SAVE_FAILED,
                    PTC_UI_T_NOTICE_PROBED_NEED_HIDE, PTC_UI_T_NOTICE_PROBED_MISSING};
                for (int scenario = 0; scenario < (int)(sizeof(notification_results) / sizeof(notification_results[0])); ++scenario)
                for (int preview = 0; preview < 2; ++preview) {
                    PtcUiModel model = *baseline;
                    model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
                    model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
                    model.reason_notifications_enabled = scenario != 0;
                    model.reason_external_notifications = scenario == 0 ? 0 : scenario == 3 ? -1 : 1;
                    model.overlay_selection = scenario % PTC_UI_NOTIFICATION_OPTION_COUNT;
                    model.notification_preview = preview;
                    model.notification_checked = scenario == 2 || scenario >= 8;
                    model.reason_overlay_installed = scenario != 0 && scenario != 9;
                    model.reason_detail_ready = scenario == 2 || scenario == 6;
                    model.reason_preload_supported = scenario == 3 || scenario == 7 || scenario == 8;
                    model.reason_overlay_preload_enabled = scenario == 7;
                    model.reason_preload_state = scenario == 7 ? 1 : 0;
                    model.reason_app_muted = scenario == 5;
                    if (model.reason_preload_supported)
                        snprintf(model.reason_manager_label, sizeof(model.reason_manager_label), "Ultrahand 2.5.3");
                    snprintf(model.reason_test_message, sizeof(model.reason_test_message), "%s",
                        scenario == 4 ? "" : ptc_ui_text(notification_results[scenario]));
                    snprintf(model.reason_overlay_shortcut, sizeof(model.reason_overlay_shortcut), "%s",
                        scenario == 0 || scenario >= 8 ? "" : scenario == 3 ? "ZL＋ZR＋↓＋−" : "L＋↓");
                    snprintf(model.overlay_title, sizeof(model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_ALERT_PREFERENCES));
                    snprintf(model.overlay_body, sizeof(model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_REASON_NOTICE_EXPERIMENT));
                    PtcUiThemeView theme = ptc_ui_theme_make_styled_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                        (PtcUiThemeStyle)style, PTC_UI_SYSTEM_THEME_UNAVAILABLE);
                    ptc_ui_graphics_draw(&model, &theme);
                    memset(&action_trace, 0, sizeof(action_trace)); action_trace.enabled = true;
                    draw_support_overlay_surface(preview_pixels, 1280, &model);
                    action_trace.enabled = false;
                    /* Native prompt text is deliberately composited beneath both
                       side-by-side 16:9 simulated Switch screens. Check both
                       illustrations and the surrounding settings page independently. */
                    PtcUiRect screen0 = ptc_ui_notification_preview_screen_rect(0);
                    PtcUiRect screen1 = ptc_ui_notification_preview_screen_rect(1);
                    bool title_on_left0 = false, title_on_left1 = false, brief_entry_visible = false;
                    char entry[128];
                    snprintf(entry, sizeof(entry), "%s%s", model.reason_overlay_shortcut,
                        ptc_ui_text(model.reason_overlay_shortcut[0] ? PTC_UI_T_NOTIFY_SHORTCUT : PTC_UI_T_NOTIFY_OPEN));
                    for (int i = 0; i < action_trace.count; ++i) {
                        UiRect b = action_trace.bounds[i];
                        if (ptc_ui_rect_contains(screen0, b.x, b.y)) {
                            if (!strcmp(action_trace.text[i], ptc_ui_text(PTC_UI_T_NOTIFY_TITLE)) &&
                                b.x + b.width < screen0.x + screen0.w / 2 &&
                                b.y + b.height < screen0.y + screen0.h / 3)
                                title_on_left0 = true;
                            action_trace.bounds[i] = (UiRect){-2000, -2000, 0, 0};
                        } else if (ptc_ui_rect_contains(screen1, b.x, b.y)) {
                            if (!strcmp(action_trace.text[i], ptc_ui_text(PTC_UI_T_NOTIFY_TITLE)) &&
                                b.x + b.width < screen1.x + screen1.w / 2 &&
                                b.y + b.height < screen1.y + screen1.h / 3)
                                title_on_left1 = true;
                            if (!strcmp(action_trace.text[i], entry)) brief_entry_visible = true;
                            action_trace.bounds[i] = (UiRect){-2000, -2000, 0, 0};
                        }
                    }
                    if (!title_on_left0 || !title_on_left1 || !brief_entry_visible) {
                        fprintf(stderr, "FAIL: notification preview lang=%d scenario=%d detail=%d brief=%d entry=%d\n",
                                lang, scenario, title_on_left0, title_on_left1, brief_entry_visible);
                        ++failed;
                    }
                    failed += check_action_text((UiRect){54, 168, 1172, 476}, NULL);
                    for (int i = 0; i < 3; ++i)
                        failed += check_action_text(to_uirect(ptc_ui_notification_info_rect(i)), NULL);
                    failed += check_action_text(to_uirect(ptc_ui_notification_verification_rect()), NULL);
                    /* Every Scheme B paragraph must survive wrapping without losing
                       its end to max-lines clipping. Compare without wrap whitespace. */
                    char all[8192] = "";
                    size_t used = 0;
                    for (int i = 0; i < action_trace.count; ++i)
                        for (const char *p = action_trace.text[i]; *p && used + 1 < sizeof(all); ++p)
                            if (*p != ' ' && *p != '\n' && *p != '\t') all[used++] = *p;
                    all[used] = '\0';
                    PtcUiTextId detail_title = !model.reason_overlay_installed ? PTC_UI_T_NOTICE_GUIDE_MISSING_TITLE :
                        model.reason_detail_ready ? PTC_UI_T_NOTICE_GUIDE_READY_TITLE :
                        scenario == 7 ? PTC_UI_T_NOTICE_GUIDE_PRELOAD_TITLE :
                        model.reason_preload_supported ? PTC_UI_T_NOTICE_GUIDE_HIDE_TITLE_2WAY :
                        PTC_UI_T_NOTICE_GUIDE_HIDE_TITLE_1WAY;
                    PtcUiTextId detail_body = !model.reason_overlay_installed ? PTC_UI_T_NOTICE_GUIDE_MISSING_BODY :
                        model.reason_detail_ready ? PTC_UI_T_NOTICE_GUIDE_READY_BODY :
                        scenario == 7 ? PTC_UI_T_NOTICE_GUIDE_PRELOAD_BODY :
                        scenario == 8 ? PTC_UI_T_NOTICE_GUIDE_HIDE_2WAY_NOCOMBO :
                        scenario == 3 ? PTC_UI_T_NOTICE_GUIDE_HIDE_2WAY_COMBO : PTC_UI_T_NOTICE_GUIDE_HIDE_1WAY_COMBO;
                    PtcUiTextId paragraphs[] = {
                        PTC_UI_T_NOTICE_SUBTITLE_B,
                        PTC_UI_T_NOTICE_CARD1_TITLE, detail_title, detail_body,
                        PTC_UI_T_NOTICE_CARD2_TITLE,
                        scenario == 0 ? PTC_UI_T_NOTICE_BRIEF_GUIDE_OFF :
                        scenario == 3 ? PTC_UI_T_NOTICE_BRIEF_GUIDE_UNAVAILABLE :
                        scenario == 5 ? PTC_UI_T_NOTICE_PROBED_MUTED : PTC_UI_T_NOTICE_CARD2_DESC,
                        scenario == 8 ? PTC_UI_T_NOTICE_BRIEF_TIP_SUGGEST : PTC_UI_T_NOTICE_CARD2_TITLE,
                        model.notification_checked ? PTC_UI_T_NOTICE_RECHECK : PTC_UI_T_NOTICE_PROBE,
                        PTC_UI_T_NOTICE_TEST, PTC_UI_T_NOTICE_FOOTER_SAFE,
                        notification_results[scenario]
                    };
                    for (unsigned i = 0; i < sizeof(paragraphs)/sizeof(paragraphs[0]); ++i) {
                        char required[1024], formatted[512]; size_t count = 0;
                        const char *paragraph = ptc_ui_text(paragraphs[i]);
                        if (paragraphs[i] == PTC_UI_T_NOTICE_GUIDE_HIDE_2WAY_COMBO ||
                            paragraphs[i] == PTC_UI_T_NOTICE_GUIDE_HIDE_1WAY_COMBO) {
                            snprintf(formatted, sizeof(formatted), paragraph,
                                model.reason_overlay_shortcut, model.reason_overlay_shortcut);
                            paragraph = formatted;
                        }
                        for (const char *p = paragraph; *p && count + 1 < sizeof(required); ++p)
                            if (*p != ' ' && *p != '\n' && *p != '\t') required[count++] = *p;
                        required[count] = '\0';
                        if (!strstr(all, required)) {
                            fprintf(stderr, "FAIL: notification paragraph clipped lang=%d key=%u\n", lang, (unsigned)paragraphs[i]);
                            ++failed;
                        }
                    }
                    for (int i = 0; i < action_trace.count; ++i)
                        if (!strcmp(action_trace.text[i], ptc_ui_text(PTC_UI_T_SOUND_EFFECTS))) {
                            fprintf(stderr, "FAIL: removed sound setting visible lang=%d\n", lang); ++failed;
                        }
                    if (style == 0 && scenario == 1)
                        failed |= save_preview(folder, "settings", "notifications", &model, dark);
                }
            }
        }
    }
    fprintf(stderr, "%s: measured settings badges and generic/policy hold confirmations in three languages, four styles, two themes\n", failed ? "FAIL" : "PASS");
    return failed != 0;
}

static void localize_preview_baseline(PtcUiModel *model)
{
    snprintf(model->command_name, sizeof(model->command_name), "%s", ptc_ui_text(PTC_UI_T_REFRESH_STATUS));
    snprintf(model->transport_label, sizeof(model->transport_label), "%s", ptc_ui_text(PTC_UI_T_TRANSPORT_IPC));
    snprintf(model->message, sizeof(model->message), "%s", ptc_ui_text(PTC_UI_T_TODAY_S_STATUS_HAS_BEEN_UPDATED));
}

static int render_parent_pin_error_previews(const char *directory, const PtcUiModel *base)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *base;
        model.view = PTC_UI_CHILD;
        model.overlay = PTC_UI_OVERLAY_AUTH_ERROR;
        model.auth_error_parent_entry = true;
        snprintf(model.auth_error_title, sizeof(model.auth_error_title), "%s", ptc_ui_text(PTC_UI_T_PIN_IS_INCORRECT));
        snprintf(model.auth_error_message, sizeof(model.auth_error_message), "%s", ptc_ui_text(PTC_UI_T_PARENT_PIN_ERROR_CHOICE));
        failed |= save_preview(directory, "settings", "parent-pin-error", &model, dark);
        model.auth_cooldown_seconds = 30;
        snprintf(model.auth_error_title, sizeof(model.auth_error_title), "%s", ptc_ui_text(PTC_UI_T_PIN_TEMPORARILY_LOCKED));
        snprintf(model.auth_error_message, sizeof(model.auth_error_message), "%s", ptc_ui_text(PTC_UI_T_TOO_MANY_PIN_ERRORS_PLEASE_WAIT_FOR));
        failed |= save_preview(directory, "settings", "parent-pin-cooldown", &model, dark);
    }
    return failed;
}

static int check_rules_explain_cards(const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
            PTC_UI_SYSTEM_THEME_UNAVAILABLE);
        for (int kind = 0; kind < 2; ++kind) {
            PtcUiModel m = *baseline;
            m.view = PTC_UI_PARENT;
            m.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
            if (kind == 0) {
                m.overlay = PTC_UI_OVERLAY_HOME_DETAILS;
                m.rendered_overlay = PTC_UI_OVERLAY_HOME_DETAILS;
                m.home_details_page = 1;
                m.rules_dialog_open = true;
            } else {
                m.parent_page = PTC_UI_PARENT_PLAN;
                m.plan_page = PTC_UI_PLAN_PAGE_DOCK;
                m.overlay = PTC_UI_OVERLAY_DOCK_RULES;
                m.rendered_overlay = PTC_UI_OVERLAY_DOCK_RULES;
            }
            memset(&rules_cards_trace, 0, sizeof(rules_cards_trace));
            rules_cards_trace.enabled = true;
            rules_cards_trace.title = ptc_ui_text(kind == 0 ?
                PTC_UI_T_RULES_EXPLAIN_TITLE : PTC_UI_T_DOCK_RULES_EXPLAIN_TITLE);
            ptc_ui_graphics_draw(&m, &theme);
            rules_cards_trace.enabled = false;
            if (!rules_cards_trace.started || rules_cards_trace.failed || rules_cards_trace.body_lines < 4) {
                fprintf(stderr, "FAIL: rules explain cards kind=%d dark=%d lang=%d started=%d lines=%d failed=%d\n",
                    kind, dark, (int)ptc_ui_language_get_resolved(),
                    rules_cards_trace.started ? 1 : 0, rules_cards_trace.body_lines, rules_cards_trace.failed);
                ++failed;
            }
        }
    }
    return failed;
}

static int render_update_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel badge = *baseline;
        badge.view = PTC_UI_CHILD;
        badge.overlay = PTC_UI_OVERLAY_NONE;
        badge.update_status = 3;
        strcpy(badge.update_version, "3.2.0-beta.10");
        badge.draft_eye_care_policy = badge.eye_care_policy;
        failed |= save_preview(directory, "child", "child-update-available", &badge, dark);
        badge.view = PTC_UI_PARENT;
        badge.parent_page = PTC_UI_PARENT_TODAY;
        failed |= save_preview(directory, "today", "parent-update-available", &badge, dark);
        {
            PtcUiModel stale = *baseline;
            stale.status_updated_at = 879;
            stale.view = PTC_UI_CHILD;
            stale.overlay = PTC_UI_OVERLAY_NONE;
            failed |= save_preview(directory, "child", "child-stale", &stale, dark);
            stale.view = PTC_UI_PARENT;
            stale.parent_page = PTC_UI_PARENT_TODAY;
            failed |= save_preview(directory, "today", "parent-today-stale", &stale, dark);
        }
        {
            PtcUiModel chk = *baseline;
            PtcUiThemeView theme = ptc_ui_theme_make_view(dark ? PTC_UI_THEME_DARK : PTC_UI_THEME_LIGHT,
                PTC_UI_SYSTEM_THEME_UNAVAILABLE);
            chk.view = PTC_UI_CHILD;
            chk.overlay = PTC_UI_OVERLAY_NONE;
            chk.update_status = PTC_UPDATE_CHECKING;
            chk.update_busy = true;
            memset(&action_trace, 0, sizeof(action_trace));
            action_trace.enabled = true;
            ptc_ui_graphics_draw(&chk, &theme);
            action_trace.enabled = false;
            PtcUiRect bar = ptc_ui_time_status_bar_for_model(&chk);
            bool found_hint = false;
            for (int i = 0; i < action_trace.count; ++i) {
                if (strcmp(action_trace.text[i], ptc_ui_text(PTC_UI_T_UPDATE_CHECKING_BG_HINT)) == 0) {
                    UiRect b = action_trace.bounds[i];
                    found_hint = b.x >= 124 && b.x + b.width <= bar.x - 16 &&
                                 b.y >= 78 && b.y + b.height <= 102;
                    break;
                }
            }
            if (!found_hint) {
                fprintf(stderr, "FAIL: child checking hint missing or out of bounds dark=%d\n", dark);
                ++failed;
            }
        }
    }
    failed |= check_rules_explain_cards(baseline);
    return failed;
}

static int render_lan_remote_previews(const char *directory, const PtcUiModel *baseline)
{
    uint8_t fixture[PTC_UI_LAN_QR_BUFFER_SIZE], scratch[PTC_UI_LAN_QR_BUFFER_SIZE];
    if (!qrcodegen_encodeText("http://192.168.1.25:8787/#d=fixture&k="
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            scratch, fixture, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
            PTC_UI_LAN_QR_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return 1;
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_SETTINGS;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_LAN_REMOTE;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        model.lan_config_valid = true;
        model.lan_port = 8787;
        model.lan_nsp_installed = model.lan_web_ready = true;
        model.overlay_selection = PTC_UI_LAN_REMOTE_TOGGLE;
        failed |= save_preview(directory, "settings", "lan-remote-off", &model, dark != 0);

        model.lan_enabled = model.lan_boot2_enabled = model.lan_running = true;
        model.lan_qr_visible = true;
        model.lan_qr_matrix = fixture;
        model.overlay_selection = PTC_UI_LAN_REMOTE_QR;
        snprintf(model.lan_display_url, sizeof(model.lan_display_url), "http://192.168.1.25:8787/");
        snprintf(model.lan_runtime_state, sizeof(model.lan_runtime_state), "listening");
        failed |= save_preview(directory, "settings", "lan-remote-listening", &model, dark != 0);
    }
    return failed;
}

static int render_passcode_previews(const char *directory, const PtcUiModel *baseline)
{
    int failed = 0;
    for (int dark = 0; dark < 2; ++dark) {
        PtcUiModel model = *baseline;
        model.view = PTC_UI_PARENT;
        model.parent_page = PTC_UI_PARENT_GRANT;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NONE;
        model.grant_hub_mode = 3;
        model.selected_index = 14;
        model.passcodes_loaded = true;
        model.passcodes.count = 2;
        model.passcodes.next_id = 3;
        model.passcodes.items[0].id = 1;
        snprintf(model.passcodes.items[0].label, sizeof(model.passcodes.items[0].label), "Kid A");
        snprintf(model.passcodes.items[0].code, sizeof(model.passcodes.items[0].code), "11223344");
        model.passcodes.items[0].minutes = 30;
        model.passcodes.items[0].enabled = true;
        model.passcodes.items[0].start_day_index = model.day_index;
        model.passcodes.items[1].id = 2;
        snprintf(model.passcodes.items[1].label, sizeof(model.passcodes.items[1].label), "Kid B");
        snprintf(model.passcodes.items[1].code, sizeof(model.passcodes.items[1].code), "55667788");
        model.passcodes.items[1].minutes = 20;
        model.passcodes.items[1].enabled = false;
        model.passcodes.items[1].start_day_index = model.day_index;
        model.passcode_used_today[0] = true;
        model.passcodes_revealed = false;
        failed |= save_preview(directory, "grant", "passcode-list", &model, dark != 0);

        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_PASSCODE_EDITOR;
        model.overlay_open_frames = PTC_UI_OVERLAY_OPEN_FRAMES;
        memset(&model.passcode_draft, 0, sizeof(model.passcode_draft));
        model.passcode_draft.id = 0;
        snprintf(model.passcode_draft.label, sizeof(model.passcode_draft.label), "Kid A");
        snprintf(model.passcode_draft.code, sizeof(model.passcode_draft.code), "11223344");
        model.passcode_draft.minutes = 30;
        model.passcode_draft.enabled = true;
        model.passcode_draft.start_day_index = model.day_index;
        model.passcode_editor_field = 0;
        model.passcode_validity_preset = 0;
        failed |= save_preview(directory, "grant", "passcode-editor", &model, dark != 0);

        model.view = PTC_UI_CHILD;
        model.overlay = model.rendered_overlay = PTC_UI_OVERLAY_NUMPAD;
        model.numpad_purpose = PTC_UI_NUMPAD_OFFLINE_CODE;
        model.numpad_max_digits = 8;
        snprintf(model.numpad_text, sizeof(model.numpad_text), "1234");
        model.numpad_code_masked = true;
        model.numpad_code_stick_mode = true;
        failed |= save_preview(directory, "child", "redeem-blind-stick", &model, dark != 0);
    }
    return failed;
}

static int render_language_pass(const char *root_dir, const char *subdir, PtcUiLanguagePreference lang, const PtcUiModel *base_model)
{
    char target_dir[1024];
    if (subdir && subdir[0] != '\0') {
        int n = snprintf(target_dir, sizeof(target_dir), "%s/%s", root_dir, subdir);
        if (n < 0 || (size_t)n >= sizeof(target_dir)) return 1;
    } else {
        int n = snprintf(target_dir, sizeof(target_dir), "%s", root_dir);
        if (n < 0 || (size_t)n >= sizeof(target_dir)) return 1;
    }
    if (!preview_no_write && !ptc_preview_selected(target_dir, true)) return 0;
    if (!preview_no_write) ptc_mkdir(target_dir);
    ptc_ui_language_set_resolved(lang);
    PtcUiModel model = *base_model;
    localize_preview_baseline(&model);
    int failed = 0;
    for (int style = 0; style < (preview_all_styles ? PTC_UI_THEME_STYLE_COUNT : 1); ++style) {
        char styled_dir[1200];
        if (style == 0) {
            snprintf(styled_dir, sizeof(styled_dir), "%s", target_dir);
        } else {
            snprintf(styled_dir, sizeof(styled_dir), "%s/style-%s", target_dir,
                ptc_ui_theme_style_name((PtcUiThemeStyle)style));
            if (!preview_no_write) ptc_mkdir(styled_dir);
        }
        ptc_ui_theme_set_style((PtcUiThemeStyle)style);
        failed |= render_update_previews(styled_dir, &model);
        failed |= render_all_previews(styled_dir, &model);
        failed |= render_calendar_scenes(styled_dir, &model);
        failed |= render_eye_care_previews(styled_dir, &model);
        failed |= render_dock_previews(styled_dir, &model);
        failed |= render_config_backup_previews(styled_dir, &model);
        failed |= render_pairing_qr_previews(styled_dir, &model);
        failed |= render_policy_previews(styled_dir, &model);
        failed |= render_parent_pin_error_previews(styled_dir, &model);
        failed |= render_lan_remote_previews(styled_dir, &model);
        failed |= render_passcode_previews(styled_dir, &model);
    }
    return failed;
}

int main(int argc, char **argv)
{
    FILE *font;
    long length;
    unsigned char *bytes;
    PtcUiModel model;
    PtcRules baseline_rules;
    int failed = 0;
    if (argc == 2 && strcmp(argv[1], "--check-primitives") == 0) return check_primitives();
    preview_all_styles = argc == 4 && strcmp(argv[3], "--all-styles") == 0;
    if ((argc != 3 && !preview_all_styles) || !(font = fopen(argv[1], "rb"))) return 1;
    fseek(font, 0, SEEK_END); length = ftell(font); rewind(font);
    if (length <= 0 || !(bytes = malloc((size_t)length))) { fclose(font); return 1; }
    if (fread(bytes, 1, length, font) != (size_t)length) { fclose(font); free(bytes); return 1; }
    fclose(font);
    if (FT_New_Memory_Face(NULL, bytes, length, 0, &g_ui.face)) { free(bytes); return 1; }
    g_ui.font_ready = g_ui.framebuffer_ready = true;
    memset(&model, 0, sizeof(model));
    model.view = PTC_UI_CHILD;
    model.status_loaded = model.remaining_available = model.played_minutes_available = true;
    model.dock_available = model.dock_status_available = model.bedtime_status_available = true;
    snprintf(model.operation_mode, sizeof(model.operation_mode), "undocked");
    model.status_updated_at = 998;
    model.remaining_minutes = 51;
    model.played_minutes = 69;
    model.limited_today = model.play_timer_enabled = 1;
    model.restriction_enabled_available = model.restriction_enabled = true;
    model.day_index = 2380;
    model.forecast_available = true;
    model.forecast[0] = (PtcResultForecastDay){.day_index=2380, .mode=PTC_RULE_MODE_LIMIT, .minutes=120, .rule_source="weekly"};
    model.forecast[1] = (PtcResultForecastDay){.day_index=2381, .mode=PTC_RULE_MODE_LIMIT, .minutes=90, .rule_source="weekly"};
    model.daily_buffer_available = true;
    model.daily_buffer_minutes = 10;
    ptc_rules_default(&baseline_rules);
    memcpy(model.current_week, baseline_rules.week, sizeof(model.current_week));
    memcpy(model.draft_week, baseline_rules.week, sizeof(model.draft_week));
    model.weekly_baseline_available = true;
    model.current_week[ptc_weekday_from_day_index(model.day_index)].minutes = 120;
    model.draft_week[ptc_weekday_from_day_index(model.day_index)].minutes = 120;
    model.holiday_enabled = model.draft_holiday_enabled = baseline_rules.holiday_enabled;
    model.holiday_rule = model.draft_holiday_rule = baseline_rules.holiday_rule;
    model.makeup_workday_rule = model.draft_makeup_workday_rule = baseline_rules.makeup_workday_rule;
    model.bedtime_policy = model.draft_bedtime_policy = baseline_rules.bedtime;
    model.usage_summary_available = true;
    model.usage_known_days_7 = 5; model.usage_consumed_minutes_7 = 350;
    model.usage_known_days_30 = 20; model.usage_consumed_minutes_30 = 1420;
    model.lan_config_valid = true;
    model.lan_port = 8787;
    model.lan_nsp_installed = model.lan_web_ready = true;
    snprintf(model.setup_phase, sizeof(model.setup_phase), "active");
    snprintf(model.rule_source, sizeof(model.rule_source), "weekly");
    snprintf(model.result_status, sizeof(model.result_status), "ok");

    if (strcmp(argv[2], "--check-action-confirmations") == 0) {
        failed = check_action_confirmations(&model, argc > 3 ? argv[3] : "build/host/ui-regression-previews");
        FT_Done_Face(g_ui.face); free(bytes); return failed;
    }
    if (strcmp(argv[2], "--check-stage5") == 0) {
        failed = check_stage5_scenes(&model);
        FT_Done_Face(g_ui.face);
        free(bytes);
        return failed ? 1 : 0;
    }
    if (strcmp(argv[2], "--check-lan-remote") == 0) {
        failed = check_lan_remote_scenes(&model);
        FT_Done_Face(g_ui.face);
        free(bytes);
        return failed ? 1 : 0;
    }
    if (strcmp(argv[2], "--check-parent-tabs") == 0 || strcmp(argv[2], "--check-bedtime-editors") == 0 ||
        strcmp(argv[2], "--check-dock-editor") == 0 || strcmp(argv[2], "--check-setup-reference") == 0) {
        failed = strcmp(argv[2], "--check-parent-tabs") == 0 ? check_parent_tabs(&model) :
            strcmp(argv[2], "--check-dock-editor") == 0 ? check_dock_editor(&model) :
            strcmp(argv[2], "--check-setup-reference") == 0 ? check_setup_reference(&model) : check_bedtime_editors(&model);
        FT_Done_Face(g_ui.face);
        free(bytes);
        return failed;
    }
    if (argc == 3 && (strcmp(argv[2], "--check-plan") == 0 || strcmp(argv[2], "--check-all-scenes") == 0)) {
        g_palette = ptc_ui_theme_palette(PTC_UI_RESOLVED_LIGHT);
        failed |= check_plan_scenes(&model) != 0;
        if (strcmp(argv[2], "--check-plan") == 0) {
            FT_Done_Face(g_ui.face);
            free(bytes);
            return failed;
        }
    }
    if (argc == 3 && (strcmp(argv[2], "--check-child") == 0 || strcmp(argv[2], "--check-all-scenes") == 0)) {
        g_palette = ptc_ui_theme_palette(PTC_UI_RESOLVED_LIGHT);
        failed |= check_child_scenes(&model) != 0;
        if (strcmp(argv[2], "--check-child") == 0) {
            FT_Done_Face(g_ui.face);
            free(bytes);
            return failed;
        }
        preview_no_write = true;
        preview_all_styles = true;
        failed |= check_stage5_scenes(&model) != 0;
    }

    const char *out_root = preview_no_write ? "" : argv[2];
    #if defined(_WIN32)
    failed |= render_language_pass(out_root, "", PTC_UI_LANGUAGE_SIMPLIFIED, &model);
    failed |= render_language_pass(out_root, "en", PTC_UI_LANGUAGE_ENGLISH, &model);
    failed |= render_language_pass(out_root, "zh_hant", PTC_UI_LANGUAGE_TRADITIONAL, &model);
    #else
    typedef struct {
        const char *subdir;
        PtcUiLanguagePreference lang;
    } LanguageJob;
    const LanguageJob jobs[3] = {
        { "", PTC_UI_LANGUAGE_SIMPLIFIED },
        { "en", PTC_UI_LANGUAGE_ENGLISH },
        { "zh_hant", PTC_UI_LANGUAGE_TRADITIONAL }
    };
    pid_t pids[3] = {0, 0, 0};
    int workers = ptc_preview_workers();
    for (int i = 0; i < 3; ++i) {
        int slot = i % workers;
        if (pids[slot] > 0) {
            int status = 0;
            if (waitpid(pids[slot], &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) failed = 1;
            pids[slot] = 0;
        }
        pid_t pid = fork();
        if (pid < 0) {
            /* Fallback to synchronous execution on fork failure */
            failed |= render_language_pass(out_root, jobs[i].subdir, jobs[i].lang, &model);
        } else if (pid == 0) {
            int res = render_language_pass(out_root, jobs[i].subdir, jobs[i].lang, &model);
            FT_Done_Face(g_ui.face);
            free(bytes);
            _exit(res ? 1 : 0);
        } else {
            pids[slot] = pid;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (pids[i] > 0) {
            int status = 0;
            if (waitpid(pids[i], &status, 0) > 0) {
                if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                    failed = 1;
                }
            } else {
                failed = 1;
            }
        }
    }
    #endif
    if (preview_no_write && !failed) {
        puts("PASS: all NRO preview scenes checked in memory (3 languages, 4 styles, no disk writes)");
    }
    FT_Done_Face(g_ui.face);
    free(bytes);
    return failed;
}
