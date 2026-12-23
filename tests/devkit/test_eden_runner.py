from __future__ import annotations

import hashlib
import json
from pathlib import Path
import sys
import tempfile
import time
import os
from unittest.mock import Mock, call, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools.automation.eden_runner import (
    GateError, ObservationPending, McpClient, SCENARIOS, Suite, decode, healthy_exit, healthy_launch,
    receipt, read, save, seal, validate_observation, verify, profile_settings, set_profile_timezone,
    open_shared_read, read_observation_file,
    quick_add_wait,
    scenario_names,
    validate_native_environment,
    verify_input_evidence,
    verify_capture_readiness,
    verify_input_readiness,
    verify_progress_streams,
    check_runtime_capacity,
    read_observation_stream,
    verify_observation_streams,
)


def rejected(function) -> None:
    try:
        function()
    except (GateError, OSError, ValueError):
        return
    raise AssertionError("unsafe input accepted")


def test_health_gates() -> None:
    assert validate_native_environment('Loaded font from installed firmware') == {
        'schema_version': 1, 'firmware_nca_permission_errors': 0, 'synthesized_required_fonts': []}
    rejected(lambda: validate_native_environment('Open: path=D:/nand/registered/a.NCA, ec_message=permission denied'))
    for font in ('FontStandard', 'FontChineseSimple', 'FontChineseTraditional'):
        rejected(lambda: validate_native_environment(f"SynthesizeSystemArchive: Synthesizing system archive '{font}' (0x814)."))
    good = {"running": True, "pid": 123, "backend": "eden-control",
            "launch": {"phase": "game_ready", "target_reached": True}}
    healthy_launch(good)
    for field, value in [("running", False), ("backend", "windows-desktop"), ("pid", None)]:
        rejected(lambda: healthy_launch({**good, field: value}))
    rejected(lambda: healthy_launch({**good, "launch": {"phase": "exited", "target_reached": False}}))
    reply = {"stopped": True, "pid": 123, "return_code": 0}
    healthy_exit(123, reply, {"query_ok": True, "crashes": [{"pid": 999}]})
    rejected(lambda: healthy_exit(123, reply, {"query_ok": True, "crashes": [{"pid": 123}]}))
    rejected(lambda: healthy_exit(123, reply, {"query_ok": False, "crashes": []}))


def test_ui_and_receipt_identity() -> None:
    good = {"schema_version": 1, "release_id": "eden-test", "instance": "a12", "sequence": 1, "ui": {"view": 0}}
    validate_observation(good, "eden-test")
    rejected(lambda: validate_observation(good, "new-build"))
    rejected(lambda: validate_observation({**good, "ui": {"pin_text": "123"}}, "eden-test"))
    rejected(lambda: decode('{"request_id":"one","request_id":"two"}'))
    rejected(lambda: decode('{"tick":NaN}'))
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "request-1.json"
        save(path, {"request_id": "request-1", "type": "offline_code", "status": "ok"})
        assert receipt(path, "offline_code", set())["status"] == "ok"
        rejected(lambda: receipt(path, "offline_code", {"request-1"}))
        rejected(lambda: receipt(path, "preview_offline_code", set()))


def test_failed_start_never_injects() -> None:
    class FakeClient:
        def __init__(self):
            self.names = []

        def tool(self, name, arguments=None):
            self.names.append(name)
            return {"running": False, "backend": "windows-desktop", "launch": {"target_reached": False}}

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        client = FakeClient()
        suite = Suite(client, root, root, {"manifest": {"release_id": "test"}}, 60)
        rejected(lambda: suite.action(button="A"))
        assert client.names == ["eden_status"]
        suite.deadline = 0
        rejected(lambda: suite.action(button="A"))
        assert client.names == ["eden_status"]


def test_stdio_and_tool_error() -> None:
    # Real pipe transport with deterministic fake server: a valid JSON-RPC
    # response can report a failed launch or tool rejection without pipe errors.
    script = """import sys,json
for line in sys.stdin:
 r=json.loads(line)
 if 'id' not in r: continue
 if r['method']=='initialize': result={}
 else: result={'isError':True,'content':[{'type':'text','text':'explicit rejection'}]}
 print(json.dumps({'jsonrpc':'2.0','id':r['id'],'result':result}),flush=True)
"""
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        client = McpClient([sys.executable, "-u", "-c", script], root / "stderr.log", root)
        try:
            rejected(lambda: client.tool("eden_press_button", {"button": "A"}))
            assert len(list((root / "calls").glob("*.json"))) == 2
        finally:
            client.close()
        with patch.object(McpClient, "request", autospec=True, side_effect=GateError("initialize timed out")) as request:
            rejected(lambda: McpClient([sys.executable, "-u", "-c", script], root / "failed-stderr.log", root))
            assert request.call_count == 1 and request.call_args.kwargs["timeout"] == 60
            failed_client, method, _ = request.call_args.args
            assert method == "initialize" and failed_client.process.poll() == 0 and failed_client.log.closed


def test_snapshot_replace_contention() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {"manifest": {"release_id": "test"}}, 60)
        value = {"schema_version": 1, "release_id": "test", "instance": "abc", "sequence": 1, "ui": {}}
        save(suite.app / "support/automation-ui.json", value)
        with patch("tools.automation.eden_runner.read_observation_file", side_effect=[PermissionError("replace"), (value, time.time_ns())]) as reader:
            assert suite.observe() == value and reader.call_count == 2
        with patch("tools.automation.eden_runner.read_observation_file", side_effect=PermissionError("persistent")), \
             patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 0, 2]):
            rejected(suite.observe)


def test_reader_allows_emulator_delete_and_replace() -> None:
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "snapshot.json"
        save(path, {"sequence": 1})
        replacement = path.with_suffix(".write")
        save(replacement, {"sequence": 2})
        with open_shared_read(path) as previous:
            # The emulator's SD writer removes the old name before renaming
            # its .write file. Sharing DELETE lets that remove succeed; the
            # retired file remains readable until this short handle closes.
            os.remove(path)
            assert json.loads(previous.read()) == {"sequence": 1}
        os.replace(replacement, path)
        value, modified_ns = read_observation_file(path)
        assert value == {"sequence": 2} and modified_ns == path.stat().st_mtime_ns


def test_observation_timestamp_boundaries() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {"manifest": {"release_id": "test"}}, 60)
        ui = {"schema_version": 1, "release_id": "test", "instance": "a", "sequence": 1, "ui": {}}
        hid = {"schema_version": 1, "input_stream_version": 1, "input_sampling_version": 2,
               "instance": "a", "sequence": 1, "input_sequence": 1, "input_active": False, "tick": "1"}
        # A Windows FILETIME for which floating-point seconds can differ by one ULP.
        stamp = 1797244601365315100
        for stream, sample, observe in (("ui", ui, suite.observe), ("input", hid, suite.observe_input)):
            path = suite.app / f"support/automation-{stream}.jsonl"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes((json.dumps(sample) + "\n").encode())
            os.utime(path, ns=(stamp, stamp))
            modified_ns = path.stat().st_mtime_ns
            assert read_observation_stream(path) == (sample, modified_ns)
            with patch("tools.automation.eden_runner.time.time_ns", return_value=modified_ns) as now:
                assert observe() == sample
                now.return_value = modified_ns - 1
                try:
                    observe()
                except GateError as error:
                    assert "future" in str(error) and not isinstance(error, ObservationPending)
                else:
                    raise AssertionError("future observation accepted")
                expired = modified_ns + 4_000_000_000 + (stream == "input")
                now.return_value = expired - 1
                assert observe() == sample
                now.return_value = expired
                try:
                    observe()
                except ObservationPending:
                    pass
                else:
                    raise AssertionError("stale observation accepted")


def test_pairing_export_requires_file_mode() -> None:
    from tools.automation.eden_safeguard_flow import SafeguardFlow

    class Flow(SafeguardFlow, Suite):
        pass

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        flow = Flow(None, root, root, {}, 60, "safeguards")
        save(flow.app / "parent-import.json", {"version": 1})
        with patch.object(flow, "page") as page, patch.object(flow, "action") as action, \
                patch.object(flow, "wait_ui") as wait:
            assert flow.export_pairing()[0] == {"version": 1}
            page.assert_called_once_with(2)
            assert [item.kwargs["button"] for item in action.call_args_list] == ["Down", "Right", "A", "B"]
            assert [(item.kwargs["grant_hub_mode"], item.kwargs.get("selected_index"), item.kwargs["overlay"])
                    for item in wait.call_args_list] == [(0, 0, 0), (1, 1, 0), (1, 5, 0), (1, None, 38), (1, 5, 0)]
            action.reset_mock()
            wait.side_effect = [None, None, GateError("wrong focus")]
            rejected(flow.export_pairing)
            assert [item.kwargs["button"] for item in action.call_args_list] == ["Down", "Right"]


