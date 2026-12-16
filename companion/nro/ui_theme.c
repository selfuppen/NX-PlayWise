#include "ui_theme.h"
#include "../ui_language.h"

#include <string.h>

static PtcUiThemeStyle s_active_style = PTC_UI_THEME_STYLE_SLATE;

/* 1. 纸墨 (Paper & Ink) */
static const PtcUiPalette LIGHT_PALETTE = {
    .page_bg = 0xF5F1E8,
    .surface = 0xFFFDF8,
    .surface_raised = 0xEDE7DA,
    .border_decorative = 0xE2DACB,
    .border_control = 0x8A8172,
    .text_primary = 0x211E19,
    .text_secondary = 0x5D564B,
    .text_disabled = 0x8A8172,
    .accent = 0x2C4A6E,
    .focus = 0x1B3350,
    .on_accent = 0xFFFFFF,
    .accent_soft = 0xE7EDF4,
    .hero = 0x233D5B,
    .on_hero = 0xFBF9F4,
    .hero_secondary = 0xC3D1E0,
    .success = 0x3E7A4E,
    .success_soft = 0xEBF3E9,
    .success_border = 0xA8CDA4,
    .warning = 0x96601A,
    .warning_soft = 0xFAF1DF,
    .warning_border = 0xE3C07E,
    .warning_text = 0x7F4F10,
    .danger = 0xAE3E38,
    .danger_soft = 0xFAEBE7,
    .danger_border = 0xE3A79F,
    .coral = 0xA04431,
    .night = 0x5D4A8A,
    .night_soft = 0xF0EBF7,
    .night_border = 0xC5B7DE,
    .scrim = 0xE6DFD1,
    .key_glyph_bg = 0xEAE3D5,
    .key_glyph_border = 0xC3B7A3,
    .gauge_slot = 0xE8E1D2,
    .gauge_slot_border = 0x6E6151,
    .shadow_strength = 95,
};

static const PtcUiPalette DARK_PALETTE = {
    .page_bg = 0x111111,
    .surface = 0x221111,
    .surface_raised = 0x332222,
    .border_decorative = 0x443333,
    .border_control = 0x887777,
    .text_primary = 0xFFEEDD,
    .text_secondary = 0xCCBBAA,
    .text_disabled = 0x776666,
    .accent = 0x99BBDD,
    .focus = 0xBBDDFF,
    .on_accent = 0x112233,
    .accent_soft = 0x223344,
    .hero = 0x223344,
    .on_hero = 0xFFEEDD,
    .hero_secondary = 0xAACCDD,
    .success = 0x88CC99,
    .success_soft = 0x113322,
    .success_border = 0x336644,
    .warning = 0xEEBB66,
    .warning_soft = 0x332211,
    .warning_border = 0x775522,
    .warning_text = 0xEEBB66,
    .danger = 0xEE9988,
    .danger_soft = 0x441111,
    .danger_border = 0x883322,
    .coral = 0xEE9988,
    .night = 0xCCAAEE,
    .night_soft = 0x221133,
    .night_border = 0x664488,
    .scrim = 0x110000,
    .key_glyph_bg = 0x332222,
    .key_glyph_border = 0x554444,
    .gauge_slot = 0x332222,
    .gauge_slot_border = 0x665555,
    .shadow_strength = 140,
};

