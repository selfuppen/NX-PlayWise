#include "nro_app_internal.h"
#include "../../platform/ultrahand_config.h"
#include "../../platform/reason_detail.h"

static uint64_t notification_now_ms(void)
{
#ifdef PLAYWISE_EDEN
    return (uint64_t)ptc_ui_anim_now_ms();
#else
    return armTicksToNs(armGetSystemTick()) / 1000000;
#endif
}

void probe_notification_environment(UiState *ui)
{
    PtcOverlayEnv env;
    PtcReasonDetail ready;
    char boot[17];
    ptc_overlay_env_probe(ui->client.storage, &env);
    ui->model.reason_external_notifications = env.notifications;
    ui->model.reason_app_muted = env.app_muted;
    snprintf(ui->model.reason_overlay_shortcut, sizeof(ui->model.reason_overlay_shortcut), "%s", env.shortcut);
    ui->model.reason_overlay_installed = env.playwise_overlay_installed;
    ui->model.reason_preload_supported = env.ultrahand_boot_preload_supported &&
        env.loader_installed && env.loader_boot2 && env.playwise_overlay_installed;
    ui->model.reason_preload_state = env.preload_state;
    ptc_overlay_env_format_manager(&env, ui->model.reason_manager_label, sizeof(ui->model.reason_manager_label));
    bool ready_ok = false;
    if (ptc_reason_detail_runtime(ui->client.storage, APP_ROOT, PLAYWISE_BUILD_RELEASE_ID, boot)) {
#if defined(__SWITCH__) && !defined(PLAYWISE_EDEN)
        ready_ok = ptc_switch_ipc_query_reason_ready(&ui->ipc, PLAYWISE_BUILD_RELEASE_ID, boot, &ready);
#endif
        if (!ready_ok)
            ready_ok = ptc_reason_detail_read(ui->client.storage, APP_ROOT, "ready", &ready);
        ready_ok = ready_ok && ptc_reason_detail_fresh(&ready, PLAYWISE_BUILD_RELEASE_ID, boot, notification_now_ms());
    }
    ui->model.reason_detail_ready = ready_ok;
}

void poll_notification_test(UiState *ui)
{
    ptc_notification_test_poll(&ui->notification_test, ui->client.storage, APP_ROOT, notification_now_ms());
}

void test_notification(UiState *ui)
{
    /* This action tests only brief notices, not automatic overlay opening.
       Keep the illustrative view aligned even when delivery is unavailable. */
    ui->model.notification_preview = 1;
    probe_notification_environment(ui);
    PtcUiTextId message = ui->model.reason_app_muted ? PTC_UI_T_NOTICE_PROBED_MUTED : PTC_UI_T_NOTICE_TEST_NEEDS_CONFIG;
    if (ui->model.reason_external_notifications == 1 && !ui->model.reason_app_muted) {
        uint64_t id;
        randomGet(&id, sizeof(id));
        bool sent = ptc_notification_test_send(&ui->notification_test, ui->client.storage, APP_ROOT,
            notification_now_ms(), id, ptc_ui_text(PTC_UI_T_NOTICE_TEST_TITLE), ptc_ui_text(PTC_UI_T_NOTICE_TEST_BODY));
        message = sent ? PTC_UI_T_NOTICE_TEST_SENT : PTC_UI_T_NOTICE_TEST_FAILED;
    }
    snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s", ptc_ui_text(message));
}

void open_notification_preferences(UiState *ui)
{
    probe_notification_environment(ui);
    ui->model.reason_test_message[0] = '\0';
    ui->model.notification_checked = false;
    ui->model.overlay = PTC_UI_OVERLAY_NOTIFICATIONS;
    ui->model.overlay_selection = 0;
    ui->model.notification_preview = 0;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s", ptc_ui_text(PTC_UI_T_ALERT_PREFERENCES));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s", ptc_ui_text(PTC_UI_T_REASON_NOTICE_EXPERIMENT));
}

