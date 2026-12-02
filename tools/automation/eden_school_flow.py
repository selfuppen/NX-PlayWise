"""School hours through normal NRO controls and independently checked receipts."""

from __future__ import annotations

from pathlib import Path
import time

from tools.automation.eden_main_flow import MainFlow
from tools.automation.eden_runner import read, require, save

SCHOOL_SCENARIOS = ("setup", "school_editor", "school_exception", "school_expiry", "school_reopen")
SCHOOL_OVERLAP_SCENARIOS = ("setup", "school_with_eye_care", "school_with_bedtime", "school_with_daily_limit",
                            "school_with_dock")
ENABLE = 7
DATE_MODE = 9
FIRST_START = 14
FIRST_END = 15
FIRST_REMOVE = 16
SECOND_START = 17
SKIP = 23
UNDO_SKIP = 24

# Each checkpoint is a fresh status or a business receipt from the actual NRO.
# The expected set identifies every active reason, including unexpected extra ones.
OVERLAP_STATES = {
    "eye-rest": ("status", {"eye_care"}),
    "school-takes-over-rest": ("set_school_policy", {"school"}),
    "school-skipped-after-rest": ("skip_school", set()),
    "school-and-bedtime": ("status", {"school", "bedtime"}),
    "bedtime-after-school-skip": ("skip_school", {"bedtime"}),
    "school-after-bedtime-disable": ("status", {"school"}),
    "school-and-daily": ("status", {"school", "daily_allowance"}),
    "daily-after-school-skip": ("skip_school", {"daily_allowance"}),
    "school-after-daily-adjustment": ("status", {"school"}),
    "school-and-dock": ("status", {"school", "dock"}),
    "school-dock-and-daily": ("status", {"school", "dock", "daily_allowance"}),
    "dock-after-school-skip": ("skip_school", {"dock"}),
    "no-block-after-docking": ("status", set()),
    "school-after-docking": ("clear_school_skip", {"school"}),
}
REASON_UI_FIELDS = {
    "school": "school_active", "bedtime": "bedtime_active", "eye_care": "eye_resting",
    "daily_allowance": "daily_restriction_active", "dock": "dock_restriction_active",
}


def prepare_school_overlap(rules: dict) -> None:
    rules.update(version=2, eye_care_enabled=False, eye_care_play_minutes=1, eye_care_rest_minutes=4,
                 bedtime_enabled=False, bedtime_calendar_enabled=False,
                 bedtime_week=[{"enabled": True, "start_minute": 1, "end_minute": 0} for _ in range(7)],
                 bedtime_holiday_mode="inherit", bedtime_makeup_mode="inherit", bedtime_scheduled_present=False,
                 school={"enabled": False, "pause_on_holidays": False, "days": [[[0, 1440]] for _ in range(7)],
                         "date": {"mode": 0, "start": 0, "end": 0, "windows": []}})


def check_overlap_status(name: str, row: dict) -> None:
    kind, expected = OVERLAP_STATES[name]
    reasons = row["state"]["restriction_reasons"]
    actual = {reason for reason, active in reasons.items() if active is True}
    require(row["type"] == kind and row["status"] == "ok" and actual == expected and
            row["state"]["restricted_now"] == int(bool(expected)),
            f"{name}: expected {kind} and active reasons {sorted(expected)}, got {sorted(actual)}")
    if name == "eye-rest":
        require(row["state"]["eye_care"]["rest_remaining_seconds"] >= 120, "rest handoff could be natural expiry")
    elif name in ("school-takes-over-rest", "school-skipped-after-rest"):
        require(row["state"]["eye_care"]["enabled"] and row["state"]["eye_care"]["rest_remaining_seconds"] == 0,
                "school inherited eye rest instead of resetting the enabled eye-care cycle")


def overlap_ui(name: str) -> dict[str, bool | int]:
    reasons = OVERLAP_STATES[name][1]
    return {"restricted_now": int(bool(reasons)),
            **{field: reason in reasons for reason, field in REASON_UI_FIELDS.items()}}