def test_quota_recheck_duration_entry_boundary() -> None:
    from tools.automation.eden_safeguard_flow import SafeguardFlow

    for played, first_played, retry_hold in (
        (31, 32, False),
        (31, 31, None),
        (31, 32, True),
        (31, 1439, None),
        (31, 32.0, None),
        (0, True, None),
    ):
        with tempfile.TemporaryDirectory() as directory:
            flow = Mock()
            flow.app = Path(directory)
            save(flow.app / "rules.json", {"unrestricted_today": True})
            flow.observe.return_value = {"ui": {"played_minutes": played}}
            flow.ids.return_value = set()
            flow.quota_fixture.return_value = flow.app / "consumed-fixture"
            observations = [{}, {}, {"ui": {"confirm_hold_required": True, "played_minutes": first_played}}]
            entry_calls = [call.action(button="B"), call.wait_ui(view=0, overlay=0),
                           call.today_action(2, "disable_today_limit"), call.refresh(unrestricted_today=1),
                           call.observe(), call.action(target="card_0"), call.wait_ui(overlay=20),
                           call.action(button="L"), call.duration(played + 1),
                           call.wait_ui(overlay=3, quota_draft_minutes=played + 1)]
            if retry_hold is not None:
                retry_played = 33 if retry_hold else 32
                observations += [{}, {"ui": {"confirm_hold_required": retry_hold, "played_minutes": retry_played}}]
                entry_calls += [call.action(button="B"), call.wait_ui(overlay=20), call.action(button="L"),
                                call.duration(33), call.wait_ui(overlay=3, quota_draft_minutes=33)]

            if retry_hold is False:
                observations += [{"ui": {"played_minutes": 33}}, {}, {"ui": {"overlay": 0}}, {}]
                flow.wait_ui.side_effect = observations
                flow.wait_receipt.side_effect = [{"status": "ok"}, {"status": "ok"},
                                                 {"status": "ok", "request_id": "quota-write"}]
                SafeguardFlow.quota_recheck(flow)
                assert flow.mock_calls[:len(entry_calls)] == entry_calls
                assert flow.quota_fixture.call_args_list == [call("advance"), call("fail")]
                assert flow.wait_receipt.call_args_list == [call("status", set()), call("status", set()),
                                                           call("set_today_limit", set())]
                flow.checked.assert_called_once()
                assert flow.checked.call_args.args[0] == "quota_recheck"
                assert flow.checked.call_args.kwargs["draft_minutes"] == 33
                assert flow.checked.call_args.kwargs["write_id"] == "quota-write"
            else:
                flow.wait_ui.side_effect = observations
                rejected(lambda: SafeguardFlow.quota_recheck(flow))
                assert flow.mock_calls == entry_calls


def test_pin_cancel_requires_unchanged_storage() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        path = suite.app / "auth.json"
        save(path, {"failed_attempts": 0})
        suite.pin_open = lambda: None
        suite.wait_ui = lambda **_: None
        suite.action = lambda **_: path.write_text('{"failed_attempts":0}', encoding="utf-8")
        rejected(suite.pin_cancel)  # Identical values still do not prove identical bytes.


def test_chinese_profile_preserved() -> None:
    source = "backend\\default=false\nbackend=3\nlanguage_index\\default=false\nlanguage_index=15\nregion_index\\default=false\nregion_index=4\ntime_zone_index\\default=true\ntime_zone_index=0\n"
    assert set_profile_timezone(source, None) == source
    value = profile_settings(set_profile_timezone(source, 34))
    assert value == {"backend": 3, "backend_default": False, "language_index": 15,
                     "language_index_default": False, "region_index": 4, "region_index_default": False,
                     "time_zone_index": 34, "time_zone_index_default": False}
    rejected(lambda: set_profile_timezone(source, -1))
    rejected(lambda: profile_settings(source.replace("language_index=15", "language_index=unknown")))


def test_actual_profile_paths_gate_input() -> None:
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        manifest = {"release_id": "test"}
        class FakeClient:
            def __init__(self):
                self.calls = []
                self.profile = root / "user"

            def tool(self, name, arguments=None, timeout=30):
                self.calls.append(name)
                return {"running": True, "pid": 123, "backend": "eden-control",
                        "effective_profile_root": str(self.profile),
                        "launch": {"target_reached": True, "phase": "game_ready"}}
        client = FakeClient()
        suite = Suite(client, root, root, {"manifest": manifest}, 60)
        log = root / "user/log/eden_log.txt"
        log.parent.mkdir(parents=True)
        suite.wait_ui = lambda **_: {}
        captured = []
        suite.capture = captured.append
        save(suite.app / "build.json", manifest)
        for key in ("ConfigDir", "NANDDir", "SDMCDir"):
            lines = {"ConfigDir": root / "user/config", "NANDDir": root / "user/nand", "SDMCDir": root / "user/sdmc"}
            lines[key] = root / "operator/user"
            log.write_text("\n".join(f"LogSettings: {k}: {v}" for k, v in lines.items()), encoding="utf-8")
            rejected(suite.start)
            assert not captured and set(client.calls) == {"eden_start_game"}
        log.write_text(f"LogSettings: ConfigDir: {root / 'user/config'}\nLogSettings: NANDDir: {root / 'user/nand'}\nLogSettings: SDMCDir: {root / 'user/sdmc'}\n", encoding="utf-8")
        client.profile = root / "operator/user"
        rejected(suite.start)
        assert not captured
        client.profile = root / "user"
        suite.start()
        assert captured == ["startup-123"]


def test_report_roundtrip_and_tamper() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        save(root / "identity.json", {"schema_version": 1})
        summary = {"schema_version": 1, "overall": "partial", "errors": ["fixture failure"],
                   "health": [], "scenarios": {name: {"status": "not_executed"} for name in SCENARIOS}}
        seal(root, summary)
        assert verify(root) == summary == verify(root)
        (root / "identity.json").write_text('{}', encoding="utf-8")
        rejected(lambda: verify(root))


def test_main_suite_and_fail_closed() -> None:
    from tools.automation.eden_main_flow import MAIN_SCENARIOS, MainFlow, verify_main
    assert scenario_names("smoke") == SCENARIOS
    assert scenario_names("main") == SCENARIOS + MAIN_SCENARIOS
    assert len(set(scenario_names("main"))) == len(scenario_names("main"))
    rejected(lambda: scenario_names("unknown"))
    class Fake(MainFlow):
        def __init__(self):
            self.confirmations = 0
        def wait_ui(self, **expected):
            return {}
        def observe(self):
            return {"ui": {"overlay": 3}}
        def confirm(self):
            self.confirmations += 1
        def wait_receipt(self, kind, before):
            return {"status": "error"}
    flow = Fake()
    rejected(lambda: flow.submitted("set_weekly_template", set()))
    assert flow.confirmations == 3  # Bounded dialog handling, no business-action retry.
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for name in MAIN_SCENARIOS:
            save(root / f"assertions/{name}.json", {"passed": True, "checks": ["fixture"]})
        # A collection of positive flags without underlying business material
        # cannot qualify as a completed journey.
        rejected(lambda: verify_main(root))
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        save(root / "evidence-manifest.json", {"schema_version": 1, "files": [{"path": "../outside"}]})
        rejected(lambda: verify(root))


def test_support_seed_enters_parent_after_setup() -> None:
    from tools.automation.eden_support_flow import SupportFlow

    class SeedFlow(SupportFlow):
        def __init__(self, root: Path, view: int):
            self.app = root / "app"
            self.output = root / "output"
            self.view = view
            self.overlay = 0
            self.authenticated = False
            self.actions = []
            self.redeemed = False
            (self.app / "backups").mkdir(parents=True)
            (self.app / "activity").mkdir()
            save(self.app / "backups/install_pctl_snapshot.json", {"version": 1})
            save(self.app / "rules.json", {"week": []})
            (self.app / "activity/history.jsonl").write_text("grant\n", encoding="utf-8")

        def wait_ui(self, **expected):
            assert "view" not in expected or self.view == expected["view"]
            assert "overlay" not in expected or self.overlay == expected["overlay"]

        def observe(self):
            return {"ui": {"view": self.view}}

        def pin_open(self):
            assert self.view == 0
            self.overlay = 22

        def enter_pin(self, digits):
            assert self.overlay == 22 and digits == "110"
            self.authenticated = True
            self.view, self.overlay = 1, 0

        def refresh(self):
            assert self.view == 1
            return {"status": "ok"}

        def action(self, button):
            assert button == "B" and (self.view == 1 or self.overlay == 13)
            self.actions.append(button)
            self.view, self.overlay = 0, 0

        def code_success(self):
            assert self.view == 0 and self.overlay == 0
            self.redeemed = True
            self.overlay = 13

    for view in (0, 1):
        with tempfile.TemporaryDirectory() as directory:
            flow = SeedFlow(Path(directory), view)
            flow.support_seed()
            assert flow.authenticated is (view == 0)
            assert flow.redeemed and flow.actions == ["B", "B"]
            assert read(flow.output / "assertions/support_seed.json")["passed"] is True
    for timeout in (90, 12):
        with tempfile.TemporaryDirectory() as directory:
            flow = SeedFlow(Path(directory), 1)
            flow.deadline = timeout
            expired = flow.app / "logs/2025-01-01"
            expired.mkdir(parents=True)
            save(flow.output / "fixtures/retention-seed.json", {
                "kept_log_dirs": [], "kept_recent_date_dirs": [], "expired_log_dirs": [expired.name],
                "kept_log_sha256": hashlib.sha256(b"").hexdigest(),
            })
            elapsed = 0.0

            def advance(seconds: float) -> None:
                nonlocal elapsed
                elapsed += seconds
                if elapsed >= 60:
                    expired.rmdir()

            with patch("tools.automation.eden_support_flow.time") as clock:
                clock.monotonic.side_effect = lambda: elapsed
                clock.sleep.side_effect = advance
                if timeout < 60:
                    rejected(flow.support_seed)
                    assert elapsed == timeout and not flow.actions and not flow.redeemed
                else:
                    flow.support_seed()
                    assert elapsed == 60 and flow.redeemed
                    assert read(flow.output / "support-before/retention-after.json")["remaining_expired_logs"] == []
    with tempfile.TemporaryDirectory() as directory:
        flow = SeedFlow(Path(directory), 1)
        flow.deadline = 90
        flow.client = type("DeadClient", (), {"tool": lambda self, name: {"running": False}})()
        expired = flow.app / "logs/2025-01-01"
        expired.mkdir(parents=True)
        save(flow.output / "fixtures/retention-seed.json", {
            "kept_log_dirs": [], "kept_recent_date_dirs": [], "expired_log_dirs": [expired.name],
            "kept_log_sha256": hashlib.sha256(b"").hexdigest(),
        })
        elapsed = 0.0
        with patch("tools.automation.eden_support_flow.time") as clock:
            clock.monotonic.side_effect = lambda: elapsed
            clock.sleep.side_effect = lambda seconds: None
            rejected(flow.support_seed)
            assert elapsed == 0 and not flow.actions and not flow.redeemed
    with tempfile.TemporaryDirectory() as directory:
        flow = SeedFlow(Path(directory), 1)
        flow.deadline = 90
        flow.observe = lambda: (_ for _ in ()).throw(ObservationPending("stale"))
        expired = flow.app / "logs/2025-01-01"
        expired.mkdir(parents=True)
        save(flow.output / "fixtures/retention-seed.json", {
            "kept_log_dirs": [], "kept_recent_date_dirs": [], "expired_log_dirs": [expired.name],
            "kept_log_sha256": hashlib.sha256(b"").hexdigest(),
        })
        elapsed = 0.0

        def advance_stalled(seconds: float) -> None:
            nonlocal elapsed
            elapsed += seconds

        with patch("tools.automation.eden_support_flow.time") as clock:
            clock.monotonic.side_effect = lambda: elapsed
            clock.sleep.side_effect = advance_stalled
            rejected(flow.support_seed)
            assert elapsed == 10 and not flow.actions and not flow.redeemed
    with tempfile.TemporaryDirectory() as directory:
        flow = SeedFlow(Path(directory), 2)
        try:
            flow.support_seed()
        except AssertionError:
            pass
        else:
            raise AssertionError("unknown setup view accepted")
        assert not flow.actions and not flow.redeemed