bool toggle_notification_preference(UiState *ui, int index)
{
    if (index != PTC_UI_NOTIFICATION_TOGGLE) return false;
    bool notice = ui->model.reason_notifications_enabled;
    ui->model.reason_notifications_enabled = !notice;
    if (save_ui_preferences(ui)) {
        if (!notice) {
            PtcUltrahandPrepare prepared = ptc_ultrahand_prepare_notifications(ui->client.storage);
            probe_notification_environment(ui);
            snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(
                prepared == PTC_ULTRAHAND_PREPARE_SAVED ? PTC_UI_T_REASON_NOTICE_PREPARED :
                prepared == PTC_ULTRAHAND_PREPARE_ALREADY_ON ? PTC_UI_T_REASON_NOTICE_EXTERNAL_ON :
                PTC_UI_T_REASON_NOTICE_PREPARE_FAILED));
        } else {
            /* Disabling own hints keeps Ultrahand's global switch, but cleans PlayWise's own boot preload block. */
            if (ptc_ultrahand_preload_inspect(ui->client.storage) == 1)
                (void)ptc_ultrahand_preload_remove(ui->client.storage);
            probe_notification_environment(ui);
        }
        complete_setup_option(ui, PTC_UI_SETUP_OPTION_NOTIFICATIONS);
        return true;
    }
    ui->model.reason_notifications_enabled = notice;
    return false;
}

bool toggle_notification_preload(UiState *ui)
{
    if (!ui) return false;
    if (!ui->model.reason_notifications_enabled) {
        snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                 ptc_ui_text(PTC_UI_T_NOTICE_PRELOAD_NEEDS_ENABLE));
        return false;
    }
    bool prev = ui->model.reason_overlay_preload_enabled;
    if (!prev) {
        PtcUltrahandPrepare prepared = ptc_ultrahand_preload_prepare(ui->client.storage);
        if (prepared != PTC_ULTRAHAND_PREPARE_SAVED && prepared != PTC_ULTRAHAND_PREPARE_ALREADY_ON) {
            probe_notification_environment(ui);
            snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                     ptc_ui_text(prepared == PTC_ULTRAHAND_PREPARE_UNAVAILABLE
                                 ? PTC_UI_T_NOTICE_PRELOAD_UNAVAILABLE
                                 : PTC_UI_T_REASON_NOTICE_SAVE_FAILED));
            return false;
        }
        ui->model.reason_overlay_preload_enabled = true;
        if (!save_ui_preferences(ui)) {
            ui->model.reason_overlay_preload_enabled = false;
            if (prepared == PTC_ULTRAHAND_PREPARE_SAVED)
                (void)ptc_ultrahand_preload_remove(ui->client.storage);
            probe_notification_environment(ui);
            snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                     ptc_ui_text(PTC_UI_T_REASON_NOTICE_SAVE_FAILED));
            return false;
        }
        probe_notification_environment(ui);
        snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                 ptc_ui_text(PTC_UI_T_NOTICE_PRELOAD_SAVED));
        return true;
    } else {
        ui->model.reason_overlay_preload_enabled = false;
        if (!save_ui_preferences(ui)) {
            ui->model.reason_overlay_preload_enabled = true;
            snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                     ptc_ui_text(PTC_UI_T_REASON_NOTICE_SAVE_FAILED));
            return false;
        }
        (void)ptc_ultrahand_preload_remove(ui->client.storage);
        probe_notification_environment(ui);
        snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s",
                 ptc_ui_text(PTC_UI_T_NOTICE_PRELOAD_REMOVED));
        return true;
    }
}

