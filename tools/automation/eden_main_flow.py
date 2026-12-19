"""Release-time end-to-end journeys. Inputs use the real NRO UI, never queued fixtures."""
from __future__ import annotations

from pathlib import Path
import shutil
import time

from tools.automation.eden_runner import decode, digest, read, require, save
from tools.lib.ptc_token_v2 import encode_token, tier_for_minutes

MAIN_SCENARIOS = ("code_cancel_journey", "plan_journey", "priority_journey", "buffer_journey", "eye_journey",
                  "bedtime_journey", "dock_journey", "backup_journey", "preferences_journey", "business_reopen")


def parse_summary_jsonl(path: Path) -> list[dict]:
    require(path.is_file(), f"missing daily summary file: {path.name}")
    lines = [line for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]
    return [decode(line) for line in lines]


def verify_daily_summary_evidence(history_path: Path, current_path: Path, status: dict, seed: dict, today: int,
                                 *, require_latest: bool = True) -> None:
    history_rows = parse_summary_jsonl(history_path)
    current_rows = parse_summary_jsonl(current_path)
    by_day_source = {(row.get("day_index"), row.get("consumption_source")): row for row in history_rows}
    for key_day, key_minutes in (("archived_day", "archived_minutes"), ("rollover_day", "rollover_minutes")):
        row = by_day_source.get((seed[key_day], "pctl_1952"))
        require(row is not None and row.get("consumed_available") is True and
                row.get("consumed_minutes") == seed[key_minutes],
                f"archived daily summary missing or mismatched for {key_day}")
    require(all(row.get("day_index") != today for row in history_rows),
            "active-day summary row leaked into archived history file")
    require(1 <= len(current_rows) <= 2 and all(row.get("day_index") == today for row in current_rows),
            "active-day summary file does not contain only today rows")
    direct_current = [row for row in current_rows if row.get("consumption_source") == "pctl_1952"]
    require(len(direct_current) == 1 and direct_current[0].get("consumed_available") is True and
            type(direct_current[0].get("consumed_minutes")) is int and
            type(direct_current[0].get("latest_available")) is bool,
            "active-day direct pctl_1952 summary row missing or invalid")
    expected_min_minutes = seed["archived_minutes"] + seed["rollover_minutes"] + direct_current[0]["consumed_minutes"]
    direct = status.get("state", {}).get("usage_summary", {}).get("direct", {})
    latest_ok = (direct.get("latest_available") is True) if require_latest else (
        type(direct.get("latest_available")) is bool and
        direct.get("latest_available") is direct_current[0]["latest_available"]
    )
    require(isinstance(direct, dict) and direct.get("source") == "pctl_1952" and
            type(direct.get("known_days_7")) is int and direct["known_days_7"] >= 3 and
            type(direct.get("known_days_30")) is int and direct["known_days_30"] >= 3 and
            type(direct.get("consumed_minutes_7")) is int and direct["consumed_minutes_7"] >= expected_min_minutes and
            type(direct.get("consumed_minutes_30")) is int and direct["consumed_minutes_30"] >= expected_min_minutes and
            latest_ok,
            "merged usage_summary.direct projection differs from split summary files")