def test_support_suite_evidence_gates() -> None:
    from copy import deepcopy
    from tools.automation.eden_support_flow import (
        SUPPORT_SCENARIOS, verify_diagnostic, verify_restored_status, verify_support,
    )
    assert scenario_names("support") == SUPPORT_SCENARIOS
    assert len(set(SUPPORT_SCENARIOS)) == 7 and "support_temp_unlock" in SUPPORT_SCENARIOS and "pin_wrong" not in SUPPORT_SCENARIOS
    diagnostic = {"version": 1, "redaction": "credentials-auth-codes-and-nonces-omitted",
                  "runtime_snapshot": {"status_loaded": True, "disable_flag_present": True, "status_age_seconds": 0}}
    verify_diagnostic(diagnostic, True)
    rejected(lambda: verify_diagnostic(diagnostic, False))
    diagnostic["config.json"] = {"nested": [{"grant_secret": "private"}]}
    rejected(lambda: verify_diagnostic(diagnostic, True))
    baseline = {"state": {"limited_today": 1, "blocked_today": 0, "unrestricted_today": 0,
                          "play_timer_enabled": 1, "remaining_minutes": 90, "played_minutes": 30}}
    restored = {"status": "ok", "setup": {"phase": "restored", "disable_flag_present": True, "recovery_active": False},
                "state": {**baseline["state"], "remaining_available": True, "played_minutes_available": True}}
    verify_restored_status(restored, baseline)
    changed = deepcopy(restored)
    changed["state"]["remaining_minutes"] = 120
    rejected(lambda: verify_restored_status(changed, baseline))
    changed = deepcopy(restored)
    changed["setup"]["recovery_active"] = True
    rejected(lambda: verify_restored_status(changed, baseline))
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for name in SUPPORT_SCENARIOS[1:]:
            save(root / f"assertions/{name}.json", {"passed": True, "checks": ["fixture"]})
        rejected(lambda: verify_support(root))  # Positive flags cannot replace underlying files/receipts.
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        baseline_doc = {"status": "ok", "setup": {"phase": "restored", "disable_flag_present": True, "recovery_active": False},
                        "state": {**baseline["state"], "remaining_available": True, "played_minutes_available": True}}
        save(root / "support-before/status.json", baseline)
        save(root / "support-before/install_pctl_snapshot.json", {"version": 1})
        save(root / "app-final/backups/install_pctl_snapshot.json", {"version": 1})
        save(root / "app-final/setup.json", {"phase": "restored"})
        (root / "app-final/flags").mkdir(parents=True)
        (root / "app-final/flags/disable.flag").write_text("install_snapshot_restored\n", encoding="utf-8")
        (root / "app-final/ledger").mkdir(parents=True)
        (root / "app-final/ledger/used_nonces.jsonl").write_bytes(b"nonce\n")
        save(root / "assertions/grant.json", {"ledger_sha256": hashlib.sha256(b"nonce\n").hexdigest()})
        save(root / "support-before/rules-after-grant.json",
             {"week": [], "today_override_present": False, "today_override_day_index": 0, "today_override_minutes": 0})
        save(root / "app-final/rules.json",
             {"week": [], "today_override_present": False, "today_override_day_index": 0, "today_override_minutes": 0})
        (root / "support-before").mkdir(exist_ok=True)
        (root / "support-before/activity.jsonl").write_text("", encoding="utf-8")
        (root / "app-final/activity").mkdir(parents=True)
        (root / "app-final/activity/history.jsonl").write_text('{"action":"offline_grant"}\n', encoding="utf-8")
        for name in ("restored", "reopened"):
            save(root / f"support-status/{name}.json", baseline_doc)
        for name, disabled in (("active", False), ("disabled", True)):
            save(root / f"diagnostics/{name}.json",
                 {"version": 1, "redaction": "credentials-auth-codes-and-nonces-omitted",
                  "runtime_snapshot": {"status_loaded": True, "disable_flag_present": disabled, "status_age_seconds": 0}})
        save(root / "receipts/r1.json", {"request_id": "r1", "type": "offline_code", "status": "ok"})
        save(root / "receipts/r2.json", {"request_id": "r2", "type": "restore_install_snapshot", "status": "ok"})
        save(root / "receipts/r3.json", {"request_id": "r3", "type": "status", "status": "ok",
                                         "state": {"temporary_unlocked_available": True, "temporary_unlocked": True}})
        save(root / "receipts/r4.json", {"request_id": "r4", "type": "status", "status": "ok",
                                         "state": {"temporary_unlocked_available": True, "temporary_unlocked": False}})
        save(root / "checkpoints/support_diagnostics.json", {"ui": {"diagnostic_status": 2}})
        save(root / "checkpoints/support_disable.json", {"ui": {"disable_flag_present": True}})
        for name in SUPPORT_SCENARIOS[1:]:
            if name not in ("support_diagnostics", "support_temp_unlock"):
                save(root / f"assertions/{name}.json", {"passed": True, "checks": ["fixture"]})
        save(root / "assertions/support_diagnostics.json",
             {"passed": True, "checks": ["fixture"], "version_update_hub": True})
        save(root / "assertions/support_temp_unlock.json",
             {"passed": True, "checks": ["fixture"], "unlocked_status_id": "r3", "restored_status_id": "r4"})
        for cp_name, ui in (
            ("version-update-online", {"overlay": 46, "update_hub_tab": 0}),
            ("version-update-info", {"overlay": 46, "update_hub_tab": 1, "software_info_qr_tab": 0}),
            ("software-info-repo-gitee", {"overlay": 46, "update_hub_tab": 1,
                                          "software_info_qr_tab": 1, "software_info_repo_source": 1}),
            ("software-info-repo-github", {"overlay": 46, "update_hub_tab": 1,
                                           "software_info_qr_tab": 1, "software_info_repo_source": 0}),
            ("temp-unlock-today", {"view": 1, "parent_page": 0, "overlay": 0,
                                   "temporary_unlocked": True, "parent_footer_status_visible": True}),
            ("temp-unlock-support", {"view": 1, "parent_page": 4, "overlay": 0,
                                     "temporary_unlocked": True, "parent_footer_status_visible": True}),
            ("temp-unlock-child", {"view": 0, "overlay": 0, "temporary_unlocked": True}),
            ("temp-unlock-restored", {"view": 1, "parent_page": 0, "overlay": 0,
                                      "temporary_unlocked": False, "parent_footer_status_visible": False}),
        ):
            save(root / f"checkpoints/{cp_name}.json", {"ui": ui})
        verify_support(root)
        (root / "checkpoints/version-update-online.json").write_text(
            json.dumps({"ui": {"overlay": 14, "update_hub_tab": 0}}), encoding="utf-8")
        rejected(lambda: verify_support(root))
        (root / "checkpoints/version-update-online.json").write_text(
            json.dumps({"ui": {"overlay": 46, "update_hub_tab": 0}}), encoding="utf-8")
        # Also verify the unified single-page Version & Update + Project Repo QR modal assertions.
        (root / "assertions/support_diagnostics.json").write_text(
            json.dumps({"passed": True, "checks": ["fixture"], "version_update_unified": True}), encoding="utf-8")
        for cp_name, ui in (
            ("version-update-online", {"overlay": 46, "update_repo_qr_open": False}),
            ("software-info-repo-gitee", {"overlay": 46, "update_repo_qr_open": True, "software_info_repo_source": 1}),
            ("software-info-repo-github", {"overlay": 46, "update_repo_qr_open": True, "software_info_repo_source": 0}),
            ("version-update-return-online", {"overlay": 46, "update_repo_qr_open": False}),
        ):
            (root / f"checkpoints/{cp_name}.json").write_text(json.dumps({"ui": ui}), encoding="utf-8")
        verify_support(root)
        (root / "checkpoints/software-info-repo-github.json").write_text(
            json.dumps({"ui": {"overlay": 46, "update_repo_qr_open": False, "software_info_repo_source": 0}}),
            encoding="utf-8")
        rejected(lambda: verify_support(root))
        (root / "checkpoints/software-info-repo-github.json").write_text(
            json.dumps({"ui": {"overlay": 46, "update_repo_qr_open": True, "software_info_repo_source": 0}}),
            encoding="utf-8")
        (root / "checkpoints/temp-unlock-support.json").write_text(
            json.dumps({"ui": {"view": 1, "parent_page": 4, "overlay": 0,
                               "temporary_unlocked": False, "parent_footer_status_visible": False}}),
            encoding="utf-8")
        rejected(lambda: verify_support(root))
        (root / "checkpoints/temp-unlock-support.json").write_text(
            json.dumps({"ui": {"view": 1, "parent_page": 4, "overlay": 0,
                               "temporary_unlocked": True, "parent_footer_status_visible": True}}),
            encoding="utf-8")
        receiver = {
            "version": 1,
            "release_id": "eden-test",
            "hidden_timing": {
                "ready_channel": "sd",
                "ready_ipc_ok_count": "4",
                "ready_sd_fallback_count": "2",
                "ready_fallback_streak": "1",
                "ready_fallback_max_ms": "1700",
            },
        }
        save(root / "fixtures/reason-brief-receiver.json", receiver)
        save(root / "app-final/support/reason-brief-receiver.json", receiver)
        for name, disabled in (("active", False), ("disabled", True)):
            save_path = root / f"diagnostics/{name}.json"
            doc = read(save_path)
            doc["support/reason-brief-receiver.json"] = receiver
            save_path.write_text(json.dumps(doc), encoding="utf-8")
        kept_logs = sorted([*(f"0000-keep-{i:03d}" for i in range(268)), "2026-11-28", "2026-11-29"])
        seed = {
            "kept_log_dirs": kept_logs,
            "kept_recent_date_dirs": ["2026-11-28", "2026-11-29"],
            "expired_log_dirs": [f"2025-01-{i:02d}" for i in range(1, 30)],
            "kept_log_sha256": hashlib.sha256("\n".join(kept_logs).encode("utf-8")).hexdigest(),
        }
        save(root / "fixtures/retention-seed.json", seed)
        retention_ok = {
            "kept_log_count": 270,
            "kept_log_sha256": seed["kept_log_sha256"],
            "kept_recent_events_ok": True,
            "remaining_expired_logs": [],
            "cleanup_failed_events": 0,
        }
        save(root / "support-before/retention-after.json", retention_ok)
        save(root / "support-status/retention-final.json", retention_ok)
        verify_support(root)
        # Missing or tampered overlay telemetry export must fail offline verification.
        active_diag = read(root / "diagnostics/active.json")
        (root / "diagnostics/active.json").write_text(
            json.dumps({k: v for k, v in active_diag.items() if k != "support/reason-brief-receiver.json"}),
            encoding="utf-8")
        rejected(lambda: verify_support(root))
        tampered_receiver = deepcopy(receiver)
        tampered_receiver["hidden_timing"]["ready_sd_fallback_count"] = "99"
        (root / "diagnostics/active.json").write_text(
            json.dumps({**active_diag, "support/reason-brief-receiver.json": tampered_receiver}),
            encoding="utf-8")
        rejected(lambda: verify_support(root))
        tampered_receiver["hidden_timing"]["grant_secret"] = "leak"
        rejected(lambda: verify_diagnostic(
            {**active_diag, "support/reason-brief-receiver.json": tampered_receiver}, False))
        (root / "diagnostics/active.json").write_text(json.dumps(active_diag), encoding="utf-8")
        # Any leftover expired log dir, dropped unexpired log dir, missing recent events, or cleanup_failed must fail.
        for bad_retention in (
            {**retention_ok, "remaining_expired_logs": ["2025-01-01"]},
            {**retention_ok, "kept_log_count": 269},
            {**retention_ok, "kept_recent_events_ok": False},
            {**retention_ok, "cleanup_failed_events": 1},
        ):
            (root / "support-before/retention-after.json").write_text(json.dumps(bad_retention), encoding="utf-8")
            rejected(lambda: verify_support(root))
        (root / "support-before/retention-after.json").write_text(json.dumps(retention_ok), encoding="utf-8")
        verify_support(root)