void handle_notification_preferences_input(UiState *ui, u64 down)
{
    int sel = ui->model.overlay_selection;
    if (sel < 0 || sel > PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1) sel = PTC_UI_NOTIFICATION_TOGGLE;
    if (down & HidNpadButton_B) ptc_ui_cancel_overlay(&ui->model);
    else if (down & HidNpadButton_L) {
        ui->model.notification_preview = 0;
    } else if (down & HidNpadButton_R) {
        ui->model.notification_preview = 1;
    } else if (down & HidNpadButton_X) {
        if (toggle_notification_preload(ui)) ptc_audio_play(PTC_SE_TOGGLE);
        else ptc_audio_play(PTC_SE_ERROR);
    } else if (down & HidNpadButton_Up) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == PTC_UI_NOTIFICATION_PROBE) ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0;
        else if (sel == PTC_UI_NOTIFICATION_TEST) ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0) ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PRELOAD;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1) ui->model.overlay_selection = PTC_UI_NOTIFICATION_TOGGLE;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PRELOAD) ui->model.overlay_selection = PTC_UI_NOTIFICATION_TOGGLE;
    } else if (down & HidNpadButton_Down) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == PTC_UI_NOTIFICATION_TOGGLE) ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PRELOAD;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PRELOAD) {
            ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0;
            ui->model.notification_preview = 0;
        } else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0) ui->model.overlay_selection = PTC_UI_NOTIFICATION_PROBE;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1) ui->model.overlay_selection = PTC_UI_NOTIFICATION_TEST;
    } else if (down & HidNpadButton_Left) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == PTC_UI_NOTIFICATION_TEST) ui->model.overlay_selection = PTC_UI_NOTIFICATION_PROBE;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1) {
            ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0;
            ui->model.notification_preview = 0;
        }
    } else if (down & HidNpadButton_Right) {
        ptc_audio_play(PTC_SE_FOCUS);
        if (sel == PTC_UI_NOTIFICATION_PROBE) ui->model.overlay_selection = PTC_UI_NOTIFICATION_TEST;
        else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0) {
            ui->model.overlay_selection = PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1;
            ui->model.notification_preview = 1;
        }
    } else if (down & HidNpadButton_A) {
        if (sel == PTC_UI_NOTIFICATION_PROBE) {
            probe_notification_environment(ui);
            ui->model.notification_checked = true;
            PtcUiTextId result = ui->model.reason_app_muted ? PTC_UI_T_NOTICE_PROBED_MUTED :
                !ui->model.reason_overlay_installed ? PTC_UI_T_NOTICE_PROBED_MISSING :
                !ui->model.reason_detail_ready ? PTC_UI_T_NOTICE_PROBED_NEED_HIDE : PTC_UI_T_NOTICE_PROBED;
            snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s", ptc_ui_text(result));
        } else if (sel == PTC_UI_NOTIFICATION_TEST) {
            test_notification(ui);
        } else if (sel == PTC_UI_NOTIFICATION_FOCUS_PRELOAD) {
            if (toggle_notification_preload(ui)) ptc_audio_play(PTC_SE_TOGGLE);
            else ptc_audio_play(PTC_SE_ERROR);
        } else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_0) {
            ui->model.notification_preview = 0;
        } else if (sel == PTC_UI_NOTIFICATION_FOCUS_PREVIEW_1) {
            ui->model.notification_preview = 1;
        } else if (sel == PTC_UI_NOTIFICATION_TOGGLE) {
            ui->model.message[0] = '\0';
            if (!toggle_notification_preference(ui, PTC_UI_NOTIFICATION_TOGGLE))
                snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_REASON_NOTICE_SAVE_FAILED));
            else ptc_audio_play(PTC_SE_TOGGLE);
            snprintf(ui->model.reason_test_message, sizeof(ui->model.reason_test_message), "%s", ui->model.message);
        }
    }
}

u64 shortcut_preset_mask(int index)
{
    static const u64 masks[] = {
        HidNpadButton_L | HidNpadButton_R,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Up,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Down,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Left,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Right,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Plus,
        HidNpadButton_L | HidNpadButton_R | HidNpadButton_Minus,
        HidNpadButton_ZL | HidNpadButton_ZR,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Up,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Down,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Left,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Right,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Plus,
        HidNpadButton_ZL | HidNpadButton_ZR | HidNpadButton_Minus
    };
    if (index < 0 || index >= PTC_UI_SHORTCUT_PRESET_COUNT) {
        return masks[0];
    }
    return masks[index];
}

