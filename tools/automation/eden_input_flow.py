"""X05 mixed touch/controller journeys over the language and theme matrix."""
from __future__ import annotations

from pathlib import Path

from tools.automation.eden_plan_flow import PlanFlow
from tools.automation.eden_runner import decode, read, require, save

INPUT_SCENARIOS = ("setup", "input_matrix", "input_cancel_hold", "input_reopen")
INPUT_HOLD_SCENARIOS = ("setup", "input_cancel_hold", "input_reopen")
STYLES = ("slate", "indigo", "teal", "amethyst")
LANGUAGES = ("zh-Hans", "zh-Hant", "en")


def load_matrix(path: Path) -> list:
    # The first sealed v1 batch used an array root. Preserve it byte-for-byte;
    # wrapping lets the existing strict duplicate-key decoder validate it too.
    value = decode('{"document":' + path.read_text(encoding="utf-8") + '}')["document"]
    if isinstance(value, dict):
        require(type(value.get("schema_version")) is int and value["schema_version"] == 1,
                "unknown input matrix schema")
        value = value.get("rows")
    require(isinstance(value, list), "input matrix rows must be an array")
    return value


def verify_matrix(rows: list, language: str, styles: tuple[str, ...] = STYLES) -> None:
    require(styles and len(set(styles)) == len(styles) and all(style in STYLES for style in styles),
            "invalid input matrix plan")
    require(language in LANGUAGES and isinstance(rows, list) and len(rows) == len(styles) * 2, "incomplete input matrix")
    require({(r["style"], r["theme"]) for r in rows} ==
            {(style, mode) for style in styles for mode in ("light", "dark")}, "duplicate/missing theme pair")
    for row in rows:
        require(row["config"]["ui_language"] == language and row["config"]["theme"] == row["theme"] and
                row["config"]["theme_style"] == row["style"], "matrix preferences mismatch")
        require(row["rules_before"] == row["rules_after"] and row["writes_before"] == row["writes_after"],
                "discarded input journey wrote business rules")


def verify_input(output: Path, include_matrix: bool = True) -> None:
    language = read(output / "identity.json")["input_language"]
    if include_matrix:
        rows = load_matrix(output / "input-evidence/matrix.json")
        verify_matrix(rows, language, tuple(read(output / "identity.json").get("input_styles", STYLES)))
        # Sealed pre-inline matrices lack the quick-add observation fields.
        first = rows[0]
        page = read(output / f"checkpoints/{first['style']}-{first['theme']}-returned.json")["ui"]
        quick_path = output / "input-evidence/quick-add.json"
        if "quick_add_refresh_pending" in page or quick_path.is_file():
            quick = read(quick_path)
            require(isinstance(quick.get("rules_before"), dict) and isinstance(quick.get("writes_before"), list) and
                    quick["rules_before"] == quick.get("rules_after") and
                    quick["writes_before"] == quick.get("writes_after"),
                    "quick-add cancellation changed rules or submitted a control request")
            for option in range(4):
                shown = read(output / f"checkpoints/quick-add-{option}.json")["ui"]
                expected = {"view": 1, "parent_page": 0, "selected_index": 1, "today_quick_add_option": option,
                            "overlay": 20 if option == 3 else 3}
                require(all(type(shown.get(key)) is int and shown[key] == value for key, value in expected.items()) and
                        all(shown.get(key) is False for key in ("quick_add_refresh_pending", "waiting",
                                                               "header_language_focused")),
                        "quick-add touch opened the wrong dialog")
        for row in rows:
            for editor, overlay in (("weekly", 31), ("special", 32)):
                value = read(output / f"checkpoints/{row['style']}-{row['theme']}-{editor}.json")["ui"]
                inline_weekly = (editor == "weekly" and value["overlay"] == 0 and value["plan_page"] == 3
                                 and value["bedtime_editor_day"] == 1 and value["selected_index"] == 12)
                require((value["overlay"] == overlay or inline_weekly) and value["bedtime_dirty"] is True,
                        "editor checkpoint missing")
            returned = read(output / f"checkpoints/{row['style']}-{row['theme']}-returned.json")["ui"]
            require(returned["overlay"] == 0 and returned["plan_page"] == 0 and returned["selected_index"] == 3,
                    "touch return lost source focus or leaked modal input")
    cancelled = read(output / "input-evidence/cancel.json")
    require(cancelled["rules_before"] == cancelled["rules_after"] and
            cancelled["writes_before"] == cancelled["writes_after"], "cancel submitted a calendar activation")
    confirm = read(output / "checkpoints/hold-confirm.json")["ui"]
    require(confirm["overlay"] == 3 and confirm["confirm_hold_required"] is True, "held dialog absent")
    rows = [read(p) for p in (output / "receipts").glob("*.json")]
    applied = [r for r in rows if r.get("type") == "activate_holiday_calendar"]
    require(len(applied) == 1 and applied[0]["status"] == "ok", "held calendar receipt missing/duplicated")
    final = read(output / "app-final/config.json")
    require(final["ui_language"] == language and final["theme_style"] == "amethyst" and final["theme"] == "dark",
            "reopen lost matrix preferences")
    require(read(output / "app-final/calendars/active.json")["option_id"] == "EDENX", "reopen lost applied calendar")
    for name in (INPUT_SCENARIOS if include_matrix else INPUT_HOLD_SCENARIOS)[1:]:
        value = read(output / f"assertions/{name}.json")
        require(value.get("passed") is True and value.get("checks"), "missing input assertions")