def test_support_event_closes_through_visible_control() -> None:
    from tools.automation.eden_support_flow import SupportFlow

    class Flow(SupportFlow):
        def __init__(self, missing_close: bool) -> None:
            self.controls: list[str] = []
            self.missing_close = missing_close

        def export_diagnostic(self, name: str, disabled: bool) -> dict:
            assert name == "active" and disabled is False
            return {"request_id": "status", "recent_events": [{}, {}, {}]}

        def action(self, button: str | None = None, target: str | None = None) -> None:
            control = button or target
            assert control is not None
            self.controls.append(control)
            if self.missing_close and control == "overlay_complete":
                raise GateError("close control unavailable")

        def wait_ui(self, **expected: object) -> None:
            if expected.get("overlay") == 17:
                assert expected["overlay_selection"] == 2

        def capture(self, name: str) -> None:
            pass

        def checked(self, name: str, checks: list[str], **values: object) -> None:
            assert name == "support_diagnostics" and values["navigation_status_id"] == "status"

    flow = Flow(False)
    flow.support_diagnostics()
    assert flow.controls == ["Down", "A", "overlay_complete", "Down", "Down", "Down", "A", "B",
                             "card_5", "Minus", "R", "B", "B"]
    flow = Flow(True)
    rejected(flow.support_diagnostics)
    assert flow.controls == ["Down", "A", "overlay_complete"]


def test_post_screenshot_neutral_progress() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        cached = {"instance": "a", "sequence": 10, "input_sequence": 20, "input_active": False, "ui": {"waiting": False}}
        first = {**cached, "sequence": 11, "input_sequence": 21}
        second = {**cached, "sequence": 12, "input_sequence": 22}
        with patch.object(suite, "observe", side_effect=[cached, cached, first, first, second]), \
                patch("tools.automation.eden_runner.time.sleep"):
            suite.wait_capture_resume("test")
        save(root / "checkpoints/test.json", {"screenshot_call": 1})
        verify_capture_readiness(root)
        # A screenshot followed only by cached/identical neutral data is not readiness.
        path = root / "capture-readiness/test-2.json"
        path.write_text(json.dumps(first), encoding="utf-8")
        rejected(lambda: verify_capture_readiness(root))
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        with patch.object(suite, "observe", side_effect=[cached, {**first, "instance": "b"}]), \
                patch("tools.automation.eden_runner.time.sleep"):
            rejected(lambda: suite.wait_capture_resume("wrong-instance"))


def test_observation_stream_partial_tail() -> None:
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "observations.jsonl"
        path.write_bytes(b'{"sequence":1}\n{"sequence":2')
        assert read_observation_stream(path)[0] == {"sequence": 1}
        with path.open("ab") as stream:
            stream.write(b'}\n')
        assert read_observation_stream(path)[0] == {"sequence": 2}
        # Read a bounded tail even when the first byte of that tail is inside
        # an old record, and reject a corrupt completed last record.
        path.write_bytes(b'x' * 100000 + b'\n{"sequence":3}\n')
        assert read_observation_stream(path)[0] == {"sequence": 3}
        with path.open("ab") as stream:
            stream.write(b'not-json\n')
        rejected(lambda: read_observation_stream(path))
        path.write_bytes(b'{"sequence":4')
        rejected(lambda: read_observation_stream(path))
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        value = {"instance": "a", "sequence": 1, "ui": {"view": 0}}
        save(root / "input-samples/001-sample.json", value)
        path = root / "app-final/support/automation-ui.jsonl"
        path.parent.mkdir(parents=True)
        path.write_text(json.dumps(value) + '\n{"unfinished":', encoding="utf-8")
        verify_observation_streams(root)
        path.write_text(json.dumps({**value, "ui": {"view": 1}}) + '\n', encoding="utf-8")
        rejected(lambda: verify_observation_streams(root))
        path.write_text(json.dumps({**value, "sequence": 2}) + '\n', encoding="utf-8")
        rejected(lambda: verify_observation_streams(root))
        path.write_text(json.dumps(value) + '\n', encoding="utf-8")
        save(root / "input-readiness/001-0.json", {**value, "sequence": 2})
        rejected(lambda: verify_observation_streams(root))  # Readiness also requires original raw records.


def test_state_observation_requires_original_stream() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        value = {"schema_version": 1, "presentation_version": 1, "release_id": "eden-test",
                 "instance": "a", "sequence": 2, "input_sampling_version": 2,
                 "input_sequence": 3, "input_active": False, "ui": {"view": 1, "overlay": 3}}
        save(root / "state-observations/quota-reconfirmed-status.json", value)
        # A state read is not a screenshot, but it still needs the original UI stream.
        verify_capture_readiness(root)
        rejected(lambda: verify_observation_streams(root))
        path = root / "app-final/support/automation-ui.jsonl"
        path.parent.mkdir(parents=True)
        path.write_text(json.dumps(value) + '\n', encoding="utf-8")
        verify_observation_streams(root)
        verify_observation_streams(root)
        altered = {**value, "sequence": 3}
        (root / "state-observations/quota-reconfirmed-status.json").write_text(
            json.dumps(altered), encoding="utf-8")
        rejected(lambda: verify_observation_streams(root))
        path.write_text(json.dumps(altered) + '\n', encoding="utf-8")
        malformed = {**altered, "input_stream_version": 1}
        (root / "state-observations/quota-reconfirmed-status.json").write_text(
            json.dumps(malformed), encoding="utf-8")
        rejected(lambda: verify_observation_streams(root))


