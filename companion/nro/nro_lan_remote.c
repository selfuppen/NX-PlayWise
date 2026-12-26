#include "nro_app_internal.h"
#include "../../platform/lan_remote.h"

#if defined(PLAYWISE_EDEN) || defined(PLAYWISE_DEVICE_LAB)
#define NET_CONTENT_ROOT APP_ROOT "/net-companion"
#else
#define NET_CONTENT_ROOT PTC_LAN_REMOTE_NET_CONTENT_DIR
#endif

static void lan_feedback(UiState *ui, PtcUiTextId text, bool ok)
{
    ui->model.message[0] = '\0';
    snprintf(ui->model.lan_feedback, sizeof(ui->model.lan_feedback), "%s", ptc_ui_text(text));
    ptc_audio_play(ok ? PTC_SE_CONFIRM : PTC_SE_ERROR);
}

void refresh_lan_remote_state(UiState *ui)
{
    PtcLanRemoteStatus status;
    PtcUiModel *model = &ui->model;
    char address[sizeof(model->lan_display_url)] = "";
    bool version_mismatch = false;
    (void)ptc_lan_remote_probe(ui->client.storage, APP_ROOT, NET_CONTENT_ROOT, &status);
#ifndef PLAYWISE_EDEN
    PtcIpcNetHeartbeat beat;
    if (status.runtime_present && status.running) {
        if (status.runtime_release[0] != '\0' &&
            strcmp(status.runtime_release, PLAYWISE_BUILD_RELEASE_ID) != 0)
            version_mismatch = true;
        if (!ui->transport.suspended && ptc_switch_ipc_query_net_heartbeat(&ui->ipc, &beat)) {
            if (beat.pid == status.runtime_pid && memchr(beat.release, 0, sizeof(beat.release)) &&
                beat.release[0] != '\0' && strcmp(beat.release, PLAYWISE_BUILD_RELEASE_ID) != 0)
                version_mismatch = true;
            (void)ptc_lan_remote_renew(&status, &beat, PLAYWISE_BUILD_RELEASE_ID);
        }
    }
    /* The handover file survives process exits and boots. */
    int64_t now = (int64_t)time(NULL);
    if (status.updated_at <= 0 || status.updated_at > now || now - status.updated_at > 15)
        status.runtime_present = false;
#endif
    if (status.config_valid && status.lan_enabled && status.boot2_enabled &&
        (model->eden_mode_controls || (status.nsp_installed && status.web_bundle_ready)) &&
        status.runtime_present && status.running && status.has_remote_secret &&
        status.device_id[0] && status.ip[0] && strcmp(status.runtime_state, "listening") == 0 &&
        status.runtime_port == status.lan_port && status.runtime_key_epoch == status.key_epoch)
        snprintf(address, sizeof(address), "http://%s:%u/", status.ip, (unsigned)status.runtime_port);

    if (model->lan_qr_visible && (!address[0] || strcmp(address, model->lan_display_url) != 0 ||
        status.key_epoch != model->lan_key_epoch))
        ptc_ui_clear_pairing_qr(model);
    model->lan_config_valid = status.config_valid;
    model->lan_enabled = status.lan_enabled;
    model->lan_port = status.lan_port;
    model->lan_key_epoch = status.key_epoch;
    model->lan_nsp_installed = status.nsp_installed;
    model->lan_boot2_enabled = status.boot2_enabled;
    model->lan_web_ready = status.web_bundle_ready;
    model->lan_running = status.runtime_present && status.running;
    model->lan_has_secret = status.has_remote_secret;
    model->lan_runtime_present = status.runtime_present;
    model->lan_version_mismatch = version_mismatch;
    snprintf(model->lan_ip, sizeof(model->lan_ip), "%s", status.ip);
    snprintf(model->lan_runtime_state, sizeof(model->lan_runtime_state), "%s", status.runtime_state);
    snprintf(model->lan_display_url, sizeof(model->lan_display_url), "%s", address);
}