bool shortcut_mask_valid(u64 mask)
{
    return mask != 0 && (mask & ~((u64)CUSTOM_SHORTCUT_VALID_MASK)) == 0;
}

static bool parse_shortcut_mask(const char *text, u64 *out)
{
    char *end = NULL;
    unsigned long long value;
    if (!text || !text[0] || !out) {
        return false;
    }
    value = strtoull(text, &end, 16);
    if (end == text || *end != '\0' || value == 0) {
        return false;
    }
    if (!shortcut_mask_valid((u64)value)) {
        return false;
    }
    *out = (u64)value;
    return true;
}

static void append_shortcut_token(char *out, size_t out_size, bool *first, const char *token)
{
    size_t length;
    if (!out || !first || !token || !token[0]) {
        return;
    }
    length = strlen(out);
    snprintf(out + length, out_size > length ? out_size - length : 0,
             "%s%s", *first ? "" : " + ", token);
    *first = false;
}

static void format_shortcut_label(u64 mask, char *out, size_t out_size)
{
    const struct {
        u64 mask;
        const char *label;
    } buttons[] = {
        {HidNpadButton_B, "B"},
        {HidNpadButton_L, "L"},
        {HidNpadButton_ZL, "ZL"},
        {HidNpadButton_R, "R"},
        {HidNpadButton_ZR, "ZR"},
        {HidNpadButton_Up, ptc_ui_text(PTC_UI_T_ON_3)},
        {HidNpadButton_Down, ptc_ui_text(PTC_UI_T_NEXT)},
        {HidNpadButton_Left, ptc_ui_text(PTC_UI_T_LEFT)},
        {HidNpadButton_Right, ptc_ui_text(PTC_UI_T_RIGHT)},
        {HidNpadButton_X, "X"},
        {HidNpadButton_Y, "Y"},
        {HidNpadButton_Plus, "Plus(+)"},
        {HidNpadButton_Minus, "Minus(-)"}
    };
    bool first = true;
    size_t index;
    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    for (index = 0; index < sizeof(buttons) / sizeof(buttons[0]); ++index) {
        if ((mask & buttons[index].mask) != 0) {
            append_shortcut_token(out, out_size, &first, buttons[index].label);
        }
    }
    if (first) {
        snprintf(out, out_size, "%s", ptc_ui_text(PTC_UI_T_NOT_SET));
    }
}

void refresh_custom_shortcut_label(UiState *ui)
{
    if (!ui) {
        return;
    }
    format_shortcut_label(ui->model.custom_shortcut_mask,
                          ui->model.custom_shortcut_label,
                          sizeof(ui->model.custom_shortcut_label));
}

void refresh_shortcut_draft_label(UiState *ui)
{
    if (!ui) return;
    format_shortcut_label(ui->model.shortcut_draft_mask,
                          ui->model.shortcut_draft_label,
                          sizeof(ui->model.shortcut_draft_label));
}