def test_pin_landing_waits_for_actual_modal() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "safeguards")
        child = {"instance": "a", "sequence": 1, "ui": {"view": 0, "overlay": 0,
                 "waiting": False, "overlay_animating": False}}
        locked = {**child, "sequence": 2, "ui": {**child["ui"], "overlay": 13}}
        with patch.object(suite, "observe", side_effect=[child, locked]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_ui(view=0, waiting=False, allowed_overlays=(13, 22)) == locked
        entered = {**locked, "sequence": 3, "ui": {**locked["ui"], "overlay": 22}}
        with patch.object(suite, "observe", return_value=entered):
            assert suite.wait_ui(view=0, waiting=False, allowed_overlays=(13, 22)) == entered
        for invalid in ((), (True,), (13, 13), ("22",)):
            rejected(lambda: suite.wait_ui(allowed_overlays=invalid))


def test_preview_cancel_does_not_exit_child() -> None:
    from tools.automation.eden_main_flow import MainFlow
    class Fake(MainFlow):
        def action(self, **kwargs):
            self.buttons.append(kwargs["button"])
        def wait_ui(self, **expected):
            self.expected = expected
        def ids(self):
            return set()
        def type_code(self, code):
            return set()
        def wait_receipt(self, kind, before):
            return {"status": "ok"}
        def checked(self, *args, **kwargs):
            self.passed = True
    with tempfile.TemporaryDirectory() as directory:
        fake = Fake()
        fake.app = Path(directory)
        (fake.app / "results").mkdir()
        (fake.app / "ledger").mkdir()
        (fake.app / "rules.json").write_text('{}', encoding="utf-8")
        (fake.app / "ledger/used_nonces.jsonl").write_text('', encoding="utf-8")
        fake.code_day = 2488
        fake.buttons = []
        fake.code_cancel_journey()
        assert fake.passed and fake.buttons == ["B", "B"]
        assert fake.expected == {"view": 0, "overlay": 0}


def test_stale_observation_waits_without_input() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        fresh = {"ui": {"overlay": 0, "overlay_animating": False}}
        with patch.object(suite, "observe", side_effect=[ObservationPending("stale"), fresh]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_ui(overlay=0) == fresh
        with patch.object(suite, "observe", side_effect=GateError("wrong identity")):
            rejected(lambda: suite.wait_ui(overlay=0))


def test_sampled_input_releases_once_on_failure() -> None:
    class Client:
        def __init__(self):
            self.calls = []
        def tool(self, name, arguments=None):
            self.calls.append((name, arguments))
            return {"running": True, "backend": "eden-control", "pid": 1,
                    "launch": {"target_reached": True, "phase": "game_ready"}}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for fails in (False, True):
            client = Client()
            suite = Suite(client, root, root, {}, 60)
            neutral = {"instance": "a", "input_sequence": 1, "input_active": False}
            sampled = {"instance": "a", "input_sequence": 2, "input_active": True}
            sequence = [GateError("not sampled") if fails else sampled, neutral]
            with patch.object(suite, "wait_action_ready", return_value=neutral), \
                    patch.object(suite, "wait_input", side_effect=sequence), \
                    patch("tools.automation.eden_runner.time.sleep"):
                if fails:
                    rejected(lambda: suite.action(button="A"))
                else:
                    suite.action(button="A")
            assert [args["action"] for name, args in client.calls if name == "eden_press_button"] == ["down", "up"]
        client = Client()
        suite = Suite(client, root, root, {}, 60)
        with patch.object(suite, "wait_action_ready", side_effect=GateError("no presented progress")):
            rejected(lambda: suite.action(button="A"))
        assert not any(name == "eden_press_button" for name, _ in client.calls)
        suite = Suite(None, root, root, {}, 60)
        with patch.object(suite, "observe_input", return_value={"input_sampling_version": True, "input_sequence": 1, "input_active": False}):
            rejected(lambda: suite.wait_input(False))
        with patch.object(suite, "observe_input", return_value={"instance": "b", "input_sampling_version": 2, "input_sequence": 2, "input_active": True}):
            rejected(lambda: suite.wait_input(True, after=neutral))


def test_quota_hold_requires_guest_completion() -> None:
    start = {"instance": "a", "input_sequence": 10, "input_active": False,
             "ui": {"overlay": 3, "waiting": False, "quota_refresh_failed": False,
                    "confirm_hold_progress": 0}}
    sampled = {"instance": "a", "input_sequence": 11, "input_active": True}

    def frame(sequence=11, active=True, instance="a", **changes):
        return {**start, "instance": instance, "input_sequence": sequence,
                "input_active": active, "ui": {**start["ui"], **changes}}

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "safeguards")
        # A long host hold, cached frame, neutral frame, and partial progress
        # cannot substitute for the guest completing its confirmation.
        for frames in ([frame(sequence=10, waiting=True)], [frame(active=False, waiting=True)],
                       [frame()], [frame(confirm_hold_progress=40)]):
            with patch.object(suite, "observe", side_effect=frames), \
                    patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 6.01]), \
                    patch("tools.automation.eden_runner.time.sleep"):
                rejected(lambda: suite.wait_quota_hold(start, sampled, 6))
        for ending in (frame(waiting=True), frame(overlay=0), frame(quota_refresh_failed=True),
                       frame(confirm_hold_progress=0)):
            with patch.object(suite, "observe", side_effect=[frame(confirm_hold_progress=45), ending]), \
                    patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 1]), \
                    patch("tools.automation.eden_runner.time.sleep"):
                suite.wait_quota_hold(start, sampled, 6)
        with patch.object(suite, "observe", return_value=frame(instance="b", waiting=True)), \
                patch("tools.automation.eden_runner.time.monotonic", return_value=0):
            rejected(lambda: suite.wait_quota_hold(start, sampled, 6))
        # The whole-suite deadline can end this wait before six seconds.
        suite.deadline = 2
        with patch.object(suite, "observe", return_value=frame(confirm_hold_progress=80)), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 2.01]), \
                patch("tools.automation.eden_runner.time.sleep"):
            rejected(lambda: suite.wait_quota_hold(start, sampled, 6))


def test_quota_hold_failure_releases_once_without_replay() -> None:
    class Client:
        def __init__(self):
            self.calls = []
        def tool(self, name, arguments=None):
            self.calls.append((name, arguments))
            return {"running": True, "backend": "eden-control", "pid": 1,
                    "launch": {"target_reached": True, "phase": "game_ready"}}

    neutral = {"instance": "a", "input_sequence": 10, "input_active": False,
               "ui": {"overlay": 3, "overlay_selection": 1, "confirm_hold_required": True,
                      "confirm_hold_progress": 0}}
    sampled = {**neutral, "input_sequence": 11, "input_active": True}
    released = {**neutral, "input_sequence": 12}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for error in (None, GateError("quota hold timeout"), GateError("guest instance changed")):
            client = Client()
            suite = Suite(client, root, root, {}, 60, "safeguards")
            with patch.object(suite, "wait_action_ready", return_value=neutral), \
                    patch.object(suite, "wait_input", side_effect=[sampled, released]) as inputs, \
                    patch.object(suite, "wait_quota_hold", side_effect=error) as held, \
                    patch("tools.automation.eden_runner.time.sleep"):
                if error:
                    rejected(lambda: suite.action(button="A", observe_quota_hold=True))
                    assert inputs.call_count == 1
                else:
                    suite.action(button="A", observe_quota_hold=True)
                    assert inputs.call_count == 2
                assert held.call_count == 1
            assert [args["action"] for name, args in client.calls if name == "eden_press_button"] == ["down", "up"]
        for suite_name, button, changes in (("main", "A", {}), ("safeguards", "B", {}),
                                           ("safeguards", "A", {"overlay": 0}),
                                           ("safeguards", "A", {"overlay_selection": 0}),
                                           ("safeguards", "A", {"confirm_hold_required": False}),
                                           ("safeguards", "A", {"confirm_hold_progress": 20})):
            client = Client()
            suite = Suite(client, root, root, {}, 60, suite_name)
            ready = {**neutral, "ui": {**neutral["ui"], **changes}}
            with patch.object(suite, "wait_action_ready", return_value=ready):
                rejected(lambda: suite.action(button=button, observe_quota_hold=True))
            assert not any(name == "eden_press_button" for name, _ in client.calls)