/* 2. 雾青 (Mist Teal) */
static const PtcUiPalette LIGHT_TEAL_PALETTE = {
    .page_bg = 0xECF5F1,
    .surface = 0xFAFFFC,
    .surface_raised = 0xE1EFE9,
    .border_decorative = 0xCFE3D9,
    .border_control = 0x597D74,
    .text_primary = 0x0C211B,
    .text_secondary = 0x405D56,
    .text_disabled = 0x708981,
    .accent = 0x096E60,
    .focus = 0x065A4B,
    .on_accent = 0xFFFFFF,
    .accent_soft = 0xDDF5EE,
    .hero = 0x0F5248,
    .on_hero = 0xF0FCF8,
    .hero_secondary = 0xB2D8CE,
    .success = 0x08754B,
    .success_soft = 0xDEF5E9,
    .success_border = 0x8FD8B4,
    .warning = 0x9C5508,
    .warning_soft = 0xFFF1D8,
    .warning_border = 0xEFC98A,
    .warning_text = 0x824207,
    .danger = 0xBA273D,
    .danger_soft = 0xFDE7EA,
    .danger_border = 0xF1ABB6,
    .coral = 0x006D55,
    .night = 0x4F4BB5,
    .night_soft = 0xEAE9FF,
    .night_border = 0xBCBAF0,
    .scrim = 0xD4E7DF,
    .key_glyph_bg = 0xDEEDE6,
    .key_glyph_border = 0xA8CDBF,
    .gauge_slot = 0xD4E7DF,
    .gauge_slot_border = 0x40695F,
    .shadow_strength = 90,
};

static const PtcUiPalette DARK_TEAL_PALETTE = {
    .page_bg = 0x111111,
    .surface = 0x112222,
    .surface_raised = 0x223333,
    .border_decorative = 0x334444,
    .border_control = 0x778888,
    .text_primary = 0xEEFFFF,
    .text_secondary = 0xAACCCC,
    .text_disabled = 0x667777,
    .accent = 0x77CCBB,
    .focus = 0xAADDDD,
    .on_accent = 0x002222,
    .accent_soft = 0x113333,
    .hero = 0x114433,
    .on_hero = 0xEEFFFF,
    .hero_secondary = 0xAACCCC,
    .success = 0x77CC99,
    .success_soft = 0x113322,
    .success_border = 0x336644,
    .warning = 0xEEBB66,
    .warning_soft = 0x332211,
    .warning_border = 0x775522,
    .warning_text = 0xEEBB66,
    .danger = 0xEE8899,
    .danger_soft = 0x441122,
    .danger_border = 0x882233,
    .coral = 0xEE8899,
    .night = 0xBBAAFF,
    .night_soft = 0x221144,
    .night_border = 0x554488,
    .scrim = 0x001111,
    .key_glyph_bg = 0x223333,
    .key_glyph_border = 0x445555,
    .gauge_slot = 0x223333,
    .gauge_slot_border = 0x446655,
    .shadow_strength = 140,
};

/* 3. 暮霭 (Dusk) - 现代科技薰衣草紫 (Modern Lavender Iris) */
static const PtcUiPalette LIGHT_AMETHYST_PALETTE = {
    .page_bg = 0xF4F0FB,
    .surface = 0xFDFCFF,
    .surface_raised = 0xECE6F7,
    .border_decorative = 0xDFD6F0,
    .border_control = 0x796C95,
    .text_primary = 0x1B102C,
    .text_secondary = 0x594971,
    .text_disabled = 0x84769A,
    .accent = 0x6D3FD1,
    .focus = 0x4C25A8,
    .on_accent = 0xFFFFFF,
    .accent_soft = 0xF0E8FF,
    .hero = 0x4A1E76,
    .on_hero = 0xFBF6FF,
    .hero_secondary = 0xD5C2EE,
    .success = 0x087452,
    .success_soft = 0xDEF6EB,
    .success_border = 0x8FD8BA,
    .warning = 0x9C5508,
    .warning_soft = 0xFFF1D8,
    .warning_border = 0xEFC98A,
    .warning_text = 0x824207,
    .danger = 0xBA273D,
    .danger_soft = 0xFDE7EA,
    .danger_border = 0xF1ABB6,
    .coral = 0xA33480,
    .night = 0x4F46B8,
    .night_soft = 0xEBE8FF,
    .night_border = 0xBDB5F2,
    .scrim = 0xE1D7F0,
    .key_glyph_bg = 0xEAE3F5,
    .key_glyph_border = 0xC5B2DF,
    .gauge_slot = 0xE3DDF2,
    .gauge_slot_border = 0x655389,
    .shadow_strength = 95,
};

