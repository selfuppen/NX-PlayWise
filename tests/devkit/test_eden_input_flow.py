from __future__ import annotations

from copy import deepcopy
from pathlib import Path
import sys
import json
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.automation.eden_input_flow import (
    INPUT_SCENARIOS, INPUT_HOLD_SCENARIOS, STYLES, LANGUAGES, InputFlow, InputHoldFlow, verify_input, verify_matrix,
    load_matrix,
)
from tools.automation.eden_runner import GateError, Suite, read, save, scenario_names


def rejected(rows: list, language: str) -> None:
    try:
        verify_matrix(rows, language)
        subset = [row for row in rows if row['style'] in ('teal', 'amethyst')]
        verify_matrix(subset, language, ('teal', 'amethyst'))
        rejected(subset, language)
    except GateError:
        return
    raise AssertionError("incomplete/changed input matrix accepted")


def test_preference_navigation() -> None:
    class SetupBase:
        def setup(self) -> None:
            self.calls.append(("setup",))

    for flow_type in (InputFlow, InputHoldFlow):
        for language in LANGUAGES:
            class Flow(flow_type, SetupBase):
                def page(self, index: int) -> None:
                    self.calls.append(("page", index))

                def action(self, **kwargs: object) -> None:
                    self.calls.append(("action", kwargs))

                def wait_ui(self, **expected: object) -> dict:
                    self.calls.append(("wait", expected))
                    return {"ui": {"overlay_selection": 0, **expected}}

                def enter_pin(self, digits: str) -> None:
                    assert digits == "110"
                    self.calls.append(("pin",))

                def capture(self, name: str) -> None:
                    self.calls.append(("capture", name))

            with tempfile.TemporaryDirectory() as folder:
                flow = Flow()
                flow.app = Path(folder)
                flow.calls = []
                flow.identity = {"input_language": language}
                save(flow.app / "config.json", {"ui_language": language, "theme": "dark", "theme_style": "amethyst"})
                flow.setup()
                prefix = [("setup",), ("page", 0), ("action", {"target": "header_language"}),
                          ("wait", {"overlay": 37})]
                selections = {"zh-Hans": (1,), "zh-Hant": (1, 2), "en": (1, 2, 3)}
                for selection in selections[language]:
                    prefix += [("action", {"button": "Right"}),
                               ("wait", {"overlay": 37, "overlay_selection": selection})]
                prefix += [("action", {"button": "A"}), ("wait", {"overlay": 0})]
                assert flow.calls[:len(prefix)] == prefix, (flow_type.__name__, language, flow.calls)
                pairing = [
                    ("page", 2),
                    ("wait", {"parent_page": 2, "overlay": 0, "grant_hub_mode": 0,
                              "grant_qr_visible": False, "selected_index": 0}),
                    ("action", {"button": "A"}),
                    ("wait", {"parent_page": 2, "overlay": 0, "grant_hub_mode": 0,
                              "grant_qr_visible": True, "waiting": False}),
                ]
                assert flow.calls[len(prefix):len(prefix) + len(pairing)] == pairing
                reopen = [
                    ("capture", "optical-pairing-qr"),
                    ("action", {"button": "A"}),
                    ("wait", {"parent_page": 2, "overlay": 0, "grant_qr_visible": False}),
                ]
                assert flow.calls[len(prefix) + len(pairing):len(prefix) + len(pairing) + len(reopen)] == reopen
                assert not any(call == ("action", {"target": "card_3"}) for call in flow.calls)
                if flow_type is InputHoldFlow:
                    assert ("action", {"target": "card_5"}) in flow.calls

                # Exercise the shared theme method itself, not a replaced mock.
                flow.calls = []
                flow.theme("amethyst", "dark")
                assert flow.calls == [
                    ("page", 3), ("action", {"target": "card_5"}), ("wait", {"overlay": 21}),
                    ("action", {"button": "Right"}), ("wait", {"overlay": 21, "overlay_selection": 1}),
                    ("action", {"button": "Right"}), ("wait", {"overlay": 21, "overlay_selection": 2}),
                    ("action", {"button": "Down"}), ("wait", {"overlay": 21, "overlay_selection": 4}),
                    ("action", {"button": "Down"}), ("wait", {"overlay": 21, "overlay_selection": 6}),
                    ("action", {"button": "A"}), ("wait", {"overlay": 0}),
                ]


