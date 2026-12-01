"""School hours through normal NRO controls and independently checked receipts."""

from __future__ import annotations

from pathlib import Path
import time

from tools.automation.eden_main_flow import MainFlow
from tools.automation.eden_runner import read, require, save

SCHOOL_SCENARIOS = ("setup", "school_editor", "school_exception", "school_expiry", "school_reopen")
DATE_MODE = 9
FIRST_START = 14
FIRST_END = 15
FIRST_REMOVE = 16
SECOND_START = 17
SKIP = 23
UNDO_SKIP = 24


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