static const PtcUiPalette DARK_AMETHYST_PALETTE = {
    .page_bg = 0x111111,
    .surface = 0x111122,
    .surface_raised = 0x222233,
    .border_decorative = 0x333344,
    .border_control = 0x666688,
    .text_primary = 0xEEEEFF,
    .text_secondary = 0xAABBCC,
    .text_disabled = 0x666677,
    .accent = 0x9988EE,
    .focus = 0xBBBBFF,
    .on_accent = 0x111133,
    .accent_soft = 0x222244,
    .hero = 0x222255,
    .on_hero = 0xEEEEFF,
    .hero_secondary = 0xAABBEE,
    .success = 0x77CC99,
    .success_soft = 0x113322,
    .success_border = 0x336644,
    .warning = 0xEEBB66,
    .warning_soft = 0x332211,
    .warning_border = 0x775522,
    .warning_text = 0xEEBB66,
    .danger = 0xEE8899,
    .danger_soft = 0x441122,
    .danger_border = 0x882233,
    .coral = 0xEE8899,
    .night = 0x99AAFF,
    .night_soft = 0x222244,
    .night_border = 0x444488,
    .scrim = 0x000011,
    .key_glyph_bg = 0x222233,
    .key_glyph_border = 0x444455,
    .gauge_slot = 0x222233,
    .gauge_slot_border = 0x444466,
    .shadow_strength = 140,
};

/* 0. 石墨 (Graphite) - 默认 */
static const PtcUiPalette LIGHT_SLATE_PALETTE = {
    .page_bg = 0xEEF2FB,
    .surface = 0xFBFDFF,
    .surface_raised = 0xE4ECF9,
    .border_decorative = 0xD5E0F1,
    .border_control = 0x677C9C,
    .text_primary = 0x0F1A2E,
    .text_secondary = 0x455674,
    .text_disabled = 0x71819B,
    .accent = 0x3655CE,
    .focus = 0x1C34A4,
    .on_accent = 0xFFFFFF,
    .accent_soft = 0xE8EEFF,
    .hero = 0x1D337E,
    .on_hero = 0xF4F7FF,
    .hero_secondary = 0xB8C7F0,
    .success = 0x087452,
    .success_soft = 0xDEF6EB,
    .success_border = 0x8FD8BA,
    .warning = 0x9C5508,
    .warning_soft = 0xFFF1D8,
    .warning_border = 0xEFC98A,
    .warning_text = 0x824207,
    .danger = 0xBA273D,
    .danger_soft = 0xFDE7EA,
    .danger_border = 0xF1ABB6,
    .coral = 0x00716F,
    .night = 0x5646BF,
    .night_soft = 0xECE9FF,
    .night_border = 0xC0B6F4,
    .scrim = 0xDAE4F4,
    .key_glyph_bg = 0xE2EAF8,
    .key_glyph_border = 0xB5C5DF,
    .gauge_slot = 0xDBE5F6,
    .gauge_slot_border = 0x49658E,
    .shadow_strength = 95,
};

static const PtcUiPalette DARK_SLATE_PALETTE = {
    .page_bg = 0x111111,
    .surface = 0x222222,
    .surface_raised = 0x333333,
    .border_decorative = 0x444444,
    .border_control = 0x888888,
    .text_primary = 0xEEEEEE,
    .text_secondary = 0xBBBBBB,
    .text_disabled = 0x777777,
    .accent = 0x88AAEE,
    .focus = 0xBBDDFF,
    .on_accent = 0x112233,
    .accent_soft = 0x223344,
    .hero = 0x223355,
    .on_hero = 0xEEEEFF,
    .hero_secondary = 0xAABBCC,
    .success = 0x77CC99,
    .success_soft = 0x113322,
    .success_border = 0x336644,
    .warning = 0xEEBB66,
    .warning_soft = 0x332211,
    .warning_border = 0x775522,
    .warning_text = 0xEEBB66,
    .danger = 0xEE8899,
    .danger_soft = 0x441122,
    .danger_border = 0x882233,
    .coral = 0xEE8899,
    .night = 0xBBAAFF,
    .night_soft = 0x221144,
    .night_border = 0x554488,
    .scrim = 0x000000,
    .key_glyph_bg = 0x333333,
    .key_glyph_border = 0x555555,
    .gauge_slot = 0x333333,
    .gauge_slot_border = 0x666666,
    .shadow_strength = 140,
};

