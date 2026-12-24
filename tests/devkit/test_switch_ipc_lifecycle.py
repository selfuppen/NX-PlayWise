#!/usr/bin/env python3
from __future__ import annotations

import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    header = (ROOT / "companion/switch_ipc_client.h").read_text(encoding="utf-8")
    client = (ROOT / "companion/switch_ipc_client.c").read_text(encoding="utf-8")
    bridge = (ROOT / "companion/overlay/bridge.c").read_text(encoding="utf-8")
    overlay = (ROOT / "companion/overlay/source/main.cpp").read_text(encoding="utf-8")
    lab_nro = (ROOT / "device_lab/nro/main.c").read_text(encoding="utf-8")
    lab_overlay = (ROOT / "device_lab/overlay/source/main.cpp").read_text(encoding="utf-8")
    pctl_adapter = (ROOT / "platform/switch/pctl_adapter.c").read_text(encoding="utf-8")
    libtesla = (ROOT / "companion/overlay/vendor/libtesla/include/tesla.hpp").read_text(encoding="utf-8")
    overlay_makefile = (ROOT / "companion/overlay/Makefile").read_text(encoding="utf-8")
    hot_reload = (ROOT / "companion/nro/hot_reload.c").read_text(encoding="utf-8")
    sysmodule = (ROOT / "sysmodule/source/main.c").read_text(encoding="utf-8")
    reason_notification = (ROOT / "sysmodule/reason_notification.h").read_text(encoding="utf-8")
    hidden_poll = (ROOT / "companion/overlay/hidden_poll.h").read_text(encoding="utf-8")
    power_ledger = (ROOT / "sysmodule/power_ledger.h").read_text(encoding="utf-8")
    nro_main = (ROOT / "companion/nro/main.c").read_text(encoding="utf-8")
    nro_source = "\n".join(
        (ROOT / "companion/nro" / name).read_text(encoding="utf-8")
        for name in (
            "main.c",
            "nro_runtime.c",
            "nro_requests.c",
            "nro_setup.c",
            "nro_security.c",
            "nro_pairing.c",
            "nro_history.c",
            "nro_policy_requests.c",
            "nro_support.c",
            "nro_actions.c",
            "nro_page_input.c",
            "nro_input.c",
            "nro_overlay_plan_input.c",
            "nro_overlay_account_input.c",
            "nro_touch_input.c",
            "nro_app_internal.h",
        )
    )

    require("bool sm_initialized;" in header, "Switch IPC client must track its retained SM session")
    require("rc = smInitialize();" in client, "Switch IPC client init must retain an SM session")
    require("client->sm_initialized = true;" in client, "successful SM initialization must be recorded")
    require("if (!client || !client->sm_initialized) return false;" in client,
            "IPC connect must not call smGetService without a retained SM session")
    require("if (client->sm_initialized)" in client and "smExit();" in client,
            "Switch IPC client exit must release its retained SM session")
    net_client = client.split("#ifdef PTC_IPC_CLIENT_NET\n", 1)[1].split("#endif", 1)[0]
    for operation in ("submit", "get_result"):
        body = net_client.split(f"bool ptc_switch_ipc_net_{operation}(", 1)[1].split("\n}", 1)[0]
        reconnect = "if (!client->initialized && !backend_connect(client)) return false;"
        dispatch = f"dispatch_{operation}(client,"
        require(reconnect in body and dispatch in body and body.index(reconnect) < body.index(dispatch),
                f"net IPC {operation} must reconnect before dispatch and stop if reconnection fails")
    require("ptc_companion_transport_cancel(&bridge->transport);" in bridge,
            "Overlay bridge exit must close any outstanding IPC wait event")
    require("ptc_switch_ipc_client_exit(&bridge->ipc);" in bridge,
            "Overlay bridge exit must release the service and SM session")
    exit_pos = overlay.index("ptc_overlay_bridge_exit(&bridge_);")
    unmount_pos = overlay.index('fsdevUnmountDevice("sdmc");', exit_pos)
    require(exit_pos < unmount_pos, "Overlay IPC resources must close before SD is unmounted")
    require("fsdevMountSdmc()" not in lab_nro,
            "Device Lab NRO must use the SD mount provided by the default libnx runtime")
    require('fsdevUnmountDevice("sdmc")' not in lab_nro,
            "Device Lab NRO must leave the default libnx SD mount to runtime teardown")
    require("smInitialize()" not in lab_nro and "smExit()" not in lab_nro,
            "Device Lab NRO must use the SM lifecycle provided by the default libnx runtime")
    require("smGetService" not in lab_nro,
            "Device Lab NRO must never synchronously query the optional pwtl:u service")
    require("DEVICE_LAB_FLAGS_DIR" in lab_nro and "STANDARD_FLAGS_DIR" in lab_nro,
            "Device Lab NRO must materialize both boot-flag parent directories before switching")
    require("hidInitializeTouchScreen();" in lab_nro,
            "Device Lab NRO must activate touch before reading touch states")
    require("ptc_switch_ipc_client_init" not in lab_overlay and
            "ptc_switch_ipc_backend" not in lab_overlay,
            "Device Lab Overlay startup must use the durable SD queue without retaining pwtl:u")
    require("nullptr, nullptr" in lab_overlay,
            "Device Lab Overlay transport must explicitly select the SD queue")
    require("char request[1024];" in lab_overlay and
            "static_cast<std::size_t>(written) >= sizeof(request)" in lab_overlay,
            "Device Lab Overlay must reject a request instead of submitting truncated JSON")
    require("for (u16 i = this->m_focusedIndex; i-- > 0;)" in libtesla,
            "vendored libtesla must traverse upward without unsigned-index underflow")
    require("-Wno-type-limits" not in overlay_makefile,
            "the standard Overlay build must not hide unsigned-index diagnostics")
    require("detail::GlyphCache<Glyph, 512, 256 * 1024> m_glyphCache;" in libtesla,
            "Overlay bitmap cache must have fixed metadata and a 256 KiB budget")
    require("std::unordered_map<u64, Glyph>" not in libtesla,
            "Overlay glyphs must not accumulate in an unbounded map")
    require("stbtt_FreeBitmap(bitmap, nullptr)" in libtesla and
            "this->m_glyphCache.clear();" in libtesla,
            "Overlay glyph ownership and renderer exit must release bitmaps")
    require("TESLA_DISABLE_EMOJI_FONT" in overlay,
            "PlayWise must not load unused external emoji fonts on its small heap")
    require("std::atomic<bool> running" in libtesla and
            "std::atomic<bool> overlayOpen" in libtesla,
            "cross-thread Overlay lifecycle flags must be atomic")
    poller = libtesla[libtesla.index("static void backgroundEventPoller"):libtesla.index("template<typename G, typename ...Args>\n    std::unique_ptr<tsl::Gui>& changeTo")]
    require("Overlay::get()->hide()" not in poller and "shData->hideRequested = true;" in poller,
            "the input thread must signal hide instead of modifying GUI state")
    loop = libtesla[libtesla.index("static inline int loop(int argc, char** argv)"):]
    require("detail::inputPollNs(\n                    shData->overlayOpen.load(), shData->keysHeld, tsl::cfg::launchCombo," in poller and
            "shData->touchState.count != 0, pollerTrackedWakeNs, pollerWaitStartNs" in poller and
            "wakeUnlockTracker.observeSample(" in poller,
            "hidden input cadence must account for shortcut, touch and wake unlock tracking")
    require("detail::hiddenWaitNs(overlay->hasHiddenFrame()," in loop and
            "detail::sleepJumpDetected(waitStartNs, wakeNowNs, timeout)" in loop and
            "detail::sleepJumpDetected(pollerWaitStartNs, pollerWakeNowNs, pollerTimeoutNs)" in poller and
            "detail::effectivePowerCooldownUntilNs(" in loop and
            "overlay->wakeEarlyReleaseMode()" in loop and
            "shData.manualComboRequested.exchange(false)" in loop and
            "shData->powerCooldownUntilNs" in poller and
            "overlay->loopHiddenFrame(blocked, hiddenKeysDown)" in loop and
            "--pw-preload" in loop and
            "--pw-reload-once" in loop and
            "overlay->onReloadOnceArg(reloadOnce);" in loop,
            "HOME/POWER bounded cooldowns, sleep-jump guard, unlock early-release, manual combo gating, --pw-preload and --pw-reload-once must stay intact")
    show_pos = loop.index("overlay->show();")
    while_pos = loop.index("while (shData.running)", show_pos)
    close_after_show = loop.index("if (overlay->shouldClose())", show_pos)
    close_inner = loop.index("if (overlay->shouldClose())", while_pos)
    hide_inner = loop.index("if (overlay->shouldHide())", while_pos)
    require(close_after_show < while_pos and close_inner < hide_inner,
            "libtesla loop must check shouldClose() immediately after show() and prioritize shouldClose() over shouldHide()")
    hidden_close_pos = loop.index("if (overlay->shouldClose())", loop.index("overlay->onHiddenPoll(neutral)"))
    require(hidden_close_pos < show_pos,
            "libtesla hidden loop must honor close() requested by onHiddenPoll")
    require("handoff_overlay_on_owner_failure(" in overlay and
            "--pw-reload-once" in overlay and
            'envSetNextLoad("sdmc:/switch/.overlays/ovlmenu.ovl", "ovlmenu.ovl");' in overlay and
            "ptc_input_owner_runtime_release_mismatch(&s_input_owner)" in overlay,
            "PlayWise Overlay must perform bounded single-shot reload or clean ovlmenu handoff on release mismatch")
    input_pages = (ROOT / "companion/overlay/source/input_pages.hpp").read_text(encoding="utf-8")
    require('tsl::setNextOverlay("sdmc:/switch/.overlays/ovlmenu.ovl", "");' in input_pages and
            "if (s_automatic_detail) tsl::Overlay::get()->hide();" in input_pages and
            "else exit_to_overlay_menu();" in input_pages,
            "manual B exit on child root must return visibly to ovlmenu.ovl while auto-opened B stays hidden")
    require("autoBlocked ? nullptr : overlay->hiddenWakeEvent()" in loop and
            "eventWait(&shData.comboEvent, 0)" in loop and "overlay->onHiddenWake(!notificationError)" in loop,
            "IPC wait must preserve HOME/POWER, manual combo priority and timeout fallback")
    require("ptc_sysmodule_idle_wait_ms(wait_ms, fast_poll)" in sysmodule and
            "usage_evidence.active ||" in sysmodule and
            "ptc_reason_notification_busy(&reason_notification)" in sysmodule and
            "reason_enabled ||" not in sysmodule,
            "only capture, pending material and unhandled restriction changes may force fast polling")
    require("!n->blocked && (n->pending || n->detail_pending || n->event.dirty)" in reason_notification,
            "notification fast polling must cover pending toasts, detail offers and unhandled changes only")
    preferences = sysmodule[sysmodule.index("if (notified || reason_ns >= reason_config_ns)"):
                            sysmodule.index("PtcClockSnapshot reason_clock")]
    require(preferences.index("storage->vtable->read_text(") <
            preferences.index("ptc_reason_preferences_update(&reason_preferences, read_ok ? reason_config : NULL)"),
            "IPC refresh must still read current config bytes before checking the parse cache")
    require("reason_config_ns = reason_ns + 5000000000ULL;" in preferences,
            "presentation preference rereads use five seconds even when enabled")
    navigation = overlay[overlay.index("bool should_refresh_on_nav()"):overlay.index("bool maybe_refresh_on_nav(")]
    require("bridge_->waiting" in navigation and "status_is_stale()" in navigation and
            "has_status_snapshot_" in navigation and "last_refresh_tick_ == 0" in navigation and
            "threshold_ns" not in navigation,
            "navigation must reuse the normal snapshot freshness gate and avoid overlapping requests")
    require("begin_status_refresh(PTC_UI_STATUS_COUNTDOWN_END)" in overlay and
            "(void)begin_status_refresh();" in overlay,
            "countdown end and explicit refresh must bypass navigation reuse")
    nro_redemption = (ROOT / "companion/nro/nro_redemption.c").read_text(encoding="utf-8")
    require("ptc_companion_poll_recovered_result(" in overlay and
            "ptc_companion_poll_recovered_result(" in nro_redemption and
            "ptc_companion_read_result(" not in nro_redemption,
            "both clients must use the tested bounded recovery reader")
    # Switch-only wiring that Host C tests cannot compile: the production loop must
    # enable sampled-state coalescing, flush it before the handoff freezes writes and
    # after the loop ends, and keep the freeze ledger free of periodic I/O.
    require("sysmodule.state_persist_interval_s = 30;" in sysmodule and
            "sysmodule.timestamp_persist_interval_s = 60;" in sysmodule and
            "sysmodule.coalesce_summary = true;" in sysmodule,
            "standard backend must coalesce sampling-only state writes")
    require("due && sysmodule.config_read_in_tick && sysmodule.config_cache_valid" in preferences,
            "only current full reads can satisfy a scheduled preference refresh")
    require("!ui->transport.suspended && ptc_switch_ipc_input_blocked" in nro_main and
            "ptc_overlay_ready_sd_allowed(" in overlay and "!ipc_ok && sd_allowed &&" in overlay,
            "input hints must respect handoff and ready fallback must stay bounded")
    server = (ROOT / "sysmodule/ipc_server.c").read_text(encoding="utf-8")
    for command in ("UPDATE_NET_HEARTBEAT", "QUERY_NET_HEARTBEAT", "UPDATE_INPUT_OWNER", "QUERY_INPUT_OWNER"):
        require(f"case PTC_IPC_CMD_{command}:" in server and f"PTC_IPC_CMD_{command}" in client,
                f"optional IPC command {command} must have both endpoints")
    quiesce_pos = sysmodule.index("sysmodule->quiescing = true;")
    require(sysmodule.rfind("ptc_sysmodule_flush_state(sysmodule)", 0, quiesce_pos) != -1 and
            sysmodule.rfind("ptc_sysmodule_flush_summary(sysmodule)", 0, quiesce_pos) != -1 and
            sysmodule.rfind("ptc_sysmodule_flush_timeline(sysmodule)", 0, quiesce_pos) != -1 and
            sysmodule.index("ptc_sysmodule_flush_summary(&sysmodule)") > sysmodule.index("while (!exit_for_handoff)") and
            sysmodule.index("ptc_sysmodule_flush_timeline(&sysmodule)") > sysmodule.index("while (!exit_for_handoff)") and
            sysmodule.index("ptc_sysmodule_flush_state(&sysmodule)") > sysmodule.index("while (!exit_for_handoff)"),
            "coalesced samples and timeline must be flushed before quiescing and after the control loop")
    nro_online = (ROOT / "companion/nro/nro_online_update.c").read_text(encoding="utf-8")
    require("refresh_lan_remote_state(ui);" in nro_online and
            "ptc_update_requires_reboot(" in nro_online and
            "lan_active" in nro_online,
            "online update UI must refresh LAN state and delegate reboot decision to ptc_update_requires_reboot")
    nro_dialogs = (ROOT / "companion/nro/nro_input_dialogs.c").read_text(encoding="utf-8")
    require("ptc_pin_stick_latch_current(&left_stick_state" in nro_dialogs and
            "pin_latch_current_sticks(&left_stick_state, &right_stick_state);" in nro_dialogs and
            "ptc_loop_elapsed_ms(&loop_at_ms, ptc_ui_anim_now_ms())" in nro_dialogs and
            "else if (right_digit >= 0 && !left_stick_state.active)" in nro_dialogs,
            "NRO PIN dialog must latch sticks on open/keyboard return, track elapsed ms and gate right stick")
    overlay_bridge = (ROOT / "companion/overlay/bridge.c").read_text(encoding="utf-8")
    require("ptc_pin_stick_init(&left_pin_stick_);" in overlay and
            "ptc_pin_stick_init(&right_pin_stick_);" in overlay and
            "ptc_pin_stick_latch_current(&left_pin_stick_, left.x, left.y);" in overlay and
            "language_confirm_active_" not in input_pages and
            "disable_bedtime" not in overlay_bridge and
            "restore_install_snapshot" not in overlay_bridge,
            "Overlay must reset/latch PIN sticks and keep simplified NRO/Overlay separation")
    lab_guard = sysmodule.rfind("#ifndef PLAYWISE_DEVICE_LAB", 0, sysmodule.index("sysmodule.state_persist_interval_s = 30;"))
    require(lab_guard != -1 and "#endif" not in sysmodule[lab_guard:sysmodule.index("sysmodule.state_persist_interval_s = 30;")],
            "Device Lab must keep immediate state persistence")
    require("ptc_power_ledger_observe(&power_ledger, reason_ns, reason_clock.unix_seconds, wait_ms, due)" in sysmodule and
            "!reason_stopping && ptc_power_ledger_due(&power_ledger)" in sysmodule and
            '"/support/power-ledger.json"' in sysmodule and
            "ptc_power_ledger_failed(&power_ledger)" in sysmodule,
            "freeze ledger must reuse the loop clocks, stay silent while quiescing and bound write retries")
    require("PTC_POWER_LEDGER_GAP_NS UINT64_C(15000000000)" in power_ledger and
            "PTC_POWER_LEDGER_SETTLE_NS UINT64_C(120000000000)" in power_ledger,
            "freeze ledger thresholds are part of the documented diagnostic contract")
    require("ptc_overlay_hidden_poll_idle_ns(automatic_enabled_, eventActive(&reason_event_), wake_active, 0)" in overlay and
            "ms + PTC_OVERLAY_HIDDEN_CONFIG_MS" in overlay and
            "ptc_overlay_hidden_runtime_next_ms(ms, runtime_known_)" in overlay,
            "hidden Overlay must use the shared IPC-aware cadence and cache the backend identity")
    require("ptc_switch_ipc_client_probe(&bridge_.ipc)" in overlay and
            "ptc_switch_ipc_update_reason_ready(&bridge_.ipc, &ready)" in overlay and
            "ptc_switch_ipc_clear_reason_ready(&bridge_.ipc)" in overlay,
            "hidden Overlay must probe pctc:u, prefer zero-SD-write IPC readiness lease, and clear on show/disable")
    ipc_server = (ROOT / "sysmodule/ipc_server.c").read_text(encoding="utf-8")
    nro_prefs = (ROOT / "companion/nro/nro_preferences.c").read_text(encoding="utf-8")
    require("PTC_IPC_CMD_UPDATE_REASON_READY" in ipc_server and
            "PTC_IPC_CMD_QUERY_REASON_READY" in ipc_server and
            "PTC_IPC_CMD_REQUEST_WAKE_REASON_RECHECK" in ipc_server and
            "ptc_ipc_server_read_reason_ready" in ipc_server and
            "ptc_ipc_server_take_reason_wake_recheck" in ipc_server and
            "reason_notification.read_ready = ptc_ipc_server_read_reason_ready;" in sysmodule and
            "ptc_reason_notification_request_wake_recheck(&reason_notification);" in sysmodule and
            "ptc_switch_ipc_request_wake_reason_recheck(" in overlay and
            "setsysGetLockScreenFlag(" in overlay and
            "ASSERT_FATAL(setsysGetLockScreenFlag" not in overlay and
            "tsl::detail::evaluateWakeRecheck(" in overlay and
            "wake_recheck_pending_ && wake_lock_screen_enabled_" not in overlay and
            "ptc_switch_ipc_query_reason_ready(" in nro_prefs,
            "sysmodule IPC server, overlay wake recheck, and NRO probe must wire RAM readiness and wake re-show safely")
    # An unanswered detail offer is dropped once its observation ages, so the
    # presence lease must stay short and be renewed only from neutral input.
    hidden = overlay[overlay.index("bool onHiddenPoll(bool neutral) override"):overlay.index("void onFrameRendered() override")]
    child_open = overlay[overlay.index("void start_child_open()"):overlay.index("void update() override")]
    detail_status = (ROOT / "companion/overlay/detail_status.h").read_text(encoding="utf-8")
    require("status_expanded_ = false;" in child_open and "child_detail_page_available()," in child_open and
            "!status_expanded_" in child_open and
            "child_drawn_reason_ == offer.reason" in child_open and
            "ptc_overlay_detail_open_matches(&offer, &displayed_summary_, s_input_owner.context.boot," in child_open and
            "strcmp(offer->boot, boot) == 0 && fresh && ptc_overlay_detail_matches(offer, summary)" in detail_status,
            "automatic entry must open home and confirm its drawn cause against the original offer")
    frame_draw = overlay[overlay.index("void draw(tsl::gfx::Renderer *renderer) override"):
                         overlay.index("void layout(u16 parent_x")]
    require(frame_draw.index("!should_draw_()") < frame_draw.index("renderer->clearScreen();") <
            frame_draw.index("renderer->fillScreen(") and
            "!automatic_frame_offer_ || automatic_detail_ready(*automatic_frame_offer_)" in overlay and
            "!bridge_->waiting && !error_ && status_for_open_" in child_open and
            "last_request_kind_ == OverlayRequestKind::Status || last_request_kind_ == OverlayRequestKind::OverlayReady" in child_open and
            "last_refresh_tick_ >= request_started_tick_" in child_open and
            "started_ms >= offer->issued_ms && now_ms < deadline_ms" in detail_status and
            "child_status_fresh(displayed_summary_, day, second)" in child_open,
            "automatic opening must keep the entire frame transparent until its fresh status matches the offer")
    ready_complete = overlay[overlay.index("if (completed_open_status || completing_ready)"):
                             overlay.index("else if (ptc_overlay_bridge_preview_succeeded(bridge_))")]
    ready_submit = overlay[overlay.index("bool begin_overlay_ready()"):overlay.index("static bool is_access_recovery_request")]
    require("!status_for_open_ || !ptc_overlay_open_reply_current(s_owner_visible," in ready_complete and
            "child_detail_page_available(), request_started_tick_, child_open_tick_)" in ready_complete and
            "visible && child_page && started_tick >= opened_tick" in detail_status and
            "remember_status();" in ready_complete and "cancel_child_open();" in ready_complete and
            "begin_status_refresh(" not in ready_complete and
            "status_for_open_ = open_status_pending_;" in ready_submit and
            "ptc_ui_status_trace_record(&s_status_trace, bridge_->request_id, PTC_UI_STATUS_OVERLAY_READY," in ready_submit and
            "manual_open_status" not in overlay,
            "home opening must reuse registration refresh and reject prior-open or protected-page replies")
    require("active_request_kind_ == OverlayRequestKind::OverlayReady" in child_open and
            "ptc_overlay_open_reply_ok(&bridge_->summary, registration)" in child_open and
            hidden.index("gui_->poll_hidden_refresh();") < hidden.index("!gui_->automatic_detail_allowed()"),
            "a hidden child opening must drain its pending registration or status reply")
    require("ready.expires_ms = ms + 1500;" in hidden and "next_ready_ms_ = ms + 1000;" in hidden,
            "hidden Overlay must keep the 1.5s presence lease renewed every second")
    require(hidden.index("ms >= next_config_ms_") < hidden.index("!automatic_enabled_") <
            hidden.index("ptc_reason_detail_runtime(") < hidden.index("!neutral || automatic_failures_ >= PTC_OVERLAY_HIDDEN_FAILURE_LIMIT") <
            hidden.index('ptc_reason_detail_write(s, APP_ROOT, "ready"'),
            "brief identity reads ignore input, but the detail lease needs neutral input")
    require("eventFire(&shData->comboEvent);" in poller and
            "overlay->loopHiddenFrame(true, 0);" in loop and
            loop.index("overlay->loopHiddenFrame(true, 0);") < loop.index("hlp::requestForeground(true);"),
            "HOME/POWER must wake only a suppressed hidden callback before returning to idle")
    diagnostic = overlay[overlay.index("void brief_diagnostic("):overlay.index("PtcFsStorage storage_{};")]
    require("brief_diag_updates_ >= 32" in diagnostic and "brief_diag_failures_ >= 5" in diagnostic and
            "next_brief_diag_ms_ = ms + 1000;" in diagnostic and
            "reason-brief-receiver.json" in diagnostic and 'display_confirmed\\\":false' in diagnostic,
            "resident diagnostic must bound writes and keep visibility unconfirmed")
    require("ptc_overlay_hidden_timing_format(" in diagnostic and 'hidden_timing\\\":%s' in diagnostic and
            "static_cast<size_t>(length) >= sizeof(text)" in diagnostic,
            "hidden timing must share the bounded diagnostic and reject truncated JSON")
    ready_write = hidden.index('ptc_reason_detail_write(s, APP_ROOT, "ready"')
    require(hidden.index("ptc_overlay_hidden_timing_poll(") < hidden.index("ms >= next_config_ms_") and
            hidden.index("ptc_overlay_hidden_timing_ready_begin(") < ready_write <
            hidden.index("ptc_overlay_hidden_timing_ready_end("),
            "hidden timing must retain the poll clock and bracket the actual ready write")
    require("write_text_atomic" not in (ROOT / "companion/overlay/hidden_timing.h").read_text(encoding="utf-8"),
            "hidden timing accumulation must stay memory-only")
    config_begin = hidden.index("&hidden_timing_.config_read,")
    config_read = hidden.index('s->vtable->read_text(s, "sdmc:/switch/playwise/config.json"')
    config_end = hidden.index("ptc_overlay_hidden_timing_read_end(", config_read)
    require(config_read < hidden.index("ptc_reason_notification_preferences(read_ok ? config : nullptr,") < config_end,
            "hidden Overlay must use the shared strict preference parser within its timing sample")
    runtime_begin = hidden.index("&hidden_timing_.runtime_read,")
    runtime_read = hidden.index("runtime_known_ = ptc_reason_detail_runtime(")
    runtime_end = hidden.index("ptc_overlay_hidden_timing_read_end(", runtime_read)
    request_begin = hidden.index("&hidden_timing_.request_read,")
    request_read = hidden.index('bool read_ok = ptc_reason_detail_read(s, APP_ROOT, "request"')
    request_end = hidden.index("ptc_overlay_hidden_timing_read_end(", request_read)
    require(config_begin < config_read < config_end < runtime_begin < runtime_read < runtime_end <
            request_begin < request_read < request_end < hidden.index("if (!read_ok) return false;", request_end),
            "hidden read timing must bracket each actual call and retain failed request reads")
    brief = overlay[overlay.index("bool onHiddenFrame("):overlay.index("bool onHiddenPoll(")]
    brief_render = libtesla[libtesla.index("void loopHiddenFrame("):libtesla.index("bool m_hiddenFrameDrawn")]
    require("requestForeground(" not in brief and "ptc_input_owner_acquire(" not in brief and
            "renderer.clearScreen();" in brief_render,
            "hidden brief rendering must release pixels without acquiring input")
    require("return changed;" in brief and
            brief_render.index("active == this->m_hiddenFrameDrawn && (!active || !changed)") <
            brief_render.index("renderer.startFrame();"),
            "unchanged hidden pixels must not acquire or submit another framebuffer")
    show = overlay[overlay.index("void onShow() override"):overlay.index("void onHide() override")]
    hide = overlay[overlay.index("void onHide() override"):overlay.index("void initServices() override")]
    ack = overlay[overlay.index("void onFrameRendered() override"):overlay.index("void onShow() override")]
    require("prepare_automatic_frame(s_automatic_detail ? &automatic_offer_ : nullptr," in show and
            "prepare_automatic_frame" not in hide and "s_owner_visible = false;" in hide and
            ack.index('ptc_reason_detail_write(s, APP_ROOT, "ack"') < ack.index("prepare_automatic_frame(nullptr)"),
            "the frame gate must stay closed on a cancelled opening and clear after a drawn ACK or manual show")
    require("bool read_due = allowed &&" in brief and
            "ptc_overlay_brief_poll(&brief_notice_, nullptr," in show,
            "hidden suppression and visible entry must skip journal probes")
    require(re.search(r"bool reason_suppressed = reason_preferences\.enabled && !reason_stopping &&\s+"
                      r"reason_sample\.reliable && reason_sample\.restricted &&\s+"
                      r"ptc_input_owner_suppress_notification\(&reason_owner, reason_ns\);", sysmodule) is not None,
            "the backend must probe the notification input owner only for reliable restrictions")
    require(hidden.index("ms < next_detail_poll_ms_") < hidden.index("ms >= next_config_ms_") and
            "next_detail_poll_ms_ = ms + PTC_OVERLAY_HIDDEN_DETAIL_MS;" in hidden and
            "#define PTC_OVERLAY_HIDDEN_DETAIL_MS 250u" in hidden_poll,
            "brief dismissal polling must not accelerate detail cooperation")
    require("UINT64_C(250000000) : UINT64_C(5000000000)" in hidden_poll,
            "hidden Overlay polls every five seconds while reason notifications are off")
    require(loop.index("eventCreate(&shData.comboEvent") < loop.index("threadStart(&backgroundThread)"),
            "combo event must exist before the input thread starts")
    require(loop.index("threadWaitForExit(&backgroundThread)") < loop.index("eventClose(&shData.comboEvent)"),
            "combo event must stay alive until the input thread exits")
    require("standard_backend_expected()" in nro_source,
            "standard NRO must skip IPC when Device Lab has disabled its boot flag")
    require("pmshellTerminateProcess" not in hot_reload and "pmshellTerminateProcess" not in nro_source,
            "standard hot reload must never force-terminate the source sysmodule")
    require("HANDOFF_TIMEOUT_NS UINT64_C(10000000000)" in hot_reload and
            "EXIT_TIMEOUT_NS UINT64_C(10000000000)" in hot_reload and
            "READY_TIMEOUT_NS UINT64_C(30000000000)" in hot_reload,
            "hot reload must retain the 10s handoff, 10s exit and 30s ready deadlines")
    absent_pos = hot_reload.index("controller->absent_samples >= 3U")
    restore_pos = hot_reload.index("ptc_hot_reload_restore_boot", absent_pos)
    launch_pos = hot_reload.index("launch_target(controller)", restore_pos)
    require(absent_pos < restore_pos < launch_pos,
            "hot reload must prove source exit and restore boot2 before launching the target")
    require("NcmStorageId_None" in hot_reload and "RELEASE_PROGRAM_ID" in hot_reload,
            "hot reload must launch the installed SD title through PM using storage None")
    require("controller->launch_attempts < 2U" in hot_reload,
            "hot reload may retry an absent target only once")
    disable_failure = hot_reload[hot_reload.index("void ptc_hot_reload_confirm_ipc_closed"):hot_reload.index("void ptc_hot_reload_tick")]
    require("controller->boot_disabled = exists(BOOT_FLAG_BACKUP_PATH)" in disable_failure,
            "a failed commit after flag rename must still restore the original flag")
    recover_pos = nro_main.index("ptc_hot_reload_recover_startup(&ui.hot_reload);")
    expected_pos = nro_main.index("backend_expected = standard_backend_expected()")
    require(recover_pos < expected_pos,
            "standard NRO must restore an interrupted boot flag before deciding whether IPC is expected")
    recovery = hot_reload[hot_reload.index("void ptc_hot_reload_recover_startup"):hot_reload.index("void ptc_hot_reload_inspect")]
    require("pmshellLaunchProgram" not in recovery and "PTC_HOT_RELOAD_PHASE_WAIT_SOURCE_EXIT" in recovery
            and "verify_artifacts" in recovery and "source_boot_id" in recovery,
            "startup recovery must reuse bounded absence/ready checks and validate the frozen target")
    require("ui.hot_reload.status != PTC_HOT_RELOAD_RUNNING" in nro_main and
            "write_runtime_ready(&sysmodule, ipc_available)" in sysmodule,
            "startup must not connect before recovery and runtime must expose failed IPC registration")
    publish_runtime = sysmodule[sysmodule.index("static void write_runtime_ready("):
                               sysmodule.index("static bool handoff_tick(")]
    require(publish_runtime.index("write_text_atomic") < publish_runtime.index("read_text") <
            publish_runtime.index("strcmp(json, observed) == 0") <
            publish_runtime.index("sysmodule->overlay_input_cleanup_pending = true"),
            "old input lease cleanup needs a successful publication and exact runtime identity readback")
    require("ui->model.view != PTC_UI_PARENT" in nro_source and
            "PTC_UI_OPERATION_HOT_RELOAD" in nro_source,
            "hot reload confirmation must remain reachable only after entering the PIN-protected parent area")
    runtime = (ROOT / "companion/nro/nro_runtime.c").read_text(encoding="utf-8")
    failed_branch = runtime[runtime.index("} else if (ui->hot_reload.phase == PTC_HOT_RELOAD_PHASE_FAILED"):]
    require("ptc_switch_ipc_client_probe" not in failed_branch,
            "failed handover must never wait for an absent service to register")
    require("ptc_companion_transport_set_suspended(&ui->transport, true)" in failed_branch,
            "failed handover must keep both IPC and file submissions suspended")
    require('"/handover/events/%s.jsonl"' in hot_reload and '"runtime_ready"' in hot_reload,
            "controller must retain an append-only transaction trace after journal cleanup")
    read_status_start = pctl_adapter.index("static PtcErrorCode switch_read_status")
    read_status_end = pctl_adapter.index("static PtcErrorCode switch_backup", read_status_start)
    read_status = pctl_adapter[read_status_start:read_status_end]
    require(read_status.count("PTC_PCTL_CMD_IS_RESTRICTED_BY_PLAY_TIMER") == 2,
            "Switch status must try restricted-now on both pctl and pctl:s")
    require("if (!out->restricted_now_available)" in read_status and
            "&settings_session.service" in read_status,
            "pctl:s restricted-now fallback must run only when the pctl query is unavailable")
    require("volatile bool status_refresh_pending;" in nro_source,
            "NRO state must track pending status refresh across sleep and focus transitions")
    require("ui->status_refresh_pending = true;" in nro_source,
            "NRO applet hook must flag status refresh upon resume or returning to focus")
    require("trigger_resume_status_refresh(&ui, &background_poll_elapsed_ms);" in nro_main,
            "NRO main loop must actively trigger status refresh and poll when resuming from sleep")

    print("switch IPC lifecycle contract passed")


if __name__ == "__main__":
    main()