void open_lan_remote_overlay(UiState *ui)
{
    ptc_ui_clear_pairing_qr(&ui->model);
    refresh_lan_remote_state(ui);
    ui->model.overlay = PTC_UI_OVERLAY_LAN_REMOTE;
    ui->model.overlay_selection = PTC_UI_LAN_REMOTE_TOGGLE;
    ui->model.lan_feedback[0] = '\0';
    ui->model.message[0] = '\0';
}

static void toggle_lan_remote(UiState *ui)
{
    PtcUiModel *model = &ui->model;
    bool enabled = !model->lan_enabled && !model->lan_boot2_enabled;
    uint8_t random[32];
    const uint8_t *key_seed = NULL;
#ifdef PLAYWISE_EDEN
    const bool allow_uninstalled = true;
#else
    const bool allow_uninstalled = false;
#endif
    if (enabled && !allow_uninstalled && (!model->lan_nsp_installed || !model->lan_web_ready)) {
        lan_feedback(ui, PTC_UI_T_LAN_INSTALL_REQUIRED, false);
        return;
    }
    if (enabled && !model->lan_has_secret) {
        if (!switch_random(random, sizeof(random), NULL)) {
            ptc_lan_remote_clear(random, sizeof(random));
            lan_feedback(ui, PTC_UI_T_LAN_SAVE_FAILED, false);
            return;
        }
        key_seed = random;
    }
    ptc_ui_clear_pairing_qr(model);
    bool ok = ptc_lan_remote_set_enabled(ui->client.storage, APP_ROOT, NET_CONTENT_ROOT,
                                        enabled, key_seed, allow_uninstalled);
    ptc_lan_remote_clear(random, sizeof(random));
    refresh_lan_remote_state(ui);
    if (ok) complete_setup_option(ui, PTC_UI_SETUP_OPTION_LAN_REMOTE);
    if (!ok) lan_feedback(ui, PTC_UI_T_LAN_SAVE_FAILED, false);
    else if (!enabled) lan_feedback(ui, PTC_UI_T_LAN_DISABLED_SAVED, true);
    else if (allow_uninstalled) lan_feedback(ui, PTC_UI_T_LAN_EDEN_SAVED, true);
    else if (!model->lan_running) lan_feedback(ui, PTC_UI_T_LAN_RESTART_REQUIRED, true);
    else lan_feedback(ui, PTC_UI_T_LAN_ENABLED_SAVED, true);
}

static void cycle_lan_port(UiState *ui)
{
    unsigned preset = 0;
    for (unsigned i = 0; i < PTC_LAN_REMOTE_PRESET_COUNT; ++i) {
        if (ui->model.lan_port == ptc_lan_remote_presets[i]) {
            preset = (i + 1) % PTC_LAN_REMOTE_PRESET_COUNT;
            break;
        }
    }
    ptc_ui_clear_pairing_qr(&ui->model);
    bool ok = ptc_lan_remote_set_port(ui->client.storage, APP_ROOT, ptc_lan_remote_presets[preset]);
    refresh_lan_remote_state(ui);
    if (ok) complete_setup_option(ui, PTC_UI_SETUP_OPTION_LAN_REMOTE);
    lan_feedback(ui, ok ? PTC_UI_T_LAN_PORT_SAVED : PTC_UI_T_LAN_SAVE_FAILED, ok);
}