class InputFlow(PlanFlow):
    def setup(self) -> None:
        super().setup()
        self.select_language(self.identity["input_language"])
        self.open_pairing()
        self.capture("optical-pairing-qr")
        self.action(button="A")
        self.wait_ui(parent_page=2, overlay=0, grant_qr_visible=False)

    def write_ids(self) -> list[str]:
        return sorted(p.stem for p in (self.app / "results").glob("*.json") if read(p).get("type") != "status")

    def theme(self, style: str, mode: str) -> None:
        self.page(3)
        self.action(target="card_5")
        current = self.wait_ui(overlay=21)["ui"]["overlay_selection"]
        desired = ("system", "light", "dark").index(mode)
        for offset in range(1, (desired - current) % 3 + 1):
            self.action(button="Right")
            self.wait_ui(overlay=21, overlay_selection=(current + offset) % 3)
        # Down enters the upper style row from the mode group.
        column = int(desired == 2)
        self.action(button="Down")
        self.wait_ui(overlay=21, overlay_selection=3 + column)
        style_index = STYLES.index(style)
        if style_index >= 2:
            self.action(button="Down")
            self.wait_ui(overlay=21, overlay_selection=5 + column)
        if style_index % 2 != column:
            self.action(button="Right")
            self.wait_ui(overlay=21, overlay_selection=3 + style_index)
        self.action(button="A")
        self.wait_ui(overlay=0)
        saved = read(self.app / "config.json")
        require(saved["theme_style"] == style and saved["theme"] == mode, "theme save differs")

    def mixed_editor(self, style: str, mode: str, special: bool) -> None:
        self.plan(3, page=3)
        self.wait_ui(bedtime_section=0, bedtime_dirty=False)
        if special:
            self.action(target="bedtime_section_1")
            self.wait_ui(bedtime_section=1)
            self.action(target="bedtime_field_1")
            self.wait_ui(overlay=32)
            current = ("inherit", "disabled", "custom").index(read(self.app / "rules.json")["bedtime_holiday_mode"])
            for _ in range((2 - current) % 3 or 3):
                self.action(button="X")
            self.action(button="Y")
            self.wait_ui(bedtime_dirty=True)
            self.capture(f"{style}-{mode}-special")
            self.action(target="bedtime_editor_1")
            self.wait_ui(overlay=20)
            self.action(button="Right")
            self.action(button="Plus")
            self.wait_ui(overlay=32)
            self.action(target="overlay_complete")
            self.wait_ui(overlay=0, bedtime_dirty=True)
        else:
            self.action(target="bedtime_field_0")
            self.wait_ui(overlay=0, selected_index=0, bedtime_editor_day=1, bedtime_dirty=False)
            self.action(button="A")
            self.wait_ui(overlay=0, selected_index=12)
            self.action(button="A")
            self.wait_ui(overlay=20)
            self.action(target="duration_0")
            self.action(target="code_2")
            self.action(target="code_1")
            self.action(target="overlay_complete")
            self.wait_ui(overlay=0, selected_index=12, bedtime_dirty=True)
            self.capture(f"{style}-{mode}-weekly")
        self.action(target="plan_back")
        self.wait_ui(overlay=33, bedtime_dirty=True)
        self.action(button="X")
        self.wait_ui(overlay=0, plan_page=0, bedtime_dirty=False, selected_index=3)

    def quick_add_inputs(self) -> None:
        self.page(0)
        before, writes = read(self.app / "rules.json"), self.write_ids()

        def focus(option: int, *, card: int = 1, header: bool = False, overlay: int = 0) -> None:
            self.wait_ui(view=1, parent_page=0, selected_index=card, today_quick_add_option=option,
                         header_language_focused=header, overlay=overlay, waiting=False, quick_add_refresh_pending=False)

        self.wait_ui(selected_index=0)
        self.action(button="Up")
        focus(0)
        for button, options in (("Right", (1, 2, 3)), ("Left", (2, 1, 0))):
            for option in options:
                self.action(button=button)
                focus(option)
        for option, below in enumerate((0, 0, 2, 3)):
            ids = self.ids()
            self.action(target=f"quick_add_{option}")
            self.wait_receipt("status", ids)
            focus(option, overlay=20 if option == 3 else 3)
            self.capture(f"quick-add-{option}")
            if option == 1:
                self.action(target="quick_add_0")
                focus(option, overlay=3)
            self.action(button="B")
            focus(option)
            self.action(button="Up")
            focus(option, header=True)
            self.action(button="Down")
            focus(option)
            self.action(button="Down")
            focus(option, card=below)
            self.action(button="Up")
            focus(below)
        for minutes in (1, 120):
            ids = self.ids()
            self.action(button="A")
            self.wait_receipt("status", ids)
            focus(3, overlay=20)
            self.duration(minutes)
            focus(3, overlay=3)
            self.action(button="B")
            focus(3)
        self.action(target="card_5")
        focus(3, card=5)
        row = {"rules_before": before, "rules_after": read(self.app / "rules.json"),
               "writes_before": writes, "writes_after": self.write_ids()}
        require(row["rules_before"] == row["rules_after"] and row["writes_before"] == row["writes_after"] and
                not any(path.is_file() for folder in ("pending", "processing")
                        for path in (self.app / "inbox" / folder).glob("*.json")),
                "quick-add navigation, cancellation or parent buffer wrote business data")
        save(self.output / "input-evidence/quick-add.json", row)

    def input_matrix(self) -> None:
        self.quick_add_inputs()
        rows = []
        styles = tuple(self.identity.get("input_styles", STYLES))
        for style in styles:
            for mode in ("light", "dark"):
                self.theme(style, mode)
                before, writes = read(self.app / "rules.json"), self.write_ids()
                self.mixed_editor(style, mode, False)
                self.mixed_editor(style, mode, True)
                self.capture(f"{style}-{mode}-returned")
                row = {"style": style, "theme": mode, "config": read(self.app / "config.json"),
                       "rules_before": before, "rules_after": read(self.app / "rules.json"),
                       "writes_before": writes, "writes_after": self.write_ids()}
                save(self.output / f"input-evidence/cells/{style}-{mode}.json", row)
                rows.append(row)
        verify_matrix(rows, self.identity["input_language"], styles)
        save(self.output / "input-evidence/matrix.json", {"schema_version": 1, "rows": rows})
        self.checked("input_matrix", ["four quick-add targets, header and row navigation, editor and confirmation "
                                      "cancellation at 1 and 120 minutes, read-only buffer and zero control writes",
                                      f"{len(styles) * 2} declared theme pairs through normal preferences",
                                      "touch selects a weekly day and opens the special editor; controller opens the weekly time field",
                                      "touch completes and returns; discard retains exact rules and source focus"])

    def input_cancel_hold(self) -> None:
        self.theme("amethyst", "dark")
        self.calendar_import()
        self.plan(1, page=2)
        self.action(target="holiday_manage")
        self.wait_ui(overlay=40, calendar_tab=0)
        self.action(button="R")
        self.wait_ui(overlay=40, calendar_tab=1, calendar_count=2)
        self.action(button="Down")
        self.wait_ui(calendar_selected=1)
        before, writes = read(self.app / "rules.json"), self.write_ids()
        self.action(button="A")
        self.wait_ui(overlay=3, confirm_hold_required=True)
        self.action(target="overlay_back")
        self.wait_ui(overlay=40)
        cancelled = {"rules_before": before, "rules_after": read(self.app / "rules.json"),
                     "writes_before": writes, "writes_after": self.write_ids()}
        require(cancelled["rules_before"] == cancelled["rules_after"] and
                cancelled["writes_before"] == cancelled["writes_after"], "touch cancel applied calendar")
        save(self.output / "input-evidence/cancel.json", cancelled)
        before_ids = self.ids()
        self.action(button="A")
        self.wait_ui(overlay=3, confirm_hold_required=True)
        self.capture("hold-confirm")
        self.action(button="A", hold_ms=2500)
        result = self.wait_receipt("activate_holiday_calendar", before_ids)
        require(result["status"] == "ok", "held calendar activation rejected")
        self.wait_ui(overlay=40, waiting=False)
        self.action(button="B")
        self.action(button="B")
        self.wait_ui(overlay=0, plan_page=0)
        self.checked("input_cancel_hold", ["touch cancels held confirmation without writing",
                                           "controller holds once; one matching successful activation receipt"])

    def input_reopen(self) -> None:
        before, config = read(self.app / "rules.json"), read(self.app / "config.json")
        self.stop()
        self.start()
        self.wait_ui(view=0, overlay=0)
        require(read(self.app / "rules.json") == before and read(self.app / "config.json") == config,
                "reopen changed persisted preferences or rules")
        self.page(3)
        self.capture("input-preferences-reopened")
        self.open_pairing()
        self.capture("optical-pairing-qr-reopened")
        self.checked("input_reopen", ["new NRO instance retains exact rules and language/theme preferences",
                                      "parent PIN and preference navigation still work after activation"])


class InputHoldFlow(InputFlow):
    """Complete hold/reopen coverage without replaying an already passed matrix."""

    def setup(self) -> None:
        super().setup()
        self.theme("amethyst", "dark")
