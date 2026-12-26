#include "ui_render_internal.h"

PtcUiTextId lan_status_text(const PtcUiModel *model)
{
    if (!model->lan_config_valid) return PTC_UI_T_LAN_CONFIG_BAD;
    if (!model->eden_mode_controls && (!model->lan_nsp_installed || !model->lan_web_ready))
        return PTC_UI_T_LAN_INSTALL_MISSING;
    if (!model->lan_enabled) return PTC_UI_T_LAN_OFF;
    if (model->lan_display_url[0]) return PTC_UI_T_LAN_LISTENING;
    if (model->lan_version_mismatch) return PTC_UI_T_LAN_VERSION_MISMATCH;
    if (!model->lan_running || !model->lan_boot2_enabled) return PTC_UI_T_LAN_WAIT_SERVICE;
    if (strcmp(model->lan_runtime_state, "waiting_network") == 0) return PTC_UI_T_LAN_WAIT_NETWORK;
    return PTC_UI_T_LAN_SYNC_PENDING;
}

static void draw_lan_row(uint32_t *pixels, uint32_t stride, UiRect area, const char *label,
                         const char *value, uint32_t ink, int size)
{
    char fitted[128];
    const int padding = 16;
    int width = area.width - 2 * padding;
    int value_width = 0;
    if (value) {
        int label_width = measure_text(label, size);
        if (label_width > width / 2) label_width = width / 2;
        fit_text(fitted, sizeof(fitted), value, size, ui_leading_width(width, label_width, 14));
        value_width = measure_text(fitted, size);
        draw_text(pixels, stride, area.x + area.width - padding - value_width,
                  area.y + area.height / 2 + size / 3, fitted, size, ink);
    }
    fit_text(fitted, sizeof(fitted), label, size, ui_leading_width(width, value_width, 14));
    draw_text_bold(pixels, stride, area.x + padding, area.y + area.height / 2 + size / 3, fitted, size, UI_INK);
}

static void draw_lan_actions(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    PtcUiTextId titles[] = {PTC_UI_T_LAN_TOGGLE, PTC_UI_T_LAN_PORT,
        model->lan_qr_visible ? PTC_UI_T_LAN_QR_HIDE : PTC_UI_T_LAN_QR_SHOW, PTC_UI_T_LAN_ROTATE};
    char port[8];
    snprintf(port, sizeof(port), "%u", (unsigned)model->lan_port);
    const char *values[] = {
        ptc_ui_text(model->lan_enabled ? PTC_UI_T_LAN_ON : PTC_UI_T_LAN_OFF), port, NULL, NULL,
    };
    for (int i = 0; i < PTC_UI_LAN_REMOTE_ACTION_COUNT; ++i) {
        UiRect card = to_uirect(ptc_ui_lan_remote_action_rect(i));
        bool focused = model->overlay == PTC_UI_OVERLAY_LAN_REMOTE && i == model->overlay_selection;
        draw_plan_card(pixels, stride, card, focused);
        draw_lan_row(pixels, stride, card, ptc_ui_text(titles[i]), values[i],
                     i == PTC_UI_LAN_REMOTE_TOGGLE && model->lan_enabled ? UI_SUCCESS : UI_ACCENT, 16);
    }

    UiRect summary = to_uirect(ptc_ui_lan_remote_summary_rect());
    bool installed = model->lan_nsp_installed && model->lan_web_ready;
    PtcUiTextId state = lan_status_text(model);
    draw_plan_card(pixels, stride, summary, false);
    draw_lan_row(pixels, stride, (UiRect){summary.x, summary.y + 8, summary.width, 27},
        ptc_ui_text(PTC_UI_T_LAN_INSTALLATION),
        ptc_ui_text(installed ? PTC_UI_T_LAN_INSTALLED : PTC_UI_T_LAN_INSTALL_MISSING),
        installed ? UI_SUCCESS : UI_MUTED, 15);
    draw_lan_row(pixels, stride, (UiRect){summary.x, summary.y + 35, summary.width, 27},
        ptc_ui_text(PTC_UI_T_LAN_AUTOSTART),
        ptc_ui_text(model->lan_boot2_enabled ? PTC_UI_T_LAN_ON : PTC_UI_T_LAN_OFF),
        model->lan_boot2_enabled ? UI_SUCCESS : UI_MUTED, 15);
    draw_lan_row(pixels, stride, (UiRect){summary.x, summary.y + 62, summary.width, 27},
        ptc_ui_text(PTC_UI_T_LAN_RUNTIME), ptc_ui_text(state),
        state == PTC_UI_T_LAN_LISTENING ? UI_SUCCESS : UI_MUTED, 15);
    if (model->lan_feedback[0]) {
        draw_line(pixels, stride, summary.x + 16, summary.y + 94,
                  summary.x + summary.width - 16, summary.y + 94, 1, UI_BORDER);
        draw_wrapped_text(pixels, stride, summary.x + 16, summary.y + 114, model->lan_feedback, 14,
                          summary.width - 32, 18, 2, UI_INK);
    }
}