def verify_school_overlap(output: Path) -> None:
    receipts = {row["request_id"]: row for path in (output / "receipts").glob("*.json") if (row := read(path))}
    requests = {row["request_id"]: row for path in (output / "app-final/support").glob("automation-request-*.json")
                if (row := read(path))}
    evidence = {name: read(output / f"school-overlap/{name}.json") for name in OVERLAP_STATES}
    ids = {row["request_id"] for row in evidence.values()}
    days = {row["state"]["day_index"] for row in evidence.values()}
    require(len(ids) == len(evidence) and len(days) == 1, "overlap receipts reuse a request or cross midnight")
    school = evidence["school-takes-over-rest"]["state"]["school"]["current"]
    for name, row in evidence.items():
        request_id = row["request_id"]
        require(receipts.get(request_id) == row, f"{name}: receipt missing or altered")
        check_overlap_status(name, row)
        checkpoint = read(output / f"checkpoints/{name}.json")
        require(all(checkpoint["ui"].get(key) == expected for key, expected in overlap_ui(name).items()),
                f"{name}: UI did not show the verified restrictions")
        if row["type"] != "status":
            require(requests[request_id]["type"] == row["type"], f"{name}: no matching business request")
        if row["type"] in ("skip_school", "clear_school_skip"):
            require(requests[request_id]["payload"]["window_instance_id"] == school["id"],
                    f"{name}: skip targeted a different school period")
    rest = evidence["eye-rest"]["state"]
    takeover = evidence["school-takes-over-rest"]["state"]
    require(rest["clock"]["second_of_day"] <= takeover["clock"]["second_of_day"] <
            rest["clock"]["second_of_day"] + rest["eye_care"]["rest_remaining_seconds"],
            "school did not take over before the eye-rest deadline")
    require(evidence["school-after-docking"]["state"]["dock"]["operation_mode"] == "docked",
            "school was not independently enforced in TV mode")


def verify_school(output: Path) -> None:
    receipts = {row["request_id"]: row for path in (output / "receipts").glob("*.json") if (row := read(path))}
    requests = {row["request_id"]: row for path in (output / "app-final/support").glob("automation-request-*.json")
                if (row := read(path))}
    evidence = {name: read(output / f"school-evidence/{name}.json")
                for name in ("edited", "skipped", "restored", "shortened", "expired", "paused", "reopened")}
    for name, row in evidence.items():
        require(receipts.get(row["request_id"]) == row and row["status"] == "ok", f"{name} receipt missing or altered")
    edited, skipped, restored, shortened, expired, paused, reopened = evidence.values()
    for row in (edited, shortened, paused):
        require(row["type"] == "set_school_policy" and requests[row["request_id"]]["type"] == row["type"],
                "school policy request does not match its receipt")
    edited_policy = requests[edited["request_id"]]["payload"]["school"]
    weekday = (edited["state"]["day_index"] + 3) % 7
    original = edited["state"]["school"]["current"]
    periods = edited_policy["days"][weekday]
    require(edited_policy["enabled"] is True and len(periods) == 2 and periods[0] == [original["start"], original["end"]] and
            periods[0][1] < periods[1][0] < periods[1][1] and edited["state"]["blocked_today"] == 1,
            "saved school hours do not restrict the intended day or leave a gap")
    for row, kind in ((skipped, "skip_school"), (restored, "clear_school_skip")):
        request = requests[row["request_id"]]
        require(request["type"] == row["type"] == kind and request["payload"]["window_instance_id"] == original["id"],
                "skip or undo selected a different window")
    require(skipped["state"]["school"]["skipped"] == original and skipped["state"]["school"]["current"] is None and
            skipped["state"]["school"]["next"]["start"] == periods[1][0] and skipped["state"]["blocked_today"] == 0 and
            restored["state"]["school"]["skipped"] is None and restored["state"]["school"]["current"] == original and
            restored["state"]["blocked_today"] == 1, "skip and undo did not isolate the original period")
    boundary = shortened["state"]["school"]["current"]["end"] * 60
    require(shortened["state"]["blocked_today"] == 1 and shortened["state"]["clock"]["second_of_day"] < boundary <=
            expired["state"]["clock"]["second_of_day"] and expired["state"]["day_index"] == edited["state"]["day_index"] and
            expired["state"]["blocked_today"] == 0 and expired["state"]["school"]["current"] is None and
            expired["state"]["school"]["next"]["start"] == periods[1][0] and
            expired["state"]["forecast"][0]["minutes"] == 95, "same-day expiry did not restore the latest quota")
    require(any(row["type"] == "set_today_limit" and row["status"] == "ok" and row["state"]["blocked_today"] == 1 and
                row["state"]["forecast"][0]["minutes"] == 95 for row in receipts.values()),
            "quota change while school was active is missing")
    final = read(output / "app-final/rules.json")
    paused_policy = requests[paused["request_id"]]["payload"]["school"]
    require(final["school"] == paused_policy and paused_policy["date"]["mode"] == 1 and
            paused_policy["date"]["start"] == paused_policy["date"]["end"] == edited["state"]["day_index"] and
            paused["state"]["school"]["forecast"][0] == reopened["state"]["school"]["forecast"][0] == 0 and
            reopened["state"]["school"]["enabled"] is True, "date pause or saved school settings lost on reopening")
    before = read(output / "school-evidence/before.json")
    require({key: val for key, val in before.items() if key.startswith("bedtime_")} ==
            {key: val for key, val in final.items() if key.startswith("bedtime_")}, "school changed bedtime settings")