def test_quick_add_inputs() -> None:
    class Flow(InputFlow, Suite):
        def __init__(self, root: Path, fault: str) -> None:
            self.app, self.output = root / "app", root / "output"
            self.actions: list[str] = []
            self.focus: list[tuple[int, int, bool, int]] = []
            self.status_count = 0
            self.fault = fault

        def page(self, index: int) -> None:
            assert index == 0

        def action(self, button: str | None = None, target: str | None = None, hold_ms: int = 200) -> None:
            control = button or target
            assert control is not None
            self.actions.append(control)
            if control == "card_5":
                if self.fault == "rules":
                    (self.app / "rules.json").write_text('{"today_override_minutes":135}', encoding="utf-8")
                elif self.fault == "receipt":
                    save(self.app / "results/extra.json", {"type": "add_today_minutes", "status": "error"})
                elif self.fault == "queued":
                    save(self.app / "inbox/pending/extra.json", {"type": "claim_daily_buffer"})

        def wait_ui(self, **expected: object) -> dict:
            self.ui = expected
            if "today_quick_add_option" in expected:
                assert expected["view"] == 1 and expected["parent_page"] == 0
                assert expected["waiting"] is False and expected["quick_add_refresh_pending"] is False
                self.focus.append((expected["today_quick_add_option"], expected["selected_index"],
                                   expected["header_language_focused"], expected["overlay"]))
            return {"ui": expected}

        def wait_receipt(self, kind: str, before: set[str]) -> dict:
            assert kind == "status" and self.ids() == before
            self.status_count += 1
            row = {"type": kind, "status": "ok"}
            save(self.app / f"results/status-{self.status_count}.json", row)
            return row

        def capture(self, name: str) -> None:
            save(self.output / f"checkpoints/{name}.json", {"ui": self.ui})

    for fault in ("", "rules", "receipt", "queued"):
        with tempfile.TemporaryDirectory() as folder:
            flow = Flow(Path(folder), fault)
            rules = {"today_override_minutes": 120}
            save(flow.app / "rules.json", rules)
            save(flow.app / "results/setup.json", {"type": "complete_setup"})
            path = flow.output / "input-evidence/quick-add.json"
            try:
                flow.quick_add_inputs()
            except GateError as exc:
                assert fault and "wrote business data" in str(exc) and not path.exists(), (fault, exc)
                continue
            assert not fault, fault
            actions = ["Up", "Right", "Right", "Right", "Left", "Left", "Left"]
            focus = [(i, 1, False, 0) for i in (0, 1, 2, 3, 2, 1, 0)]
            for i, (card, returned) in enumerate(((0, 0), (0, 0), (2, 2), (3, 3))):
                overlay = 20 if i == 3 else 3
                actions.append(f"quick_add_{i}")
                focus.append((i, 1, False, overlay))
                if i == 1:
                    actions.append("quick_add_0")
                    focus.append((1, 1, False, 3))
                actions += ["B", "Up", "Down", "Down", "Up"]
                focus += [(i, 1, False, 0), (i, 1, True, 0), (i, 1, False, 0),
                          (i, card, False, 0), (returned, 1, False, 0)]
                assert read(flow.output / f"checkpoints/quick-add-{i}.json")["ui"]["overlay"] == overlay
            for hours, minutes in ((0, 1), (2, 0)):
                actions += ["A", "duration_0", f"code_{hours}", "duration_1", f"code_{minutes}", "Plus", "B"]
                focus += [(3, 1, False, 20), (3, 1, False, 3), (3, 1, False, 0)]
            assert flow.actions == actions + ["card_5"]
            assert flow.focus == focus + [(3, 5, False, 0)]
            assert flow.status_count == 6
            assert read(path) == {"rules_before": rules, "rules_after": rules,
                                  "writes_before": ["setup"], "writes_after": ["setup"]}