def test_input_requires_presented_progress() -> None:
    from copy import deepcopy
    first = {"instance": "a", "presentation_version": 1, "input_sampling_version": 2,
             "sequence": 10, "input_sequence": 20, "input_active": False,
             "ui": {"waiting": False, "overlay_animating": False}}
    second = {**first, "sequence": 11, "input_sequence": 21}
    third = {**first, "sequence": 12, "input_sequence": 22}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        fourth = {**third, "sequence": 13, "input_sequence": 23}
        with patch.object(suite, "wait_input", return_value={"instance": "a", "input_sequence": 21}), \
                patch.object(suite, "observe", side_effect=[first, first, second, third, fourth]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_action_ready() == fourth
        assert json.loads((root / "input-readiness/001-0.json").read_text())["input_sequence"] == 21
        verify_input_readiness(root, 1)
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        with patch.object(suite, "wait_input", return_value=first), \
                patch.object(suite, "observe", side_effect=[first, first, second, second, third]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_action_ready() == third
        verify_input_readiness(root, 1)
        verify_input_readiness(root, 1)
        path = root / "input-readiness/001-2.json"
        for bad in (first, {**third, "instance": "b"}, {**third, "presentation_version": True},
                    {**third, "ui": {"waiting": True, "overlay_animating": False}}):
            path.write_text(json.dumps(bad), encoding="utf-8")
            rejected(lambda: verify_input_readiness(root, 1))
        path.unlink()
        rejected(lambda: verify_input_readiness(root, 1))
    for bad in ({**first, "presentation_version": 0}, {**first, "instance": "b"}):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            suite = Suite(None, root, root, {}, 60)
            with patch.object(suite, "wait_input", return_value=first), \
                    patch.object(suite, "observe", return_value=bad):
                rejected(lambda: suite.wait_action_ready())
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        pending = {**third, "ui": {"waiting": True, "overlay_animating": False}}
        after = [{**first, "sequence": i, "input_sequence": i + 10} for i in (13, 14, 15)]
        with patch.object(suite, "wait_input", return_value=first), \
                patch.object(suite, "observe", side_effect=[first, second, pending, *after]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_action_ready() == after[-1]
        assert json.loads((root / "input-readiness/001-0.json").read_text())["sequence"] == 13
        verify_input_readiness(root, 1)
    # Cached snapshots and a still-rendering dialog never become readiness,
    # even when the model says input is currently neutral.
    for value in (first, {**third, "ui": {"waiting": False, "overlay_animating": True}}):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            suite = Suite(None, root, root, {}, 60)
            ticks = iter(index / 4 for index in range(100))
            with patch.object(suite, "wait_input", return_value=first), \
                    patch.object(suite, "observe", return_value=deepcopy(value)), \
                    patch("tools.automation.eden_runner.time.monotonic", side_effect=lambda: next(ticks)), \
                    patch("tools.automation.eden_runner.time.sleep"):
                rejected(lambda: suite.wait_action_ready())
            assert not (root / "input-readiness").exists()


def test_quick_add_cancel_readiness() -> None:
    pending = {"waiting": True, "quick_add_refresh_pending": True, "view": 1, "parent_page": 0,
               "overlay": 0, "selected_index": 1, "today_quick_add_option": 1, "overlay_animating": False}
    assert quick_add_wait(pending)
    for key, value in (("waiting", False), ("quick_add_refresh_pending", False), ("view", 0), ("parent_page", 3),
                       ("overlay", 3), ("selected_index", 0), ("today_quick_add_option", 0),
                       ("today_quick_add_option", True)):
        assert not quick_add_wait({**pending, key: value}), key
        assert not quick_add_wait({k: v for k, v in pending.items() if k != key}), key

    cases = [
        ("refresh", "B", None, True, {}, True),
        ("refresh", "R", None, True, {}, True),
        ("refresh", "A", None, True, {}, False),
        ("refresh", "B", "quick_add_1", True, {}, False),
        ("refresh", None, "tab_1", True, {}, False),
        ("input", "B", None, True, {}, False),
        ("refresh", "B", None, False, {}, False),
        ("refresh", "R", None, True, {"today_quick_add_option": 2}, False),
        ("refresh", "B", None, True, {"overlay_animating": True}, False),
        ("refresh", "B", None, True, {"waiting": False}, False),
    ]
    for suite_name, button, target, cancel, changes, allowed in cases:
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            client = Mock()
            with patch("tools.automation.eden_runner.time.monotonic", side_effect=iter(range(0, 80, 5))), \
                    patch("tools.automation.eden_runner.time.sleep"):
                tool = client.tool
                tool.return_value = {"running": True, "backend": "eden-control", "pid": 1,
                                     "launch": {"target_reached": True, "phase": "game_ready"}}
                suite = Suite(client, root, root, {}, 60, suite_name)
                frame = {"instance": "a", "presentation_version": 1, "input_sampling_version": 2,
                         "input_active": False, "ui": {**pending, **changes}}
                frames = [{**frame, "sequence": i, "input_sequence": i} for i in (2, 3, 4)]
                ready = {**frame, "input_sequence": 1}
                sampled = {**frame, "input_sequence": 5, "input_active": True}
                with patch.object(suite, "observe", side_effect=frames), \
                        patch.object(suite, "wait_input", side_effect=[ready, sampled, ready]) as wait_input:
                    if allowed:
                        suite.action(button, target, cancel_quick_add=cancel)
                        assert [call.args[0] for call in wait_input.call_args_list] == [False, True, False]
                    else:
                        rejected(lambda: suite.action(button, target, cancel_quick_add=cancel))
                inputs = [call.args for call in tool.call_args_list if call.args[0] != "eden_status"]
                assert inputs == ([("eden_press_button", {"button": button, "action": edge})
                                   for edge in ("down", "up")] if allowed else [])
                assert suite.step == int(allowed)
            if allowed:
                save(root / "calls/001.json", {"params": {"name": inputs[0][0], "arguments": inputs[0][1]}})
                verify_input_readiness(root, 1, refresh=True)
                rejected(lambda: verify_input_readiness(root, 1))
            else:
                assert not (root / "input-readiness").exists()


def test_input_readiness_waits_for_fresh_frames_after_guest_pause() -> None:
    first = {"instance": "a", "presentation_version": 1, "input_sampling_version": 2,
             "sequence": 10, "input_sequence": 20, "input_active": False,
             "ui": {"waiting": False, "overlay_animating": False}}
    fresh = [{**first, "sequence": i, "input_sequence": i + 10} for i in (30, 31, 32)]
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "main")
        with patch.object(suite, "wait_input", return_value=first), \
                patch.object(suite, "observe", side_effect=[first, ObservationPending("stale"), *fresh]), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 0, 6, 13, 13.1, 13.2]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_action_ready() == fresh[-1]
        assert json.loads((root / "input-readiness/001-0.json").read_text())["sequence"] == 30
        verify_input_readiness(root, 1)
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "main")
        with patch.object(suite, "wait_input", return_value=first), \
                patch.object(suite, "observe", return_value=first), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 0, 6, 20.01]), \
                patch("tools.automation.eden_runner.time.sleep"):
            rejected(lambda: suite.wait_action_ready())
        assert not (root / "input-readiness").exists()


def test_first_neutral_sample_uses_the_action_readiness_window() -> None:
    neutral = {"instance": "a", "input_sampling_version": 2,
               "input_sequence": 20, "input_active": False}
    first = {**neutral, "presentation_version": 1, "sequence": 10, "input_sequence": 21,
             "ui": {"waiting": False, "overlay_animating": False}}
    frames = [{**first, "sequence": 10 + i, "input_sequence": 21 + i} for i in range(3)]
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "main")
        suite.deadline = 60
        clock = [0.0]

        def paused_input():
            if clock[0] < 8:
                raise ObservationPending("guest pause")
            return neutral

        with patch.object(suite, "observe_input", side_effect=paused_input), \
                patch.object(suite, "observe", side_effect=frames), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=lambda: clock[0]), \
                patch("tools.automation.eden_runner.time.sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)):
            assert suite.wait_action_ready() == frames[-1]
        assert 8 <= clock[0] < 20
        verify_input_readiness(root, 1)

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60, "main")
        suite.deadline = 60
        clock = [0.0]
        with patch.object(suite, "observe_input", side_effect=ObservationPending("still paused")), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=lambda: clock[0]), \
                patch("tools.automation.eden_runner.time.sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)):
            rejected(lambda: suite.wait_action_ready())
        assert 20 <= clock[0] < 20.1
        assert not (root / "input-readiness").exists()
        # Extending a read-only wait before down cannot extend down sampling.
        clock[0] = 0
        with patch.object(suite, "observe_input", side_effect=ObservationPending("still paused")), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=lambda: clock[0]), \
                patch("tools.automation.eden_runner.time.sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0] + seconds)):
            rejected(lambda: suite.wait_input(True, after=neutral))
        assert 5 <= clock[0] < 5.1
        clock[0] = 0
        with patch("tools.automation.eden_runner.time.monotonic", side_effect=lambda: clock[0]):
            rejected(lambda: suite.wait_input(True, after=neutral, before_action_deadline=20))
            rejected(lambda: suite.wait_input(False, before_action_deadline=21))
        # The 20-second window crosses 2**21, where subtraction rounds above 20.
        now = 2097142.001
        suite.deadline = now + 60
        with patch("tools.automation.eden_runner.time.monotonic", return_value=now), \
                patch.object(suite, "observe_input", return_value=neutral):
            assert suite.wait_input(False, before_action_deadline=now + 20) == neutral
            rejected(lambda: suite.wait_input(False, before_action_deadline=now))
            rejected(lambda: suite.wait_input(False, before_action_deadline=now + 20.001))


def test_failure_metrics_preserve_original_error() -> None:
    class Client:
        def __init__(self, fail: bool):
            self.fail, self.calls = fail, []
        def tool(self, name, arguments=None, **kwargs):
            self.calls.append((name, arguments))
            if self.fail:
                raise RuntimeError("diagnostic unavailable")
            return {"frame_counter_before": 42, "frame_counter_after": 42}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for fail in (False, True):
            client = Client(fail)
            suite = Suite(client, root, root, {}, 60)
            name = f"input-{fail}"
            def stopped():
                raise GateError("original sampling stop")
            with patch.object(suite, "capture", side_effect=GateError("capture unavailable")):
                try:
                    suite.run_case(name, stopped)
                except GateError as exc:
                    assert str(exc) == "original sampling stop"
                else:
                    raise AssertionError("original failure was swallowed")
            assert client.calls == [("eden_get_runtime_metrics", {"sample_ms": 500})]
            assert suite.results[name]["status"] == "failed_or_unknown"
            assert (root / f"failure-metrics/{name}{'-error' if fail else ''}.json").is_file()


def test_progress_stream_boundaries() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        path = root / "app-final/support/automation-progress.jsonl"
        path.parent.mkdir(parents=True)
        first = {"schema_version": 1, "instance": "a", "sequence": 1, "tick": "1", "stage": 7,
                 "detail": 0, "input_sequence": 5, "input_active": False}
        second = {**first, "sequence": 2, "stage": 16}
        path.write_text(json.dumps(first) + '\n' + json.dumps(second) + '\n{"partial":', encoding="utf-8")
        verify_progress_streams(root)
        for bad in ({**second, "stage": True}, {**second, "sequence": 1}, {**second, "instance": "b"},
                    {**second, "stage": 17}, {**second, "input_sequence": 4}):
            path.write_text(json.dumps(first) + '\n' + json.dumps(bad) + '\n', encoding="utf-8")
            rejected(lambda: verify_progress_streams(root))


def test_profile_capacity_before_copy() -> None:
    from types import SimpleNamespace
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory) / "runtime"
        required = 1000 + 512 * 1024 * 1024
        with patch("tools.automation.eden_runner.shutil.disk_usage", return_value=SimpleNamespace(free=required)):
            result = check_runtime_capacity(root, 1000)
        assert result["free_before"] == required and result["copy_bytes"] == 1000
        with patch("tools.automation.eden_runner.shutil.disk_usage", return_value=SimpleNamespace(free=required - 1)):
            rejected(lambda: check_runtime_capacity(root, 1000))
        assert list(root.iterdir()) == []
        rejected(lambda: check_runtime_capacity(root, True))
    import argparse
    from contextlib import redirect_stdout
    from io import StringIO
    from tools.automation.eden_runner import run
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory) / "refused"
        args = argparse.Namespace(out=root, suite="support")
        # Isolate only this module's platform boundary; leave pathlib and the
        # real OS untouched so the preparation rejection runs on Host Linux too.
        with patch("tools.automation.eden_runner.os", SimpleNamespace(name="nt")), \
                patch("tools.automation.eden_runner.prepare", side_effect=GateError("runtime disk space insufficient")), \
                patch("tools.automation.eden_runner.McpClient") as client, redirect_stdout(StringIO()):
            assert run(args, commit_query=lambda: 16 * 1024 ** 3) == 1
        client.assert_not_called()
        refusal = json.loads((root / "preparation.json").read_text())
        assert refusal["phase"] == "preparation" and refusal["status"] == "precondition_not_met"
        assert all(case["status"] == "not_executed" for case in refusal["scenarios"].values())