class SchoolFlow(MainFlow):
    def open_school(self) -> None:
        self.plan(3, page=3)
        section = self.observe()["ui"]["bedtime_section"]
        for offset in range((section - 3) % 4):
            self.action(button="L")
            self.wait_ui(bedtime_section=(section - offset - 1) % 4)
        self.wait_ui(bedtime_section=3, overlay=0, waiting=False)

    def school_receipt(self, name: str, kind: str, before: set[str]) -> dict:
        row = self.submitted(kind, before)
        save(self.output / f"school-evidence/{name}.json", row)
        return row

    def school_save(self, name: str) -> dict:
        before = self.ids()
        self.action(button="Plus")
        row = self.school_receipt(name, "set_school_policy", before)
        self.wait_ui(school_dirty=False, overlay=0)
        return row

    def school_editor(self) -> None:
        self.page(0)
        status = self.refresh()["state"]
        self.school_day = status["day_index"]
        self.school_weekday = (self.school_day + 3) % 7
        now_minute = status["clock"]["second_of_day"] // 60
        self.lunch_end = now_minute + 20
        require(self.lunch_end + 60 < 1440, "school fixture needs more than 80 minutes before midnight")
        save(self.output / "school-evidence/before.json", read(self.app / "rules.json"))
        self.open_school()
        self.action(target=f"school_field_{self.school_weekday}")
        ui = self.wait_ui(school_editor_day=self.school_weekday)["ui"]
        for count in range(ui["school_editor_count"] - 1, -1, -1):
            self.action(target=f"school_field_{FIRST_REMOVE}")
            self.wait_ui(school_editor_count=count)
        self.action(target=f"school_field_{FIRST_START}")
        self.duration(max(0, now_minute - 10))
        self.wait_ui(school_editor_count=1, overlay=0)
        self.action(target=f"school_field_{FIRST_END}")
        self.duration(now_minute + 10)
        self.wait_ui(overlay=0)
        self.action(target=f"school_field_{SECOND_START}")
        self.duration(self.lunch_end)
        self.wait_ui(school_editor_count=2, overlay=0)
        self.action(button="Minus")
        row = self.school_save("edited")
        require(row["state"]["school"]["current"] and row["state"]["blocked_today"] == 1, "school did not restrict")

    def school_exception(self) -> None:
        for name, field, kind in (("skipped", SKIP, "skip_school"), ("restored", UNDO_SKIP, "clear_school_skip")):
            before = self.ids()
            self.action(target=f"school_field_{field}")
            self.wait_ui(overlay=22)
            self.enter_pin("110")
            self.wait_ui(overlay=3)
            row = self.school_receipt(name, kind, before)
            require(row["state"]["blocked_today"] == int(name == "restored"), f"{name} did not change restriction")

    def school_expiry(self) -> None:
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.today(95)
        minute = self.refresh()["state"]["clock"]["second_of_day"] // 60
        boundary = minute + 2
        require(boundary < self.lunch_end, "school expiry scenario missed the bounded gap")
        self.open_school()
        self.action(target=f"school_field_{self.school_weekday}")
        self.wait_ui(school_editor_day=self.school_weekday)
        self.action(target=f"school_field_{FIRST_END}")
        self.duration(boundary)
        self.wait_ui(overlay=0, school_dirty=True)
        active = self.school_save("shortened")["state"]
        require(active["school"]["current"]["end"] == boundary and active["day_index"] == self.school_day,
                "configured school boundary has already passed or differs")
        seconds = boundary * 60 - active["clock"]["second_of_day"]
        require(0 < seconds <= 120, "unbounded school expiry wait")
        finish = time.monotonic() + seconds + 6
        require(finish + 25 < self.deadline, "insufficient suite time for expiry")
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.page(0)
        while time.monotonic() < finish:
            time.sleep(min(5, max(0, finish - time.monotonic())))
            self.observe()
        row = self.refresh()
        require(row["state"]["blocked_today"] == 0 and row["state"]["forecast"][0]["minutes"] == 95,
                "school expiry did not restore the new daily quota")
        save(self.output / "school-evidence/expired.json", row)

    def school_reopen(self) -> None:
        self.open_school()
        self.action(target=f"school_field_{DATE_MODE}")
        self.wait_ui(school_dirty=True, school_date_mode=1)
        row = self.school_save("paused")
        require(row["state"]["school"]["forecast"][0] == 0, "date pause did not remove today's school hours")
        self.stop()
        self.start()
        self.page(0)
        row = self.refresh(school_enabled=True)
        require(row["state"]["school"]["forecast"][0] == 0, "reopen lost the school pause")
        save(self.output / "school-evidence/reopened.json", row)
        self.open_school()
        self.wait_ui(school_date_mode=1, school_dirty=False)