void load_ui_preferences(UiState *ui)
{
    ui->model.update_check_on_startup = true;
    ui->model.calendar_check_on_startup = true;
#ifdef PLAYWISE_EDEN
    ui->model.calendar_check_unavailable = true;
#endif
    ui->model.update_stable_only = false;
    ui->model.reason_notifications_enabled = false;
    ui->model.reason_overlay_preload_enabled = false;
    char text[RESULT_TEXT_SIZE];
    u64 mask;
    cJSON *root;
    const cJSON *item;
    if (!ui) {
        return;
    }
    ui->model.custom_shortcut_mask = shortcut_preset_mask(PTC_UI_SHORTCUT_PRESET_LR);
    ui->model.custom_shortcut_enabled = false;
    ui->model.show_parent_shortcut_hint = true;
    ui->model.setup_step = 0;
    ui->model.setup_completion_known = false;
    ui->model.setup_wizard_completed = false;
    ui->model.setup_legacy_completed_candidate = false;
    load_setup_options(ui);
    ui->model.setup_shortcut_index = PTC_UI_SHORTCUT_PRESET_LR;
    ui->model.setup_theme_index = PTC_UI_THEME_SYSTEM;
    ui->model.setup_eye_care_enabled = false;
    ui->model.setup_bedtime_enabled = false;
    ui->theme_preference = PTC_UI_THEME_SYSTEM;
    ui->theme_style = PTC_UI_THEME_STYLE_SLATE;
    ptc_ui_theme_set_style(ui->theme_style);
    ui->language_preference = PTC_UI_LANGUAGE_SYSTEM;
    ui->model.language_preference = PTC_UI_LANGUAGE_SYSTEM;
    ui->system_language = PTC_UI_SYSTEM_LANGUAGE_UNKNOWN;
    ui->system_theme = PTC_UI_SYSTEM_THEME_UNAVAILABLE;
    ui->theme_view = ptc_ui_theme_make_styled_view(ui->theme_preference, ui->theme_style, ui->system_theme);
    ptc_audio_set_enabled(true);
    ui->model.shortcut_draft_mask = ui->model.custom_shortcut_mask;
    ui->model.shortcut_draft_enabled = false;
    ui->model.shortcut_draft_show_hint = true;
    refresh_shortcut_draft_label(ui);
    if (!ui->client.storage->vtable->read_text(ui->client.storage, CONFIG_PATH, text, sizeof(text))) {
        refresh_custom_shortcut_label(ui);
        return;
    }
    root = cJSON_Parse(text);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        refresh_custom_shortcut_label(ui);
        return;
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "parent_shortcut_mask");
    if (cJSON_IsString(item) && parse_shortcut_mask(item->valuestring, &mask)) {
        ui->model.custom_shortcut_mask = mask;
        /* Existing installations predate the explicit enabled flag. */
        ui->model.custom_shortcut_enabled = true;
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "custom_shortcut_enabled");
    if (cJSON_IsBool(item)) {
        ui->model.custom_shortcut_enabled = cJSON_IsTrue(item);
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "show_parent_shortcut_hint");
    if (cJSON_IsBool(item)) {
        ui->model.show_parent_shortcut_hint = cJSON_IsTrue(item);
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "theme");
    if (cJSON_IsString(item)) {
        PtcUiThemePreference preference;
        if (ptc_ui_theme_parse_preference(item->valuestring, &preference)) {
            ui->theme_preference = preference;
        }
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "theme_style");
    if (cJSON_IsString(item)) {
        PtcUiThemeStyle style;
        if (ptc_ui_theme_parse_style(item->valuestring, &style)) {
            ui->theme_style = style;
            ptc_ui_theme_set_style(style);
        }
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "ui_language");
    if (cJSON_IsString(item)) {
        PtcUiLanguagePreference preference;
        if (ptc_ui_language_parse_preference(item->valuestring, &preference))
            ui->language_preference = preference;
    }
    ui->model.language_preference = ui->language_preference;
    item = cJSON_GetObjectItemCaseSensitive(root, "update_check_on_startup");
    if (cJSON_IsBool(item)) ui->model.update_check_on_startup = cJSON_IsTrue(item);
    item = cJSON_GetObjectItemCaseSensitive(root, "calendar_check_on_startup");
    ui->model.calendar_check_on_startup = cJSON_IsBool(item) ?
        cJSON_IsTrue(item) : ui->model.update_check_on_startup;
    item = cJSON_GetObjectItemCaseSensitive(root, "update_stable_only");
    if (cJSON_IsBool(item)) ui->model.update_stable_only = cJSON_IsTrue(item);
    item = cJSON_GetObjectItemCaseSensitive(root, "sound_effects_enabled");
    ui->model.reason_notifications_enabled = cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(root, "reason_notifications_enabled"));
    ui->model.reason_overlay_preload_enabled = cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(root, "reason_overlay_preload_enabled"));
    if (cJSON_IsBool(item)) {
        ptc_audio_set_enabled(cJSON_IsTrue(item));
    } else {
        ptc_audio_set_enabled(true);
    }
    ui->theme_view = ptc_ui_theme_make_styled_view(ui->theme_preference, ui->theme_style, ui->system_theme);
    item = cJSON_GetObjectItemCaseSensitive(root, "setup_wizard_step");
    ui->model.setup_theme_index = ui->theme_preference;
    if (cJSON_IsNumber(item)) {
        ui->model.setup_legacy_completed_candidate = item->valueint == 0;
        cJSON *wizard_version = cJSON_GetObjectItemCaseSensitive(root, "setup_wizard_version");
        ui->model.setup_step = ptc_ui_migrate_setup_step(
            item->valueint, cJSON_IsNumber(wizard_version) ? wizard_version->valueint : 1);
        /* An explicitly completed old wizard remains completed even if its
           backend is unavailable or has since entered protection. */
        if (item->valueint == 0 && cJSON_IsNumber(wizard_version) &&
            wizard_version->valueint > 0 && wizard_version->valueint < 5) {
            ui->model.setup_completion_known = true;
            ui->model.setup_wizard_completed = true;
        }
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "setup_wizard_completed");
    if (cJSON_IsBool(item)) {
        ui->model.setup_completion_known = true;
        ui->model.setup_wizard_completed = cJSON_IsTrue(item);
        if (ui->model.setup_wizard_completed) ui->model.setup_step = 0;
    }
    for (int index = 0; index < PTC_UI_SHORTCUT_PRESET_COUNT; ++index) {
        if (ui->model.custom_shortcut_mask == shortcut_preset_mask(index)) {
            ui->model.setup_shortcut_index = index;
            break;
        }
    }
    cJSON_Delete(root);
    refresh_custom_shortcut_label(ui);
    ui->model.shortcut_draft_mask = ui->model.custom_shortcut_mask;
    ui->model.shortcut_draft_enabled = ui->model.custom_shortcut_enabled;
    ui->model.shortcut_draft_show_hint = ui->model.show_parent_shortcut_hint;
    refresh_shortcut_draft_label(ui);
}