def test_verify_input_quick_add_evidence() -> None:
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        config = {"ui_language": "en", "theme_style": "amethyst", "theme": "dark"}
        unchanged = {"rules_before": {"version": 2}, "rules_after": {"version": 2},
                     "writes_before": ["setup"], "writes_after": ["setup"]}
        save(root / "identity.json", {"input_language": "en", "input_styles": ["amethyst"]})
        save(root / "input-evidence/matrix.json", {"schema_version": 1, "rows": [
            {**unchanged, "style": "amethyst", "theme": mode, "config": {**config, "theme": mode}}
            for mode in ("light", "dark")]})
        for mode in ("light", "dark"):
            for editor, ui in (("weekly", {"overlay": 0, "plan_page": 3, "bedtime_editor_day": 1,
                                           "selected_index": 12, "bedtime_dirty": True}),
                               ("special", {"overlay": 32, "bedtime_dirty": True}),
                               ("returned", {"overlay": 0, "plan_page": 0, "selected_index": 3})):
                save(root / f"checkpoints/amethyst-{mode}-{editor}.json", {"ui": ui})
        save(root / "input-evidence/cancel.json", unchanged)
        save(root / "checkpoints/hold-confirm.json", {"ui": {"overlay": 3, "confirm_hold_required": True}})
        save(root / "receipts/apply.json", {"type": "activate_holiday_calendar", "status": "ok"})
        save(root / "app-final/config.json", config)
        save(root / "app-final/calendars/active.json", {"option_id": "EDENX"})
        for name in INPUT_SCENARIOS[1:]:
            save(root / f"assertions/{name}.json", {"passed": True, "checks": ["fixture"]})

        verify_input(root)  # Sealed pre-inline evidence still verifies.
        returned = root / "checkpoints/amethyst-light-returned.json"
        returned.write_text(json.dumps({"ui": {**read(returned)["ui"], "quick_add_refresh_pending": False}}),
                            encoding="utf-8")
        evidence = root / "input-evidence/quick-add.json"
        try:
            verify_input(root)
        except FileNotFoundError as exc:
            assert Path(exc.filename) == evidence
        else:
            raise AssertionError("inline input report passed without quick-add evidence")
        save(evidence, unchanged)
        for i in range(4):
            save(root / f"checkpoints/quick-add-{i}.json", {"ui": {
                "view": 1, "parent_page": 0, "selected_index": 1, "overlay": 20 if i == 3 else 3,
                "today_quick_add_option": i, "quick_add_refresh_pending": False, "waiting": False,
                "header_language_focused": False}})
        verify_input(root)

        def reject_changed(path: Path, bad: dict, message: str) -> None:
            clean = read(path)
            path.write_text(json.dumps(bad), encoding="utf-8")
            try:
                verify_input(root)
            except GateError as exc:
                assert message in str(exc), exc
            else:
                raise AssertionError(f"quick-add evidence accepted {bad}")
            path.write_text(json.dumps(clean), encoding="utf-8")

        for field, value in (("rules_after", {}), ("writes_after", ["setup", "add_today_minutes"])):
            reject_changed(evidence, {**unchanged, field: value}, "submitted a control request")
        checkpoint = root / "checkpoints/quick-add-1.json"
        ui = read(checkpoint)["ui"]
        for field, value in (("overlay", 30), ("today_quick_add_option", 0), ("today_quick_add_option", True),
                             ("waiting", True), ("quick_add_refresh_pending", True), ("parent_page", 3),
                             ("selected_index", 0), ("header_language_focused", True)):
            reject_changed(checkpoint, {"ui": {**ui, field: value}}, "wrong dialog")
        custom = root / "checkpoints/quick-add-3.json"
        reject_changed(custom, {"ui": {**read(custom)["ui"], "overlay": 3}}, "wrong dialog")
        verify_input(root)


def main() -> None:
    test_preference_navigation()
    test_quick_add_inputs()
    test_verify_input_quick_add_evidence()
    assert scenario_names("input") == INPUT_SCENARIOS
    assert scenario_names("input-hold") == INPUT_HOLD_SCENARIOS
    for language in LANGUAGES:
        rows = [{"style": style, "theme": mode,
                 "config": {"ui_language": language, "theme_style": style, "theme": mode},
                 "rules_before": {"bedtime_enabled": False}, "rules_after": {"bedtime_enabled": False},
                 "writes_before": ["setup"], "writes_after": ["setup"]}
                for style in STYLES for mode in ("light", "dark")]
        verify_matrix(rows, language)
        rejected(rows[:-1], language)
        rejected(rows[:-1] + [rows[0]], language)
        for field, changed in (("rules_after", {}), ("writes_after", ["setup", "unexpected"])):
            bad = deepcopy(rows)
            bad[0][field] = changed
            rejected(bad, language)
        bad = deepcopy(rows)
        bad[0]["config"]["theme_style"] = "teal"
        rejected(bad, language)
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "matrix.json"
            for document in (rows, {"schema_version": 1, "rows": rows}):
                target.write_text(json.dumps(document), encoding="utf-8")
                assert load_matrix(target) == rows
                verify_matrix(load_matrix(target), language)
            for document in ('{"schema_version":1,"rows":[],"rows":[]}',
                             '{"schema_version":true,"rows":[]}', '{"schema_version":2,"rows":[]}'):
                target.write_text(document, encoding="utf-8")
                try:
                    load_matrix(target)
                except GateError:
                    continue
                raise AssertionError("duplicate/invalid matrix schema accepted")
    print("PASS: X05 input/hold preference navigation, quick-add input/evidence and matrix/no-write gates")


if __name__ == "__main__":
    main()