bool ptc_ui_theme_parse_preference(const char *text, PtcUiThemePreference *out)
{
    if (!text || !out) return false;
    if (strcmp(text, "system") == 0) *out = PTC_UI_THEME_SYSTEM;
    else if (strcmp(text, "light") == 0) *out = PTC_UI_THEME_LIGHT;
    else if (strcmp(text, "dark") == 0) *out = PTC_UI_THEME_DARK;
    else return false;
    return true;
}

const char *ptc_ui_theme_preference_name(PtcUiThemePreference preference)
{
    switch (preference) {
    case PTC_UI_THEME_LIGHT: return "light";
    case PTC_UI_THEME_DARK: return "dark";
    case PTC_UI_THEME_SYSTEM:
    default: return "system";
    }
}

const char *ptc_ui_theme_preference_label(PtcUiThemePreference preference)
{
    switch (preference) {
    case PTC_UI_THEME_LIGHT: return ptc_ui_text(PTC_UI_T_LIGHT);
    case PTC_UI_THEME_DARK: return ptc_ui_text(PTC_UI_T_DARK);
    case PTC_UI_THEME_SYSTEM:
    default: return ptc_ui_text(PTC_UI_T_FOLLOW_SYSTEM);
    }
}

PtcUiResolvedTheme ptc_ui_theme_resolve(
    PtcUiThemePreference preference,
    PtcUiSystemTheme system_theme)
{
    if (preference == PTC_UI_THEME_DARK) return PTC_UI_RESOLVED_DARK;
    if (preference == PTC_UI_THEME_LIGHT) return PTC_UI_RESOLVED_LIGHT;
    /* A failed or unknown system observation preserves the legacy light UI. */
    return system_theme == PTC_UI_SYSTEM_THEME_DARK
        ? PTC_UI_RESOLVED_DARK : PTC_UI_RESOLVED_LIGHT;
}

bool ptc_ui_theme_parse_style(const char *text, PtcUiThemeStyle *out)
{
    if (!text || !out) return false;
    if (strcmp(text, "indigo") == 0) *out = PTC_UI_THEME_STYLE_INDIGO;
    else if (strcmp(text, "teal") == 0) *out = PTC_UI_THEME_STYLE_TEAL;
    else if (strcmp(text, "amethyst") == 0) *out = PTC_UI_THEME_STYLE_AMETHYST;
    else if (strcmp(text, "slate") == 0) *out = PTC_UI_THEME_STYLE_SLATE;
    else return false;
    return true;
}

const char *ptc_ui_theme_style_name(PtcUiThemeStyle style)
{
    switch (style) {
    case PTC_UI_THEME_STYLE_TEAL: return "teal";
    case PTC_UI_THEME_STYLE_AMETHYST: return "amethyst";
    case PTC_UI_THEME_STYLE_SLATE: return "slate";
    case PTC_UI_THEME_STYLE_INDIGO:
    default: return "indigo";
    }
}

const char *ptc_ui_theme_style_keyword(PtcUiThemeStyle style)
{
    switch (style) {
    case PTC_UI_THEME_STYLE_TEAL: return "mist";
    case PTC_UI_THEME_STYLE_AMETHYST: return "dusk";
    case PTC_UI_THEME_STYLE_SLATE: return "graphite";
    case PTC_UI_THEME_STYLE_INDIGO:
    default: return "paper";
    }
}