def test_input_evidence_roundtrip() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for number, action in enumerate(("down", "up")):
            save(root / f"calls/{number:04d}.json", {"params": {"name": "eden_press_button", "arguments": {"button": "A", "action": action}}})
        save(root / "input-samples/001-active.json", {"instance": "a", "input_sequence": 2, "input_active": True})
        save(root / "input-samples/001-release.json", {"instance": "a", "input_sequence": 3, "input_active": False})
        verify_input_evidence(root, 1)
        verify_input_evidence(root, 1)
        (root / "input-samples/001-release.json").write_text('{"instance":"b","input_sequence":3,"input_active":false}', encoding="utf-8")
        rejected(lambda: verify_input_evidence(root, 1))
        rejected(lambda: verify_input_evidence(root, True))


def test_independent_input_while_presentation_blocked() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        active = {"schema_version": 1, "input_stream_version": 1, "instance": "a", "tick": "123",
                  "input_sampling_version": 2, "sequence": 2, "input_sequence": 2, "input_active": True}
        idle = {**active, "sequence": 3, "input_sequence": 3, "input_active": False}
        path = suite.app / "support/automation-input.jsonl"
        path.parent.mkdir(parents=True)
        path.write_text(json.dumps(active) + '\n', encoding="utf-8")
        # The HID edge must be observable before a synchronous request, draw,
        # or presentation returns. The next down still uses the UI gate above.
        with patch.object(suite, "observe", side_effect=GateError("presentation blocked")):
            assert suite.wait_input(True, after={**idle, "input_sequence": 1}) == active
            path.write_text(json.dumps(idle) + '\n', encoding="utf-8")
            assert suite.wait_input(False, after=active) == idle
        for bad in ({**idle, "schema_version": True}, {**idle, "tick": 123},
                    {**idle, "input_sampling_version": 1}, {**idle, "sequence": True},
                    {**idle, "input_sequence": 2}, {**idle, "input_active": 0}):
            path.write_text(json.dumps(bad) + '\n', encoding="utf-8")
            rejected(suite.observe_input)
        path.write_text(json.dumps(idle) + '\n', encoding="utf-8")
        with patch("tools.automation.eden_runner.time.time_ns", return_value=path.stat().st_mtime_ns + 5_000_000_000):
            try:
                suite.observe_input()
                raise AssertionError("stale HID sample accepted")
            except ObservationPending:
                pass
        # UI and HID sequences have independent namespaces, even in one instance.
        save(root / "input-samples/001-active.json", active)
        save(root / "input-samples/001-release.json", idle)
        save(root / "input-readiness/001-0.json", {"instance": "a", "sequence": 2, "ui": {"view": 0}})
        raw = root / "app-final/support"
        raw.mkdir(parents=True)
        (raw / "automation-input.jsonl").write_text(json.dumps(active) + '\n' + json.dumps(idle) + '\n', encoding="utf-8")
        (raw / "automation-ui.jsonl").write_text(json.dumps({"instance": "a", "sequence": 2, "ui": {"view": 0}}) + '\n', encoding="utf-8")
        verify_observation_streams(root)
        verify_observation_streams(root)
        (raw / "automation-input.jsonl").write_text(json.dumps(idle) + '\n', encoding="utf-8")
        rejected(lambda: verify_observation_streams(root))
        with patch.object(suite, "observe_input", side_effect=[ObservationPending("stale"), idle]), \
                patch("tools.automation.eden_runner.time.sleep"):
            assert suite.wait_input(False) == idle


def test_action_across_independent_stream_timings() -> None:
    class Client:
        def __init__(self):
            self.calls = []
        def tool(self, name, arguments=None):
            self.calls.append((name, arguments))
            return {"running": True, "backend": "eden-control", "pid": 1,
                    "launch": {"target_reached": True, "phase": "game_ready"}}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        client = Client()
        suite = Suite(client, root, root, {}, 60)
        neutral = {"instance": "a", "input_stream_version": 1, "input_sampling_version": 2,
                   "input_sequence": 19, "input_active": False}
        frames = [{"instance": "a", "presentation_version": 1, "input_sampling_version": 2,
                   "sequence": seq, "input_sequence": seq, "input_active": False,
                   "ui": {"waiting": False, "overlay_animating": False}} for seq in (18, 20, 21, 22)]
        active = {**neutral, "input_sequence": 24, "input_active": True}
        release = {**neutral, "input_sequence": 25}
        with patch.object(suite, "observe", side_effect=frames), \
                patch.object(suite, "observe_input", side_effect=[neutral, neutral, active, active, release]), \
                patch("tools.automation.eden_runner.time.sleep"):
            suite.action(button="A")
        assert [args["action"] for name, args in client.calls if name == "eden_press_button"] == ["down", "up"]
        verify_input_readiness(root, 1)
        # Older UI/HID publications can cross in either direction, but the
        # independent HID stream itself must never regress or change instance.
        for bad in ({**active, "input_sequence": 23}, {**release, "instance": "b"}):
            with patch.object(suite, "observe_input", return_value=bad):
                rejected(lambda: suite.wait_input(False, after=active))


def test_delayed_release_observation_keeps_one_up_and_down_sampling_bound() -> None:
    class Client:
        def __init__(self):
            self.calls = []
        def tool(self, name, arguments=None):
            self.calls.append((name, arguments))
            return {"running": True, "backend": "eden-control", "pid": 1,
                    "launch": {"target_reached": True, "phase": "game_ready"}}
    neutral = {"instance": "a", "input_stream_version": 1, "input_sampling_version": 2,
               "input_sequence": 20, "input_active": False}
    active = {**neutral, "input_sequence": 21, "input_active": True}
    released = {**neutral, "input_sequence": 22}
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory); client = Client()
        suite = Suite(client, root, root, {}, 60, "main")
        def sampled(expected, after=None):
            if expected:
                return active
            assert client.calls[-1][1]["action"] == "up"
            return Suite.wait_input(suite, expected, after)
        with patch.object(suite, "wait_action_ready", return_value=neutral), \
                patch.object(suite, "wait_input", side_effect=sampled), \
                patch.object(suite, "observe_input", side_effect=[active, released]), \
                patch("tools.automation.eden_runner.time.monotonic", side_effect=[0, 0, 0.2, 1, 1, 13]), \
                patch("tools.automation.eden_runner.time.sleep"):
            suite.action(button="Y")
        assert [args["action"] for name,args in client.calls if name=="eden_press_button"] == ["down", "up"]
    for expected, after, ticks, value in ((True,neutral,[0,0,5.01],neutral),
                                          (False,active,[0,0,20.01],active)):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory); suite=Suite(None,root,root,{},60,"main")
            with patch.object(suite,"observe_input",return_value=value), \
                    patch("tools.automation.eden_runner.time.monotonic",side_effect=ticks), \
                    patch("tools.automation.eden_runner.time.sleep"):
                rejected(lambda:suite.wait_input(expected,after))
            assert not (root/"input-samples").exists()


def test_readonly_status_overlap_preserves_business_gate() -> None:
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        suite = Suite(None, root, root, {}, 60)
        for name, completed in (("first", 10), ("second", 11)):
            save(suite.app / f"results/{name}.json", {"request_id": name, "type": "status",
                                                   "status": "ok", "completed_at": completed})
        assert suite.wait_receipt("status", set())["request_id"] == "second"
        assert len(list((root / "receipts").glob("*.json"))) == 2
        (suite.app / "results/first.json").write_text(json.dumps({"request_id": "first", "type": "status", "status": "error", "completed_at": 10}), encoding="utf-8")
        rejected(lambda: suite.wait_receipt("status", set()))
        for name in ("first", "second"):
            (suite.app / f"results/{name}.json").write_text(json.dumps({"request_id": name, "type": "set_eye_care_policy", "status": "ok"}), encoding="utf-8")
        rejected(lambda: suite.wait_receipt("set_eye_care_policy", set()))