static void draw_lan_pairing(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    static const PtcUiTextId steps[] = {PTC_UI_T_LAN_STEP_NETWORK, PTC_UI_T_LAN_STEP_SCAN, PTC_UI_T_LAN_STEP_BROWSER};
    UiRect panel = to_uirect(ptc_ui_lan_remote_pairing_rect());
    UiRect qr = to_uirect(ptc_ui_lan_remote_qr_rect());
    const int padding = 20;
    const int right = panel.x + panel.width - padding;
    char fitted[128];
    PtcUiTextId state = lan_status_text(model);
    draw_plan_card(pixels, stride, panel, false);
    fit_text(fitted, sizeof(fitted), ptc_ui_text(PTC_UI_T_LAN_PAIRING), 20, panel.width - 2 * padding);
    draw_text_bold(pixels, stride, panel.x + padding, panel.y + 34, fitted, 20, UI_INK);
    if (model->overlay == PTC_UI_OVERLAY_LAN_REMOTE && model->lan_qr_visible && model->lan_display_url[0]) {
        draw_qr_matrix(pixels, stride, qr, model->lan_qr_matrix);
    } else {
        PtcUiTextId mask = PTC_UI_T_LAN_PAIRING_UNAVAILABLE;
        if (state == PTC_UI_T_LAN_CONFIG_BAD) mask = PTC_UI_T_LAN_CONFIG_INVALID;
        else if (state == PTC_UI_T_LAN_INSTALL_MISSING) mask = PTC_UI_T_LAN_INSTALL_REQUIRED;
        else if (state == PTC_UI_T_LAN_OFF) mask = PTC_UI_T_LAN_PAIRING_OFF;
        else if (state == PTC_UI_T_LAN_VERSION_MISMATCH) mask = PTC_UI_T_LAN_VERSION_MISMATCH_HINT;
        else if (state == PTC_UI_T_LAN_LISTENING) mask = PTC_UI_T_LAN_PAIRING_MASKED;
        draw_control_surface(pixels, stride, qr, 12, UI_RAISED, UI_BORDER, false, false);
        draw_card_action_icon(pixels, stride, qr.x + qr.width / 2, qr.y + 74, UI_ACTION_ICON_KEY, UI_ACCENT);
        draw_wrapped_text_centered(pixels, stride, qr.x + qr.width / 2, qr.y + 124, ptc_ui_text(mask), 16,
                                   qr.width - 32, 22, 4, UI_INK);
    }

    int x = qr.x + qr.width + 24;
    for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        UiRect step = {x, qr.y + (int)i * 88, right - x, 78};
        fill_round_rect(pixels, stride, step, 10, UI_PAGE);
        draw_rect_outline(pixels, stride, step, 10, 1, UI_BORDER);
        draw_wrapped_text(pixels, stride, step.x + 14, step.y + 24, ptc_ui_text(steps[i]), 15,
                          step.width - 28, 19, 3, UI_INK);
    }
    if (model->lan_display_url[0]) {
        fit_text(fitted, sizeof(fitted), model->lan_display_url, 14, panel.width - 2 * padding);
        draw_text(pixels, stride, panel.x + padding, qr.y + qr.height + 20, fitted, 14, UI_ACCENT);
    }
    UiRect warning = {panel.x + padding, panel.y + panel.height - 54, panel.width - 2 * padding, 44};
    draw_control_surface(pixels, stride, warning, 10, UI_WARNING_SOFT, UI_WARNING_BORDER, false, false);
    draw_wrapped_text(pixels, stride, warning.x + 14, warning.y + 18, ptc_ui_text(PTC_UI_T_LAN_QR_WARNING), 13,
                      warning.width - 28, 17, 2, UI_WARNING_TEXT);
}

static void draw_lan_experimental_banner(uint32_t *pixels, uint32_t stride)
{
    UiRect warn = to_uirect(ptc_ui_lan_remote_warning_rect());
    draw_control_surface(pixels, stride, warn, 10, UI_WARNING_SOFT, UI_WARNING_BORDER, false, false);
    fill_round_rect(pixels, stride, (UiRect){warn.x + 1, warn.y + 8, 4, warn.height - 16}, 2, UI_WARNING);
    const char *badge_text = ptc_ui_text(PTC_UI_T_LAN_EXPERIMENTAL_BADGE);
    int badge_w = measure_text(badge_text, 14) + 24;
    if (badge_w > 190) badge_w = 190;
    UiRect badge = {warn.x + 16, warn.y + 9, badge_w, 28};
    fill_round_rect(pixels, stride, badge, 14, UI_SURFACE);
    draw_rect_outline(pixels, stride, badge, 14, 1, UI_WARNING_BORDER);
    draw_text_center(pixels, stride, badge, badge_text, 14, UI_WARNING_TEXT);
    int text_x = badge.x + badge.width + 14;
    int text_w = warn.x + warn.width - 16 - text_x;
    const char *warn_text = ptc_ui_text(PTC_UI_T_LAN_EXPERIMENTAL_WARNING);
    int lines = count_wrapped_lines(warn_text, 13, text_w, 2);
    draw_wrapped_text(pixels, stride, text_x, lines <= 1 ? warn.y + 28 : warn.y + 19,
                      warn_text, 13, text_w, 17, 2, UI_WARNING_TEXT);
}

void draw_lan_remote_overlay(uint32_t *pixels, uint32_t stride, const PtcUiModel *model)
{
    draw_settings_page_shell(pixels, stride, model, ptc_ui_text(PTC_UI_T_LAN_TITLE),
        ptc_ui_text(model->eden_mode_controls ? PTC_UI_T_LAN_EDEN_MODE : PTC_UI_T_LAN_SUBTITLE));
    draw_lan_experimental_banner(pixels, stride);
    draw_lan_actions(pixels, stride, model);
    draw_lan_pairing(pixels, stride, model);
    draw_footer_button(pixels, stride, ptc_ui_lan_remote_action_rect(PTC_UI_LAN_REMOTE_REFRESH),
                       ptc_ui_text(PTC_UI_T_Y_REFRESH));
}