bool save_ui_preferences(UiState *ui)
{
    char text[RESULT_TEXT_SIZE];
    char mask_text[32];
    cJSON *root;
    char *rendered;
    bool ok;
    if (!ui || !shortcut_mask_valid(ui->model.custom_shortcut_mask)) {
        return false;
    }
    if (ui->client.storage->vtable->read_text(ui->client.storage, CONFIG_PATH, text, sizeof(text))) {
        root = cJSON_Parse(text);
        if (!cJSON_IsObject(root)) {
            cJSON_Delete(root);
            return false;
        }
    } else {
        root = cJSON_CreateObject();
        cJSON_AddNumberToObject(root, "version", 1);
    }
    snprintf(mask_text, sizeof(mask_text), "%llx", (unsigned long long)ui->model.custom_shortcut_mask);
    cJSON_DeleteItemFromObject(root, "parent_shortcut_mask");
    cJSON_AddStringToObject(root, "parent_shortcut_mask", mask_text);
    cJSON_DeleteItemFromObject(root, "custom_shortcut_enabled");
    cJSON_AddBoolToObject(root, "custom_shortcut_enabled", ui->model.custom_shortcut_enabled);
    cJSON_DeleteItemFromObject(root, "show_parent_shortcut_hint");
    cJSON_AddBoolToObject(root, "show_parent_shortcut_hint", ui->model.show_parent_shortcut_hint);
    cJSON_DeleteItemFromObject(root, "theme");
    cJSON_AddStringToObject(root, "theme", ptc_ui_theme_preference_name(ui->theme_preference));
    cJSON_DeleteItemFromObject(root, "theme_style");
    cJSON_AddStringToObject(root, "theme_style", ptc_ui_theme_style_name(ui->theme_style));
    cJSON_DeleteItemFromObject(root, "ui_language");
    cJSON_AddStringToObject(root, "ui_language",
        ptc_ui_language_preference_name(ui->language_preference));
    cJSON_DeleteItemFromObject(root, "update_check_on_startup");
    cJSON_AddBoolToObject(root, "update_check_on_startup", ui->model.update_check_on_startup);
    cJSON_DeleteItemFromObject(root, "calendar_check_on_startup");
    cJSON_AddBoolToObject(root, "calendar_check_on_startup", ui->model.calendar_check_on_startup);
    cJSON_DeleteItemFromObject(root, "update_stable_only");
    cJSON_AddBoolToObject(root, "update_stable_only", ui->model.update_stable_only);
    cJSON_DeleteItemFromObject(root, "sound_effects_enabled");
    cJSON_AddBoolToObject(root, "sound_effects_enabled", ptc_audio_is_enabled());
    cJSON_DeleteItemFromObject(root, "reason_notifications_enabled");
    cJSON_AddBoolToObject(root, "reason_notifications_enabled", ui->model.reason_notifications_enabled);
    cJSON_DeleteItemFromObject(root, "reason_overlay_preload_enabled");
    cJSON_AddBoolToObject(root, "reason_overlay_preload_enabled", ui->model.reason_overlay_preload_enabled);
    cJSON_DeleteItemFromObject(root, "reason_notification_language");
    cJSON_AddStringToObject(root, "reason_notification_language", ptc_ui_language_preference_name(
        ptc_ui_language_resolve(ui->language_preference, ui->system_language)));
    cJSON_DeleteItemFromObject(root, "setup_wizard_step");
    cJSON_AddNumberToObject(root, "setup_wizard_step", ui->model.setup_step);
    cJSON_DeleteItemFromObject(root, "setup_wizard_version");
    cJSON_AddNumberToObject(root, "setup_wizard_version", 5);
    if (ui->model.setup_completion_known) {
        cJSON_DeleteItemFromObject(root, "setup_wizard_completed");
        cJSON_AddBoolToObject(root, "setup_wizard_completed", ui->model.setup_wizard_completed);
    }
    rendered = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    ok = rendered && ui->client.storage->vtable->write_text_atomic(ui->client.storage, CONFIG_PATH, rendered);
    free(rendered);
    return ok;
}