class SchoolOverlapFlow(SchoolFlow):
    def overlap_checkpoint(self, name: str, row: dict) -> None:
        check_overlap_status(name, row)
        save(self.output / f"school-overlap/{name}.json", row)
        self.wait_ui(**overlap_ui(name))
        self.capture(name)

    def school_skip_action(self, *, undo: bool = False) -> dict:
        self.open_school()
        before = self.ids()
        field = UNDO_SKIP if undo else SKIP
        self.action(target=f"school_field_{field}")
        self.wait_ui(overlay=22)
        self.enter_pin("110")
        self.wait_ui(overlay=3, waiting=False)
        row = self.submitted("clear_school_skip" if undo else "skip_school", before)
        self.leave_plan_editor()
        return row

    def leave_plan_editor(self) -> None:
        self.action(button="B")
        self.wait_ui(plan_page=0)
        self.page(0)

    def toggle_eye_care(self) -> None:
        self.plan(4, page=4)
        self.action(target="eye_master")
        before = self.ids()
        self.action(button="Plus", hold_ms=600)
        self.submitted("set_eye_care_policy", before)
        self.leave_plan_editor()

    def toggle_bedtime(self) -> None:
        self.plan(3, page=3)
        section = self.observe()["ui"]["bedtime_section"]
        for target in range(section - 1, -1, -1):
            self.action(button="L")
            self.wait_ui(bedtime_section=target)
        self.wait_ui(bedtime_section=0)
        self.action(target="bedtime_master")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_bedtime_policy", before)
        self.leave_plan_editor()

    def school_with_eye_care(self) -> None:
        start = self.refresh()["state"]
        require(1 <= start["clock"]["second_of_day"] // 60 < 1425, "overlap fixture needs 15 minutes before midnight")
        self.toggle_eye_care()
        self.wait_policy(205, eye_resting=True, restricted_now=1)
        self.overlap_checkpoint("eye-rest", self.refresh(eye_resting=True))
        self.open_school()
        self.action(target=f"school_field_{ENABLE}")
        before = self.ids()
        self.action(button="Plus")
        self.overlap_checkpoint("school-takes-over-rest", self.submitted("set_school_policy", before))
        self.leave_plan_editor()
        self.overlap_checkpoint("school-skipped-after-rest", self.school_skip_action())
        self.school_skip_action(undo=True)
        self.toggle_eye_care()

    def school_with_bedtime(self) -> None:
        self.toggle_bedtime()
        self.wait_policy(85, bedtime_active=True, school_active=True)
        self.overlap_checkpoint("school-and-bedtime", self.refresh())
        self.overlap_checkpoint("bedtime-after-school-skip", self.school_skip_action())
        self.school_skip_action(undo=True)
        self.toggle_bedtime()
        self.wait_policy(85, bedtime_active=False, school_active=True)
        self.overlap_checkpoint("school-after-bedtime-disable", self.refresh())

    def school_with_daily_limit(self) -> None:
        self.today(1)
        self.overlap_checkpoint("school-and-daily", self.refresh(daily_restriction_active=True))
        self.overlap_checkpoint("daily-after-school-skip", self.school_skip_action())
        self.today(95)
        self.school_skip_action(undo=True)
        self.overlap_checkpoint("school-after-daily-adjustment", self.refresh())

    def school_with_dock(self) -> None:
        self.plan(5, page=5)
        self.action(target="dock_1")
        before = self.ids()
        self.action(button="Plus")
        self.submitted("set_dock_policy", before)
        self.leave_plan_editor()
        self.overlap_checkpoint("school-and-dock", self.refresh(dock_restriction_active=True))
        self.today(1)
        self.overlap_checkpoint("school-dock-and-daily", self.refresh(daily_restriction_active=True))
        self.today(95)
        self.overlap_checkpoint("dock-after-school-skip", self.school_skip_action())
        self.plan(5, page=5)
        before = self.ids()
        self.action(target="dock_7")
        self.submitted("status", before)
        self.leave_plan_editor()
        self.overlap_checkpoint("no-block-after-docking", self.refresh(dock_restriction_active=False))
        self.overlap_checkpoint("school-after-docking", self.school_skip_action(undo=True))