def test_main_daily_summary_rollover_gates() -> None:
    from tools.automation.eden_main_flow import MAIN_SCENARIOS, verify_main

    def summary_row(day: int, minutes: int, *, latest_available: bool = True) -> str:
        captured_at = 1577836800 + day * 86400 + 43200
        return json.dumps({
            "version": 2, "day_index": day, "captured_at": captured_at,
            "rule_source": "weekly", "limited": True, "configured_minutes": 120,
            "remaining_available": True, "remaining_minutes": 120 - minutes,
            "consumed_available": True, "consumed_minutes": minutes, "granted_minutes": 0,
            "consumption_source": "pctl_1952", "scope": "console_usable_time",
            "coverage": "partial", "total_ns": str(minutes * 60_000_000_000),
            "observed_at": captured_at, "latest_available": latest_available,
        }, separators=(",", ":"))

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        today = 2500
        archived_day = today - 3
        rollover_day = today - 2
        history_text = summary_row(archived_day, 25) + "\n" + summary_row(rollover_day, 40) + "\n"
        current_text = summary_row(today, 30) + "\n"
        reopen_current_text = summary_row(today, 34, latest_available=False) + "\n"
        history_sha = hashlib.sha256(history_text.encode("utf-8")).hexdigest()
        for name in MAIN_SCENARIOS:
            extra = {}
            if name == "plan_journey":
                extra = {"weekday": 0, "summary_history_sha256": history_sha, "summary_today": today}
            elif name == "business_reopen":
                extra = {"ledger_sha256": hashlib.sha256(b"nonce\n").hexdigest(),
                         "summary_history_sha256": history_sha, "reopen_status_id": "s2"}
            elif name == "bedtime_journey":
                extra = {"concurrent_daily_checked": False}
            save(root / f"assertions/{name}.json", {"passed": True, "checks": ["fixture"], **extra})
        week = [{"mode": "limit", "minutes": 120} for _ in range(7)]
        week[0] = {"mode": "limit", "minutes": 180}
        save(root / "app-final/rules.json", {
            "week": week, "daily_buffer_minutes": 5, "eye_care_enabled": False,
            "bedtime_enabled": False, "force_docked": False, "undocked_limit_enabled": False,
        })
        save(root / "app-final/state.json", {"buffer_claimed": True})
        save(root / "app-final/config.json", {"theme": "dark", "ui_language": "en"})
        (root / "app-final/ledger").mkdir(parents=True)
        (root / "app-final/ledger/used_nonces.jsonl").write_bytes(b"nonce\n")
        for cp_name, ui in {
            "plan_journey": {"today_minutes": 180},
            "priority_journey": {"today_minutes": 180},
            "buffer_journey": {"today_minutes": 200, "daily_buffer_claimed": True, "daily_buffer_available": False},
            "business_reopen": {"view": 0, "today_minutes": 180, "daily_buffer_claimed": True},
            "daily-and-dock": {"daily_restriction_active": True, "dock_restriction_active": True, "restricted_now": 1},
            "dock-on-unlimited": {"daily_restriction_active": False, "dock_restriction_active": True, "restricted_now": 1},
            "dock-remains-after-daily-clear": {"daily_restriction_active": False, "dock_restriction_active": True, "restricted_now": 1},
            "eye-natural-rest": {"eye_resting": True},
            "eye-natural-recovery": {"eye_resting": False, "restricted_now": 0},
        }.items():
            save(root / f"checkpoints/{cp_name}.json", {"ui": ui})
        for idx, kind in enumerate((
            "set_weekly_template", "set_scheduled_override", "set_today_limit", "restore_today_policy",
            "add_today_minutes", "set_autonomy_policy", "claim_daily_buffer", "set_eye_care_policy",
            "set_bedtime_policy", "skip_bedtime", "set_dock_policy", "disable_today_limit",
            "waive_dock_policy_today", "create_config_backup", "restore_config_backup", "set_holiday_policy",
        )):
            save(root / f"receipts/r{idx}.json", {"request_id": f"r{idx}", "type": kind, "status": "ok"})
        save(root / "fixtures/daily-summary-seed.json", {
            "archived_day": archived_day, "archived_minutes": 25,
            "rollover_day": rollover_day, "rollover_minutes": 40,
        })
        (root / "stats-evidence").mkdir()
        (root / "app-final/stats").mkdir(parents=True)
        (root / "stats-evidence/after-rollover-history.jsonl").write_bytes(history_text.encode("utf-8"))
        (root / "stats-evidence/after-rollover-current.jsonl").write_bytes(current_text.encode("utf-8"))
        (root / "app-final/stats/daily-summaries.jsonl").write_bytes(history_text.encode("utf-8"))
        (root / "app-final/stats/daily-summaries-current.jsonl").write_bytes(reopen_current_text.encode("utf-8"))
        after_status_doc = {
            "request_id": "s1", "type": "status", "status": "ok",
            "state": {
                "day_index": today,
                "usage_summary": {
                    "direct": {
                        "source": "pctl_1952", "known_days_7": 3, "consumed_minutes_7": 95,
                        "known_days_30": 3, "consumed_minutes_30": 95, "latest_available": True,
                    },
                },
            },
        }
        reopen_status_doc = {
            "request_id": "s2", "type": "status", "status": "ok",
            "state": {
                "day_index": today,
                "usage_summary": {
                    "direct": {
                        "source": "pctl_1952", "known_days_7": 3, "consumed_minutes_7": 99,
                        "known_days_30": 3, "consumed_minutes_30": 99, "latest_available": False,
                    },
                },
            },
        }
        save(root / "stats-evidence/after-rollover-status.json", after_status_doc)
        save(root / "stats-evidence/reopen-status.json", reopen_status_doc)
        verify_main(root)
        eye = root / "assertions/eye_journey.json"
        eye.write_text(json.dumps({**read(eye), "rules_dialog_checked": True}), encoding="utf-8")
        guide = root / "checkpoints/eye-policy-guide.json"
        save(guide, {"ui": {"plan_page": 4, "overlay": 49}, "screenshot_call": 42})
        image = root / "screens/0042-0.png"
        block = {"type": "image", "path": "screens/0042-0.png", "sha256": hashlib.sha256(b"image").hexdigest()}
        save(root / "calls/0042.json", {"params": {"name": "eden_take_screenshot"}, "result": {"content": [block]}})
        rejected(lambda: verify_main(root))
        image.parent.mkdir()
        image.write_bytes(b"changed")
        rejected(lambda: verify_main(root))
        image.write_bytes(b"image")
        original = guide.read_bytes()
        guide.write_text(json.dumps({"ui": {"plan_page": 4, "overlay": 0}, "screenshot_call": 42}), encoding="utf-8")
        rejected(lambda: verify_main(root))
        guide.write_bytes(original)
        verify_main(root)
        # Missing rollover line in archive must fail.
        (root / "app-final/stats/daily-summaries.jsonl").write_bytes(
            (summary_row(archived_day, 25) + "\n").encode("utf-8"))
        rejected(lambda: verify_main(root))
        # Leaking active-day row into archive must fail.
        (root / "app-final/stats/daily-summaries.jsonl").write_bytes(
            (history_text + summary_row(today, 30) + "\n").encode("utf-8"))
        rejected(lambda: verify_main(root))
        # Rewriting archive with an extra historical day after plan_journey must fail hash equality.
        (root / "app-final/stats/daily-summaries.jsonl").write_bytes(
            (history_text + summary_row(today - 4, 10) + "\n").encode("utf-8"))
        rejected(lambda: verify_main(root))
        (root / "app-final/stats/daily-summaries.jsonl").write_bytes(history_text.encode("utf-8"))
        # Stale/wrong day in current file must fail.
        (root / "app-final/stats/daily-summaries-current.jsonl").write_bytes(
            (summary_row(rollover_day, 40) + "\n").encode("utf-8"))
        rejected(lambda: verify_main(root))
        (root / "app-final/stats/daily-summaries-current.jsonl").write_bytes(reopen_current_text.encode("utf-8"))
        # Unmerged reader status (<3 days) and latest_available mismatch must fail.
        bad_status = json.loads(json.dumps(reopen_status_doc))
        bad_status["state"]["usage_summary"]["direct"]["known_days_7"] = 1
        (root / "stats-evidence/reopen-status.json").write_text(json.dumps(bad_status), encoding="utf-8")
        rejected(lambda: verify_main(root))
        mismatch_reopen = json.loads(json.dumps(reopen_status_doc))
        mismatch_reopen["state"]["usage_summary"]["direct"]["latest_available"] = True
        (root / "stats-evidence/reopen-status.json").write_text(json.dumps(mismatch_reopen), encoding="utf-8")
        rejected(lambda: verify_main(root))
        (root / "stats-evidence/reopen-status.json").write_text(json.dumps(reopen_status_doc), encoding="utf-8")
        bad_after = json.loads(json.dumps(after_status_doc))
        bad_after["state"]["usage_summary"]["direct"]["latest_available"] = False
        (root / "stats-evidence/after-rollover-status.json").write_text(json.dumps(bad_after), encoding="utf-8")
        rejected(lambda: verify_main(root))
        (root / "stats-evidence/after-rollover-status.json").write_text(json.dumps(after_status_doc), encoding="utf-8")
        verify_main(root)


def main() -> None:
    test_health_gates()
    test_ui_and_receipt_identity()
    test_failed_start_never_injects()
    test_stdio_and_tool_error()
    test_snapshot_replace_contention()
    test_reader_allows_emulator_delete_and_replace()
    test_observation_timestamp_boundaries()
    test_pairing_export_requires_file_mode()
    test_quota_recheck_duration_entry_boundary()
    test_pin_cancel_requires_unchanged_storage()
    test_chinese_profile_preserved()
    test_actual_profile_paths_gate_input()
    test_report_roundtrip_and_tamper()
    test_main_suite_and_fail_closed()
    test_support_suite_evidence_gates()
    test_support_seed_enters_parent_after_setup()
    test_support_event_closes_through_visible_control()
    test_post_screenshot_neutral_progress()
    test_observation_stream_partial_tail()
    test_state_observation_requires_original_stream()
    test_pin_landing_waits_for_actual_modal()
    test_preview_cancel_does_not_exit_child()
    test_stale_observation_waits_without_input()
    test_sampled_input_releases_once_on_failure()
    test_quota_hold_requires_guest_completion()
    test_quota_hold_failure_releases_once_without_replay()
    test_input_requires_presented_progress()
    test_quick_add_cancel_readiness()
    test_input_readiness_waits_for_fresh_frames_after_guest_pause()
    test_first_neutral_sample_uses_the_action_readiness_window()
    test_failure_metrics_preserve_original_error()
    test_progress_stream_boundaries()
    test_profile_capacity_before_copy()
    test_input_evidence_roundtrip()
    test_independent_input_while_presentation_blocked()
    test_action_across_independent_stream_timings()
    test_delayed_release_observation_keeps_one_up_and_down_sampling_bound()
    test_readonly_status_overlap_preserves_business_gate()
    test_main_daily_summary_rollover_gates()
    print("PASS: Eden input/exit gates, stdio failures, identity and evidence roundtrip")


if __name__ == "__main__":
    main()