bool save_setup_step(UiState *ui, int step)
{
    int previous_step;
    if (!ui || step < 0 || step > PTC_UI_SETUP_CONFIRM) {
        return false;
    }
    previous_step = ui->model.setup_step;
    ui->model.setup_step = step;
    if (save_ui_preferences(ui)) {
        return true;
    }
    ptc_ui_setup_record_issue(&ui->model, PTC_UI_SETUP_ISSUE_PROGRESS, PTC_ERR_STORAGE_WRITE_FAILED);
    ui->model.setup_issue_steps[PTC_UI_SETUP_ISSUE_PROGRESS] = previous_step;
    snprintf(ui->model.message, sizeof(ui->model.message), "%s", ptc_ui_text(PTC_UI_T_UNABLE_TO_SAVE_FIRST_TIME_SETUP_PROGRESS));
    return false;
}

void open_language_overlay(UiState *ui)
{
    ui->model.overlay = PTC_UI_OVERLAY_LANGUAGE;
    ui->model.overlay_selection = (int)ui->language_preference;
    snprintf(ui->model.overlay_title, sizeof(ui->model.overlay_title), "%s",
             ptc_ui_text(PTC_UI_T_UI_LANGUAGE));
    snprintf(ui->model.overlay_body, sizeof(ui->model.overlay_body), "%s",
             ptc_ui_text(PTC_UI_T_THE_HOST_APPLICATION_SHARES_THIS_SETTING_WITH));
}