def verify_main(output: Path) -> None:
    """Recheck serialized business assertions without starting an emulator."""
    for name in MAIN_SCENARIOS:
        value = read(output / f"assertions/{name}.json")
        require(value.get("passed") is True and value.get("checks"), f"missing main-flow assertions: {name}")
    plan = read(output / "assertions/plan_journey.json")
    rules = read(output / "app-final/rules.json")
    require(rules["week"][plan["weekday"]] == {"mode": "limit", "minutes": 180}, "restored week differs")
    require(rules["daily_buffer_minutes"] == 5 and not rules["eye_care_enabled"] and
            not rules["bedtime_enabled"] and not rules["force_docked"] and
            not rules["undocked_limit_enabled"], "main-flow final policies differ")
    require(read(output / "app-final/state.json")["buffer_claimed"] is True, "claimed buffer was refunded")
    config = read(output / "app-final/config.json")
    require(config["theme"] == "dark" and config["ui_language"] == "en", "UI preferences did not survive reopen")
    for name, expected in {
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
        ui = read(output / f"checkpoints/{name}.json")["ui"]
        require(all(ui.get(k) == v for k, v in expected.items()), f"main-flow checkpoint differs: {name}")
    # Earlier archives captured the editor before opening the rules dialog.
    eye = read(output / "assertions/eye_journey.json")
    if "rules_dialog_checked" in eye:
        guide = read(output / "checkpoints/eye-policy-guide.json")
        ui = guide.get("ui", {})
        number = guide.get("screenshot_call")
        require(eye["rules_dialog_checked"] is True and ui.get("plan_page") == 4 and ui.get("overlay") == 49
                and type(number) is int and number > 0, "eye care rules dialog checkpoint invalid")
        call = read(output / f"calls/{number:04d}.json")
        blocks = call.get("result", {}).get("content", [])
        require(call.get("params", {}).get("name") == "eden_take_screenshot" and any(
            block.get("type") == "image" and block.get("path") == f"screens/{number:04d}-{index}.png"
            and digest(output / block["path"]) == block.get("sha256") for index, block in enumerate(blocks)
        ), "eye care rules dialog screenshot missing or modified")
    reopen = read(output / "assertions/business_reopen.json")
    bedtime = read(output / "assertions/bedtime_journey.json")
    if bedtime.get("concurrent_daily_checked") is True:
        for name, active, skipped in (("daily-and-bedtime", True, False),
                                      ("daily-after-bedtime-skip", True, True)):
            ui = read(output / f"checkpoints/{name}.json")["ui"]
            require(ui.get("daily_restriction_active") is True and ui.get("restricted_now") == 1 and
                    ui.get("bedtime_active") is active and ui.get("bedtime_skipped") is skipped,
                    f"concurrent daily/bedtime checkpoint differs: {name}")
    require(digest(output / "app-final/ledger/used_nonces.jsonl") == reopen["ledger_sha256"],
            "business reopen lost consumed nonce")
    rows = [read(p) for p in (output / "receipts").glob("*.json")]
    for kind in ("set_weekly_template", "set_scheduled_override", "set_today_limit", "restore_today_policy",
                 "add_today_minutes", "set_autonomy_policy", "claim_daily_buffer", "set_eye_care_policy",
                 "set_bedtime_policy", "skip_bedtime", "set_dock_policy", "disable_today_limit",
                 "waive_dock_policy_today", "create_config_backup", "restore_config_backup", "set_holiday_policy"):
        require(any(r.get("type") == kind and r.get("status") == "ok" for r in rows), f"missing receipt: {kind}")
    require(sum(r.get("type") == "claim_daily_buffer" for r in rows) == 1, "buffer duplicated")
    summary_seed_path = output / "fixtures/daily-summary-seed.json"
    if summary_seed_path.is_file():
        seed = read(summary_seed_path)
        after_status = read(output / "stats-evidence/after-rollover-status.json")
        reopen_status = read(output / "stats-evidence/reopen-status.json")
        today = plan["summary_today"]
        require(type(today) is int and after_status.get("state", {}).get("day_index") == today and
                reopen_status.get("state", {}).get("day_index") == today,
                "daily summary status day_index differs")
        verify_daily_summary_evidence(
            output / "stats-evidence/after-rollover-history.jsonl",
            output / "stats-evidence/after-rollover-current.jsonl",
            after_status, seed, today,
        )
        verify_daily_summary_evidence(
            output / "app-final/stats/daily-summaries.jsonl",
            output / "app-final/stats/daily-summaries-current.jsonl",
            reopen_status, seed, today, require_latest=False,
        )
        expected_sha = plan["summary_history_sha256"]
        require(digest(output / "stats-evidence/after-rollover-history.jsonl") == expected_sha and
                digest(output / "app-final/stats/daily-summaries.jsonl") == expected_sha and
                reopen.get("summary_history_sha256") == expected_sha,
                "same-day updates rewrote archived daily-summaries.jsonl")
    prefs = read(output / "assertions/preferences_journey.json")
    if prefs.get("usage_overlay_checked") is True:
        for name, expected in (
            ("usage-stats-7d", {"overlay": 26, "activity_overlay_tab": 0, "usage_history_range": 0, "usage_history_available": True}),
            ("usage-stats-30d", {"overlay": 26, "activity_overlay_tab": 0, "usage_history_range": 1}),
            ("activity-log-tab", {"overlay": 26, "activity_overlay_tab": 1}),
        ):
            cp = read(output / f"checkpoints/{name}.json")
            ui = cp.get("ui", {})
            number = cp.get("screenshot_call")
            require(all(ui.get(k) == v for k, v in expected.items()) and type(number) is int and number > 0,
                    f"usage overlay checkpoint invalid: {name}")
            call = read(output / f"calls/{number:04d}.json")
            blocks = call.get("result", {}).get("content", [])
            require(call.get("params", {}).get("name") == "eden_take_screenshot" and any(
                block.get("type") == "image" and block.get("path") == f"screens/{number:04d}-{index}.png"
                and digest(output / block["path"]) == block.get("sha256") for index, block in enumerate(blocks)
            ), f"usage overlay screenshot missing or modified: {name}")


class MainFlow:
    def code_cancel_journey(self) -> None:
        self.action(button="B")
        self.wait_ui(view=0, overlay=0)
        rules = (self.app / "rules.json").read_bytes()
        ledger = (self.app / "ledger/used_nonces.jsonl").read_bytes()
        code = encode_token(tier_for_minutes(30), 1, "eden-switch", "playwise-eden-test-secret-00000001", self.code_day)
        before = self.type_code(code)
        require(self.wait_receipt("preview_offline_code", before)["status"] == "ok", "unused code preview rejected")
        self.wait_ui(overlay=3)
        before = self.ids()
        self.action(button="B")
        self.wait_ui(view=0, overlay=0)
        require((self.app / "rules.json").read_bytes() == rules and
                (self.app / "ledger/used_nonces.jsonl").read_bytes() == ledger, "cancel consumed preview")
        require(not any(read(p).get("type") == "offline_code" for p in (self.app / "results").glob("*.json")
                        if p.stem not in before), "cancel submitted redemption")
        self.checked("code_cancel_journey", ["unused code preview succeeds", "cancel leaves allowance and nonce unchanged"])

    def checked(self, name: str, checks: list[str], **values: object) -> None:
        save(self.output / f"assertions/{name}.json", {"passed": True, "checks": checks, **values})

    def parent(self) -> None:
        self.wait_ui(overlay=0, waiting=False)
        if self.observe()["ui"]["view"] == 0:
            self.pin_open()
            self.enter_pin("110")
        self.wait_ui(view=1, overlay=0, waiting=False)

    def page(self, index: int) -> None:
        self.parent()
        self.action(target=f"tab_{index}")
        self.wait_ui(parent_page=index, overlay=0, waiting=False)

    def open_pairing(self) -> None:
        self.page(2)
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=0, grant_qr_visible=False, selected_index=0)
        self.action(button="A")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=0, grant_qr_visible=True, waiting=False)

    def export_from_file_pairing(self) -> None:
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=1, grant_qr_visible=False, selected_index=1, waiting=False)
        self.action(button="Right")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=1, selected_index=5, waiting=False)
        self.action(button="A")
        self.wait_ui(parent_page=2, overlay=38, grant_hub_mode=1, waiting=False)

    def plan(self, card: int, page: int | None = None, overlay: int = 0) -> dict:
        self.page(1)
        if card == 5:
            # Use the normal controller focus path for this journey. A sampled
            # root-card touch previously left the page unchanged; its outcome
            # stays unknown rather than replaying that touch in the same run.
            self.wait_ui(plan_page=0, selected_index=0)
            for button, selected in (("Right", 3), ("Down", 4), ("Down", 5)):
                self.action(button=button)
                self.wait_ui(selected_index=selected)
            self.action(button="A")
        else:
            self.action(target=f"card_{card}")
        expected = {"overlay": overlay, "waiting": False}
        if page is not None:
            expected["plan_page"] = page
        return self.wait_ui(**expected)

    def confirm(self) -> None:
        value = self.wait_ui(overlay=3, waiting=False)["ui"]
        self.action(button="A", hold_ms=1400 if value["confirm_hold_required"] else 200)

    def submitted(self, kind: str, before: set[str]) -> dict:
        # Requirements can precede a second, held confirmation. Never repeat
        # the business action; only advance an explicitly visible dialog.
        for _ in range(3):
            self.wait_ui(waiting=False)
            if self.observe()["ui"]["overlay"] != 3:
                break
            self.confirm()
        result = self.wait_receipt(kind, before)
        require(result["status"] == "ok", f"{kind} explicitly rejected")
        self.wait_ui(waiting=False)
        return result

    def refresh(self, **expected: object) -> dict:
        self.wait_ui(overlay=0, waiting=False)
        before = self.ids()
        self.action(button="Y")
        result = self.wait_receipt("status", before)
        require(result["status"] == "ok", "fresh status failed")
        self.wait_ui(overlay=0, waiting=False, **expected)
        return result

    def duration(self, minutes: int) -> None:
        self.wait_ui(overlay=20)
        for field, number in ((0, minutes // 60), (1, minutes % 60)):
            self.action(target=f"duration_{field}")
            for digit in str(number):
                self.action(target=f"code_{digit}")
        self.action(button="Plus")

    def today(self, minutes: int) -> None:
        self.page(0)
        self.action(target="card_0")
        self.wait_ui(overlay=20)
        self.action(button="L")  # Explicit limited mode, including after unlimited.
        before = self.ids()
        self.duration(minutes)
        self.submitted("set_today_limit", before)
        self.refresh(today_minutes=minutes)

    def today_action(self, card: int, kind: str) -> None:
        self.page(0)
        before = self.ids()
        self.action(target=f"card_{card}")
        self.submitted(kind, before)

    def weekly(self, minutes: int) -> int:
        value = self.plan(2, page=1)
        weekday = value["ui"]["editor_index"]
        expected_week = read(self.app / "rules.json")["week"]
        other_day = (weekday + 1) % 7
        self.action(target=f"week_{(other_day + 6) % 7}")
        self.wait_ui(overlay=0, editor_index=other_day, weekly_dirty=False)
        self.action(target=f"week_{(weekday + 6) % 7}")
        self.wait_ui(overlay=0, editor_index=weekday, selected_index=0, weekly_dirty=False)
        self.action(button="A")
        self.duration(minutes)
        self.wait_ui(overlay=0, weekly_dirty=True)
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_weekly_template", before)
        self.wait_ui(overlay=0, weekly_dirty=False)
        expected_week[weekday] = {"mode": "limit", "minutes": minutes}
        require(read(self.app / "rules.json")["week"] == expected_week,
                "weekly save must change only the selected day")
        self.action(button="B")
        self.wait_ui(plan_page=0, overlay=0)
        return weekday

    def plan_journey(self) -> None:
        self.wait_ui(overlay=0)
        self.today_action(3, "restore_today_policy")
        before = (self.app / "rules.json").read_bytes()
        self.plan(2, page=1)
        self.action(button="X")
        self.wait_ui(weekly_dirty=True)
        self.action(button="ZL")
        self.wait_ui(weekly_dirty=False)
        require((self.app / "rules.json").read_bytes() == before, "discard persisted a draft")
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.weekday = self.weekly(180)
        self.page(0)
        status = self.refresh(today_minutes=180)
        extra: dict[str, object] = {}
        summary_seed_path = self.output / "fixtures/daily-summary-seed.json"
        if summary_seed_path.is_file():
            seed = read(summary_seed_path)
            today = status["state"]["day_index"]
            history_file = self.app / "stats/daily-summaries.jsonl"
            current_file = self.app / "stats/daily-summaries-current.jsonl"
            verify_daily_summary_evidence(history_file, current_file, status, seed, today)
            evidence_dir = self.output / "stats-evidence"
            evidence_dir.mkdir(parents=True, exist_ok=True)
            shutil.copy2(history_file, evidence_dir / "after-rollover-history.jsonl")
            shutil.copy2(current_file, evidence_dir / "after-rollover-current.jsonl")
            save(evidence_dir / "after-rollover-status.json", status)
            self.summary_history_sha256 = digest(history_file)
            extra["summary_history_sha256"] = self.summary_history_sha256
            extra["summary_today"] = today
        self.checked("plan_journey", ["discard leaves persisted week unchanged", "date selection leaves the draft clean",
                                     "save reaches backend and changes only the selected day",
                                     "today projects saved 180 minutes"], weekday=self.weekday, **extra)

    def priority_journey(self) -> None:
        self.holiday(True)
        self.page(0)
        result = self.refresh(today_minutes=90)
        require(result["state"]["rule_source"] == "statutory_holiday", "fixture holiday did not override week")
        self.plan(0, overlay=24)
        self.action(button="A")  # Enable today's default 60-minute date range.
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_scheduled_override", before)
        self.wait_ui(overlay=0)
        self.page(0)
        self.refresh(today_minutes=60)
        self.today(150)
        require(read(self.app / "rules.json")["scheduled_override_enabled"] is True, "today destroyed date plan")
        self.today_action(3, "restore_today_policy")
        self.refresh(today_minutes=60)
        self.plan(0, overlay=24)
        self.action(button="A")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_scheduled_override", before)
        self.wait_ui(overlay=0)
        self.page(0)
        self.refresh(today_minutes=90)
        self.holiday(False)
        self.page(0)
        self.refresh(today_minutes=180)
        self.checked("priority_journey", ["holiday overrides week", "date range overrides holiday", "today overrides date range",
                                         "clearing each layer restores underlying policy"])

    def holiday(self, enabled: bool) -> None:
        self.plan(1, page=2)
        self.action(button="A")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_holiday_policy", before)
        require(read(self.app / "rules.json")["holiday_enabled"] is enabled, "holiday toggle did not persist")
        self.action(button="B")
        self.wait_ui(plan_page=0)

    def buffer_journey(self) -> None:
        self.page(0)
        self.wait_ui(today_minutes=180)
        before = self.ids()
        self.action(target="quick_add_0")
        self.wait_ui(overlay=3, waiting=False, selected_index=1, today_quick_add_option=0)
        self.confirm()
        self.submitted("add_today_minutes", before)
        self.refresh(today_minutes=195)
        grants = [read(path) for path in (self.app / "results").glob("*.json") if path.stem not in before]
        require(sum(row.get("type") == "add_today_minutes" for row in grants) == 1, "expected exactly one +15 grant")
        self.plan(6, overlay=25)
        self.action(button="Right")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_autonomy_policy", before)
        self.wait_ui(overlay=0)
        self.action(button="B")
        self.wait_ui(view=0, overlay=0, daily_buffer_available=True)
        before = self.ids()
        self.action(target="child_buffer")
        self.submitted("claim_daily_buffer", before)
        self.wait_ui(view=0, overlay=0, daily_buffer_claimed=True, daily_buffer_available=False, today_minutes=200)
        rules = (self.app / "rules.json").read_bytes()
        before = self.ids()
        self.action(target="child_buffer")  # Explicit attempt through the disabled product entry.
        self.wait_ui(daily_buffer_available=False)
        require((self.app / "rules.json").read_bytes() == rules, "disabled second claim changed allowance")
        require(not any(read(p).get("type") == "claim_daily_buffer"
                        for p in (self.app / "results").glob("*.json") if p.stem not in before),
                "disabled second claim submitted a transaction")
        self.checked("buffer_journey", ["quick grant 180 to 195", "child claims five minutes once",
                                       "claimed entry is disabled without another request"])

    def wait_policy(self, seconds: int, **expected: object) -> None:
        end = min(self.deadline, time.monotonic() + seconds)
        while time.monotonic() < end:
            self.bounded()
            if all(self.observe()["ui"].get(k) == v for k, v in expected.items()):
                return
            time.sleep(2)
            self.refresh()
        require(False, f"natural simulated policy deadline exceeded: {expected}")

    def eye_journey(self) -> None:
        self.plan(4, page=4)
        self.wait_ui(eye_resting=False, overlay=0, waiting=False)
        # From the master switch, Up wraps to Save and then to Rules while idle.
        for _ in range(2):
            self.action(button="Up")
            self.wait_ui(plan_page=4, overlay=0, waiting=False)
        self.action(button="A")
        self.wait_ui(plan_page=4, overlay=49, waiting=False)
        self.capture("eye-policy-guide")
        self.action(button="B")
        self.wait_ui(plan_page=4, overlay=0, waiting=False)
        self.action(target="eye_master")
        before = self.ids()
        self.action(button="Plus", hold_ms=600)
        self.submitted("set_eye_care_policy", before)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.page(0)
        # Enable establishes its baseline on a scheduler minute. The one-minute
        # threshold may then be seen just below 60 s and need the next minute.
        self.wait_policy(205, eye_resting=True)
        self.capture("eye-natural-rest")
        self.wait_policy(85, eye_resting=False, restricted_now=0)
        self.capture("eye-natural-recovery")
        self.plan(4, page=4)
        self.action(target="eye_master")
        before = self.ids()
        self.action(button="Plus", hold_ms=600)
        self.submitted("set_eye_care_policy", before)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.checked("eye_journey", ["rules dialog opens and closes", "saved one-minute cycle naturally enters rest",
                                    "natural deadline restores simulated availability", "disable persists"],
                     rules_dialog_checked=True)

    def bedtime_journey(self) -> None:
        self.today(1)
        self.refresh(daily_restriction_active=True, restricted_now=1)
        self.plan(3, page=3)
        self.action(target="bedtime_master")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_bedtime_policy", before)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.page(0)
        # The in-process bridge does not rescan the SD queue. Bedtime entry is
        # enforced by the next natural scheduler minute, not the save receipt.
        self.wait_policy(85, bedtime_active=True, bedtime_skipped=False, restricted_now=1)
        self.refresh(bedtime_active=True, bedtime_skipped=False, daily_restriction_active=True, restricted_now=1)
        self.capture("daily-and-bedtime")
        before = self.ids()
        self.action(target="card_4")
        self.wait_ui(overlay=22)
        self.enter_pin("110")
        self.confirm()
        self.submitted("skip_bedtime", before)
        self.refresh(bedtime_skipped=True, daily_restriction_active=True, restricted_now=1)
        self.capture("daily-after-bedtime-skip")
        self.today_action(2, "disable_today_limit")
        self.refresh(bedtime_skipped=True, daily_restriction_active=False, restricted_now=0)
        self.plan(3, page=3)
        self.action(target="bedtime_master")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_bedtime_policy", before)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.checked("bedtime_journey", ["normal UI activates fixture window with concurrent daily exhaustion",
                                        "PIN skip preserves daily restriction", "unlimited clears the last reason",
                                        "disable saves without recovery failure"], concurrent_daily_checked=True)

    def dock_journey(self) -> None:
        self.today_action(2, "disable_today_limit")
        self.refresh(daily_restriction_active=False, unrestricted_today=1)
        self.plan(5, page=5)
        self.action(target="dock_1")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_dock_policy", before)
        self.wait_ui(overlay=0)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.page(0)
        self.refresh(daily_restriction_active=False, dock_restriction_active=True, restricted_now=1)
        self.capture("dock-on-unlimited")
        self.today(1)
        self.refresh(daily_restriction_active=True, dock_restriction_active=True, restricted_now=1)
        self.capture("daily-and-dock")
        # The quick card is disabled; the editor can still reach the backend's
        # explicit dock_active rejection. It must not change persisted rules.
        rules = (self.app / "rules.json").read_bytes()
        self.page(0)
        self.action(target="card_0")
        self.wait_ui(overlay=20)
        self.action(button="R")
        before = self.ids()
        self.action(button="Plus")
        self.wait_ui(overlay=3, waiting=False)
        self.confirm()
        denied = self.wait_receipt("disable_today_limit", before)
        require(denied["status"] == "error" and denied.get("error", {}).get("code") == 326,
                "unlimited bypassed active dock policy")
        self.wait_ui(overlay=0, waiting=False)
        require((self.app / "rules.json").read_bytes() == rules, "rejected unlimited changed daily policy")
        self.capture("unlimited-rejected-while-dock")
        self.today(180)
        self.refresh(daily_restriction_active=False, dock_restriction_active=True, restricted_now=1)
        self.capture("dock-remains-after-daily-clear")
        self.plan(5, page=5)
        before = self.ids()
        self.action(target="dock_7")  # Existing Eden-only simulated TV button.
        self.submitted("status", before)
        docked = self.refresh(dock_restriction_active=False, restricted_now=0)
        require(docked["state"]["dock"]["operation_mode"] == "docked", "simulated TV did not report docked mode")
        before = self.ids()
        self.action(target="dock_8")
        self.submitted("status", before)
        undocked = self.refresh(dock_restriction_active=True, restricted_now=1)
        require(undocked["state"]["dock"]["operation_mode"] == "undocked", "simulated handheld did not report undocked mode")
        before = self.ids()
        self.action(target="dock_4")
        self.wait_ui(overlay=22)
        self.enter_pin("110")
        self.confirm()
        self.submitted("waive_dock_policy_today", before)
        self.refresh(dock_restriction_active=False, restricted_now=0)
        self.action(target="dock_0")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_dock_policy", before)
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.today_action(3, "restore_today_policy")
        self.checked("dock_journey", ["dock restricts an unlimited daily policy", "daily and dock reasons coexist",
                                     "unlimited is explicitly rejected while dock blocks", "setting daily quota clears daily reason only",
                                     "simulated TV and handheld switch reasons", "PIN waiver and disable restore"])

    def backup_journey(self) -> None:
        self.page(4)
        self.action(target="card_3")
        self.wait_ui(overlay=44)
        before = self.ids()
        self.action(target="backup_13")
        self.wait_ui(overlay=22)
        self.enter_pin("110")
        self.confirm()
        self.submitted("create_config_backup", before)
        self.wait_ui(overlay=44, config_backup_ready=True)
        self.action(button="B")
        self.wait_ui(overlay=0)
        self.weekly(240)
        self.page(4)
        self.action(target="card_3")
        self.wait_ui(overlay=44, config_backup_ready=True)
        self.action(target="backup_17")
        self.action(target="backup_12")
        self.wait_ui(config_groups=0)
        self.action(target="backup_0")
        self.wait_ui(config_groups=1)
        ledger = (self.app / "ledger/used_nonces.jsonl").read_bytes()
        before = self.ids()
        self.action(target="backup_14")
        self.wait_ui(overlay=22)
        self.enter_pin("110")
        self.wait_ui(overlay=3, confirm_hold_required=True)
        self.confirm()
        self.submitted("restore_config_backup", before)
        self.wait_ui(overlay=44)
        rules = read(self.app / "rules.json")
        require(rules["week"][self.weekday]["minutes"] == 180 and rules["daily_buffer_minutes"] == 5,
                "selective restore did not merge only selected week")
        require((self.app / "ledger/used_nonces.jsonl").read_bytes() == ledger, "restore refunded consumed nonce")
        self.action(button="B")
        self.wait_ui(overlay=0)
        # Exercise the unified 3-in-1 Grant Hub main page without redundant PIN prompts.
        self.page(2)
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=0, grant_qr_visible=False, selected_index=0)
        self.capture("grant-main-masked")
        self.action(button="A")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=0, grant_qr_visible=True)
        self.capture("grant-main-qr")
        self.action(button="Down")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=1, grant_qr_visible=False, selected_index=1)
        self.capture("grant-main-file")
        self.action(button="Down")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=2, grant_qr_visible=False, selected_index=2)
        self.action(button="Plus")
        self.wait_ui(parent_page=2, overlay=0, grant_hub_mode=2, grant_has_code=True)
        self.capture("grant-main-local")
        self.action(target="grant_aux_1")
        self.wait_ui(overlay=6, overlay_selection=0)
        self.capture("grant-settings-2x2")
        self.action(button="B")
        self.wait_ui(parent_page=2, overlay=0)
        self.checked("backup_journey", ["UI creates archive", "week changed after backup", "PIN and hold restore only week",
                                       "buffer policy and consumed nonce survive selective restore",
                                       "unified Grant Hub main page switches 3 modes, issues local code and opens 2x2 settings without extra PIN"])

    def business_reopen(self) -> None:
        before_rules = read(self.app / "rules.json")
        ledger = digest(self.app / "ledger/used_nonces.jsonl")
        before_reopen_ids = self.ids()
        self.stop()
        self.start()
        self.wait_ui(view=0, overlay=0, daily_buffer_claimed=True, daily_buffer_available=False, today_minutes=180)
        require(read(self.app / "rules.json") == before_rules, "reopen changed saved policies")
        require(digest(self.app / "ledger/used_nonces.jsonl") == ledger, "reopen lost consumed nonce")
        config = read(self.app / "config.json")
        require(config["theme"] == "dark" and config["ui_language"] == "en", "reopen lost preferences")
        extra: dict[str, object] = {}
        summary_seed_path = self.output / "fixtures/daily-summary-seed.json"
        if summary_seed_path.is_file():
            seed = read(summary_seed_path)
            reopen_status = self.wait_receipt("status", before_reopen_ids)
            require(reopen_status.get("status") == "ok", "reopen automatic status failed")
            save(self.output / "stats-evidence/reopen-status.json", reopen_status)
            history_file = self.app / "stats/daily-summaries.jsonl"
            current_file = self.app / "stats/daily-summaries-current.jsonl"
            today = reopen_status["state"]["day_index"]
            verify_daily_summary_evidence(history_file, current_file, reopen_status, seed, today, require_latest=False)
            require(digest(history_file) == self.summary_history_sha256,
                    "archived daily-summaries.jsonl changed during same-day operations")
            extra["summary_history_sha256"] = self.summary_history_sha256
            extra["reopen_status_id"] = reopen_status["request_id"]
        self.checked("business_reopen", ["normal close/reopen preserves saved week and restored policies",
                                        "claimed buffer remains unavailable", "nonce ledger remains consumed"],
                     ledger_sha256=ledger, **extra)

    def select_language(self, language: str) -> None:
        self.page(0)
        self.action(target="header_language")
        selection = self.wait_ui(overlay=37)["ui"]["overlay_selection"]
        desired = ("system", "zh-Hans", "zh-Hant", "en").index(language)
        for offset in range(1, (desired - selection) % 4 + 1):
            self.action(button="Right")
            self.wait_ui(overlay=37, overlay_selection=(selection + offset) % 4)
        self.action(button="A")
        self.wait_ui(overlay=0)
        require(read(self.app / "config.json")["ui_language"] == language, "language preference did not persist")

    def preferences_journey(self) -> None:
        config = self.app / "config.json"
        self.page(3)
        self.action(target="card_5")
        self.wait_ui(overlay=21, overlay_selection=0)
        # Both radio groups preview live but write nothing until A commits them together.
        self.action(button="Right")
        self.wait_ui(overlay_selection=1)
        self.action(button="Down")
        self.wait_ui(overlay_selection=3)
        self.action(button="Down")
        self.wait_ui(overlay_selection=5)
        require(read(config)["theme"] == "system" and read(config)["theme_style"] == "slate",
                "theme preview wrote config before confirm")
        self.action(button="A")
        self.wait_ui(overlay=0)
        saved = read(config)
        require(saved["theme"] == "light" and saved["theme_style"] == "teal",
                "theme mode and style were not saved together")
        self.capture("preference-light")
        self.action(target="card_5")
        self.wait_ui(overlay=21, overlay_selection=1)
        self.action(button="Right")
        self.wait_ui(overlay_selection=2)
        self.action(button="A")
        self.wait_ui(overlay=0)
        require(read(config)["theme"] == "dark" and read(config)["theme_style"] == "teal",
                "dark theme did not persist with the chosen style")
        self.capture("preference-dark")
        # B discards a pending draft and restores the saved appearance.
        self.action(target="card_5")
        self.wait_ui(overlay=21, overlay_selection=2)
        self.action(button="Right")
        self.wait_ui(overlay_selection=0)
        self.action(button="B")
        self.wait_ui(overlay=0)
        require(read(config)["theme"] == "dark", "discarded theme draft reached config")
        # TV-mode / controller navigation to UI Language from Security & Preferences bottom bar.
        self.action(button="Down")
        self.wait_ui(parent_page=3, selected_index=6, overlay=0)
        self.capture("settings-language-focused")
        self.action(button="A")
        self.wait_ui(overlay=37)
        self.action(button="B")
        self.wait_ui(overlay=0, parent_page=3, selected_index=6)
        self.action(button="Up")
        self.wait_ui(parent_page=3, selected_index=5)
        # Exercise the dual-tab Family Activity / Usage Statistics dialog with timeline data.
        self.action(target="card_3")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_available=True,
                     usage_history_range=0, usage_history_selected_offset=0)
        self.capture("usage-stats-7d")
        self.action(button="ZL")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_selected_offset=1)
        self.action(button="ZL")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_selected_offset=2)
        self.capture("usage-stats-day2")
        self.action(button="ZR")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_selected_offset=1)
        self.action(button="ZR")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_selected_offset=0)
        self.action(button="Y")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_range=1)
        self.capture("usage-stats-30d")
        self.action(button="Y")
        self.wait_ui(overlay=26, activity_overlay_tab=0, usage_history_range=0)
        self.action(button="R")
        self.wait_ui(overlay=26, activity_overlay_tab=1)
        self.capture("activity-log-tab")
        self.action(button="Y")
        self.wait_ui(overlay=26, activity_overlay_tab=1)
        self.action(button="L")
        self.wait_ui(overlay=26, activity_overlay_tab=0)
        self.action(button="B")
        self.wait_ui(overlay=0, parent_page=3)
        # TV-mode / controller navigation to header language pill on Parent Today.
        self.page(0)
        self.action(button="Up")
        self.wait_ui(parent_page=0, selected_index=1)
        self.action(button="Up")
        self.capture("today-header-language-focused")
        self.action(button="A")
        self.wait_ui(overlay=37)
        self.action(button="B")
        self.wait_ui(overlay=0, parent_page=0)
        self.action(button="Down")
        self.wait_ui(parent_page=0, selected_index=1)
        # TV-mode / controller navigation to header language pill on Child Home + switch to English.
        self.action(button="B")
        self.wait_ui(view=0, overlay=0)
        self.action(button="Up")
        self.capture("child-header-language-focused")
        self.action(button="A")
        selection = self.wait_ui(overlay=37)["ui"]["overlay_selection"]
        desired = ("system", "zh-Hans", "zh-Hant", "en").index("en")
        for offset in range(1, (desired - selection) % 4 + 1):
            self.action(button="Right")
            self.wait_ui(overlay=37, overlay_selection=(selection + offset) % 4)
        self.action(button="Plus")
        self.wait_ui(overlay=0)
        require(read(config)["ui_language"] == "en", "language preference did not persist")
        self.capture("preference-english")
        self.checked("preferences_journey", ["theme mode and style preview without writing config",
                                            "A saves both radio groups together and B discards the draft",
                                            "usage statistics and activity log dual-tab overlay switches ranges, days, tabs and filters",
                                            "controller navigation opens UI language from settings bar, today header, and child header",
                                            "language switch persists and keeps navigation usable"],
                     usage_overlay_checked=True)