static void toggle_lan_qr(UiState *ui)
{
    PtcUiModel *model = &ui->model;
    if (model->lan_qr_visible) {
        ptc_ui_clear_pairing_qr(model);
        ptc_audio_play(PTC_SE_TOGGLE);
        return;
    }
    refresh_lan_remote_state(ui);
    if (!model->lan_display_url[0]) {
        lan_feedback(ui, PTC_UI_T_LAN_PAIRING_UNAVAILABLE, false);
        return;
    }

    char url[160];
    uint8_t temp[PTC_UI_LAN_QR_BUFFER_SIZE];
    bool ok = ptc_lan_remote_build_pairing_url(ui->client.storage, APP_ROOT, model->lan_ip,
                    model->lan_port, url, sizeof(url)) &&
        qrcodegen_encodeText(url, temp, ui->lan_qr_matrix, qrcodegen_Ecc_MEDIUM,
            qrcodegen_VERSION_MIN, PTC_UI_LAN_QR_VERSION_MAX, qrcodegen_Mask_AUTO, true);
    ptc_lan_remote_clear(url, sizeof(url));
    ptc_lan_remote_clear(temp, sizeof(temp));
    if (!ok) {
        ptc_lan_remote_clear(ui->lan_qr_matrix, sizeof(ui->lan_qr_matrix));
        lan_feedback(ui, PTC_UI_T_LAN_QR_FAILED, false);
        return;
    }
    model->lan_qr_visible = true;
    model->lan_qr_matrix = ui->lan_qr_matrix;
    ptc_audio_play(PTC_SE_TOGGLE);
}

void confirm_lan_remote_rotation(UiState *ui)
{
    uint8_t random[32];
    ptc_ui_clear_pairing_qr(&ui->model);
    bool ok = !ui->waiting && switch_random(random, sizeof(random), NULL) &&
        ptc_lan_remote_rotate_secret(ui->client.storage, APP_ROOT, random, NULL);
    ptc_lan_remote_clear(random, sizeof(random));
    refresh_lan_remote_state(ui);
    ui->model.overlay = PTC_UI_OVERLAY_LAN_REMOTE;
    ui->model.overlay_selection = PTC_UI_LAN_REMOTE_ROTATE;
    lan_feedback(ui, ok ? PTC_UI_T_LAN_ROTATED : PTC_UI_T_LAN_SAVE_FAILED, ok);
}

void handle_lan_remote_input(UiState *ui, u64 down)
{
    PtcUiModel *model = &ui->model;
    if (down & HidNpadButton_B) {
        ptc_audio_play(PTC_SE_CANCEL);
        ptc_ui_cancel_overlay(model);
        return;
    }
    if (down & HidNpadButton_Y) {
        /* A fresh probe can observe external edits; require an explicit reveal again. */
        ptc_ui_clear_pairing_qr(model);
        refresh_lan_remote_state(ui);
        lan_feedback(ui, PTC_UI_T_LAN_REFRESHED, true);
        return;
    }
    if ((down & HidNpadButton_Up) && model->overlay_selection > 0) {
        --model->overlay_selection;
        ptc_audio_play(PTC_SE_FOCUS);
    } else if ((down & HidNpadButton_Down) && model->overlay_selection < PTC_UI_LAN_REMOTE_ROTATE) {
        ++model->overlay_selection;
        ptc_audio_play(PTC_SE_FOCUS);
    } else if (down & HidNpadButton_A) {
        bool allowed = (model->view == PTC_UI_PARENT && !model->parent_support_only) ||
            (model->view == PTC_UI_SETUP && ui->setup_parent_authorized);
        if (!allowed || ui->waiting) return;
        model->lan_feedback[0] = '\0';
        refresh_lan_remote_state(ui);
        if (!model->lan_config_valid) {
            lan_feedback(ui, PTC_UI_T_LAN_CONFIG_INVALID, false);
            return;
        }
        switch (model->overlay_selection) {
        case PTC_UI_LAN_REMOTE_TOGGLE: toggle_lan_remote(ui); break;
        case PTC_UI_LAN_REMOTE_PORT: cycle_lan_port(ui); break;
        case PTC_UI_LAN_REMOTE_QR: toggle_lan_qr(ui); break;
        case PTC_UI_LAN_REMOTE_ROTATE:
            ptc_ui_clear_pairing_qr(model);
            open_confirm_overlay(ui, PTC_UI_OPERATION_ROTATE_LAN_SECRET, ptc_ui_text(PTC_UI_T_LAN_ROTATE),
                                 ptc_ui_text(PTC_UI_T_LAN_ROTATE_CONFIRM));
            break;
        }
    }
}