const char *ptc_ui_theme_style_label(PtcUiThemeStyle style)
{
    switch (style) {
    case PTC_UI_THEME_STYLE_TEAL: return ptc_ui_text(PTC_UI_T_THEME_STYLE_TEAL);
    case PTC_UI_THEME_STYLE_AMETHYST: return ptc_ui_text(PTC_UI_T_THEME_STYLE_AMETHYST);
    case PTC_UI_THEME_STYLE_SLATE: return ptc_ui_text(PTC_UI_T_THEME_STYLE_SLATE);
    case PTC_UI_THEME_STYLE_INDIGO:
    default: return ptc_ui_text(PTC_UI_T_THEME_STYLE_INDIGO);
    }
}

const char *ptc_ui_theme_style_desc(PtcUiThemeStyle style)
{
    switch (style) {
    case PTC_UI_THEME_STYLE_TEAL: return ptc_ui_text(PTC_UI_T_THEME_STYLE_TEAL_DESC);
    case PTC_UI_THEME_STYLE_AMETHYST: return ptc_ui_text(PTC_UI_T_THEME_STYLE_AMETHYST_DESC);
    case PTC_UI_THEME_STYLE_SLATE: return ptc_ui_text(PTC_UI_T_THEME_STYLE_SLATE_DESC);
    case PTC_UI_THEME_STYLE_INDIGO:
    default: return ptc_ui_text(PTC_UI_T_THEME_STYLE_INDIGO_DESC);
    }
}

void ptc_ui_theme_set_style(PtcUiThemeStyle style)
{
    if (style >= 0 && style < PTC_UI_THEME_STYLE_COUNT) {
        s_active_style = style;
    }
}

PtcUiThemeStyle ptc_ui_theme_get_style(void)
{
    return s_active_style;
}

const PtcUiPalette *ptc_ui_theme_style_palette(PtcUiResolvedTheme theme, PtcUiThemeStyle style)
{
    if (theme == PTC_UI_RESOLVED_DARK) {
        switch (style) {
        case PTC_UI_THEME_STYLE_TEAL: return &DARK_TEAL_PALETTE;
        case PTC_UI_THEME_STYLE_AMETHYST: return &DARK_AMETHYST_PALETTE;
        case PTC_UI_THEME_STYLE_SLATE: return &DARK_SLATE_PALETTE;
        case PTC_UI_THEME_STYLE_INDIGO:
        default: return &DARK_PALETTE;
        }
    } else {
        switch (style) {
        case PTC_UI_THEME_STYLE_TEAL: return &LIGHT_TEAL_PALETTE;
        case PTC_UI_THEME_STYLE_AMETHYST: return &LIGHT_AMETHYST_PALETTE;
        case PTC_UI_THEME_STYLE_SLATE: return &LIGHT_SLATE_PALETTE;
        case PTC_UI_THEME_STYLE_INDIGO:
        default: return &LIGHT_PALETTE;
        }
    }
}

const PtcUiPalette *ptc_ui_theme_palette(PtcUiResolvedTheme theme)
{
    return ptc_ui_theme_style_palette(theme, s_active_style);
}

PtcUiThemeView ptc_ui_theme_make_styled_view(
    PtcUiThemePreference preference,
    PtcUiThemeStyle style,
    PtcUiSystemTheme system_theme)
{
    PtcUiThemeView view;
    view.preference = preference;
    view.style = style;
    view.resolved = ptc_ui_theme_resolve(preference, system_theme);
    view.palette = ptc_ui_theme_style_palette(view.resolved, style);
    view.system_theme_available = system_theme != PTC_UI_SYSTEM_THEME_UNAVAILABLE;
    return view;
}

PtcUiThemeView ptc_ui_theme_make_view(
    PtcUiThemePreference preference,
    PtcUiSystemTheme system_theme)
{
    return ptc_ui_theme_make_styled_view(preference, s_active_style, system_theme);
}
