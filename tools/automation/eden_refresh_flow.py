"""Release-time navigation refresh checks using normal Eden input and receipts."""
from __future__ import annotations

from pathlib import Path
import time

from tools.automation.eden_main_flow import MainFlow
from tools.automation.eden_runner import decode, digest, quick_add_wait, read, require, save

REFRESH_SCENARIOS = ("setup", "navigation_refresh", "refresh_reopen")
STAGES = ("baseline", "cached", "manual", "idle_begin", "idle_end", "expired")
QUICK_EXITS = {"leave": ("B", 0, 0), "tab": ("R", 1, 1), "failure": (None, 1, 0)}


def validate_quick_add(rows: dict, receipts: dict) -> None:
    previous = rows["expired"]
    for name, (button, view, page) in QUICK_EXITS.items():
        if button:
            pending = rows[name + "-pending"]
            require(quick_add_wait(pending["ui"]) and pending["instance"] == previous["instance"] and
                    pending["sequence"] > previous["sequence"], "navigation missed the pending +30 refresh")
            previous = pending
        detached = rows[name + "-cleared"]
        returned = rows[name + "-refreshed"]
        for row, target, tab in ((detached, view, page), (returned, 1, 0)):
            ui = row["ui"]
            require(row["instance"] == previous["instance"] and row["sequence"] > previous["sequence"] and
                    ui["view"] == target and ui["parent_page"] == tab and ui["overlay"] == 0 and
                    ui["quick_add_refresh_pending"] is False and ui["waiting"] is False and ui["today_minutes"] == 1,
                    "cancelled quick-add selection survived navigation, failure or a later status")
            previous = row
        ids = [detached["late_id"], returned["refresh_id"]] if button else [returned["refresh_id"]]
        for key in ids:
            require(key in receipts and receipts[key]["request_id"] == key and
                    receipts[key]["type"] == "status" and receipts[key]["status"] == "ok",
                    "missing late or follow-up status")
    ids = [row[key] for row in rows.values() for key in ("late_id", "refresh_id") if key in row]
    require(len(set(ids)) == len(ids) and not set(ids).intersection(rows["expired"]["result_ids"]),
            "quick-add evidence reuses an old status")


def validate_stages(stages: dict[str, dict], receipts: dict[str, dict]) -> None:
    require(set(stages) == set(STAGES), "refresh stage set differs")
    first = stages["baseline"]
    previous = None
    for name in STAGES:
        row = stages[name]
        require(type(row["host_monotonic_ns"]) is int and row["host_monotonic_ns"] > 0 and
                type(row["sequence"]) is int and row["sequence"] > 0 and
                isinstance(row["instance"], str) and bool(row["instance"]) and
                isinstance(row["result_ids"], list) and len(set(row["result_ids"])) == len(row["result_ids"]),
                "invalid refresh clock or result inventory")
        require(row["instance"] == first["instance"] and row["rules_sha256"] == first["rules_sha256"] and
                row["config_sha256"] == first["config_sha256"] and row["ledger_sha256"] == first["ledger_sha256"],
                "navigation changed business data or instance")
        require(row["ui"]["view"] == 1 and row["ui"]["overlay"] == 0 and row["ui"]["waiting"] is False and
                row["ui"]["restricted_now"] == 1 and row["ui"]["today_minutes"] == 1 and
                row["ui"]["parent_page"] == (1 if name.startswith("idle_") else 0),
                "refresh checkpoint is not the expected visible page")
        if previous:
            require(row["host_monotonic_ns"] > previous["host_monotonic_ns"] and
                    row["sequence"] > previous["sequence"] and
                    set(previous["result_ids"]) <= set(row["result_ids"]), "refresh evidence regressed")
        require(all(key in receipts and receipts[key]["request_id"] == key for key in row["result_ids"]),
                "refresh inventory lacks an original receipt")
        previous = row
    require(first["result_ids"] == stages["cached"]["result_ids"], "cached navigation submitted a request")
    require(stages["manual"]["result_ids"] == stages["idle_begin"]["result_ids"] ==
            stages["idle_end"]["result_ids"], "idle plan page submitted a request")
    require(stages["idle_end"]["host_monotonic_ns"] - stages["idle_begin"]["host_monotonic_ns"] >=
            122_000_000_000, "stale interval is too short")
    times = []
    for before, after in (("cached", "manual"), ("idle_end", "expired")):
        added = set(stages[after]["result_ids"]) - set(stages[before]["result_ids"])
        require(len(added) == 1, "refresh must have exactly one new receipt")
        rows = [receipts[key] for key in added]
        require(all(row.get("type") == "status" and row.get("status") == "ok" and
                    type(row.get("completed_at")) is int for row in rows), "refresh receipt is invalid")
        times.append(max(row["completed_at"] for row in rows))
    require(times[1] - times[0] >= 121, "guest receipt clocks do not prove expiry")


def verify_refresh(output: Path) -> None:
    stages = {name: read(output / f"refresh-evidence/{name}.json") for name in STAGES}
    receipts = {path.stem: read(path) for path in (output / "refresh-evidence/results").glob("*.json")}
    validate_stages(stages, receipts)
    originals = {}
    for name, row in stages.items():
        observed = read(output / f"refresh-evidence/{name}-ui.json")
        require(all(row[key] == observed[key] for key in ("instance", "sequence", "ui")),
                "refresh stage differs from original observation")
        originals[(observed["instance"], observed["sequence"])] = observed
        for field in ("rules", "config", "ledger"):
            path = output / f"refresh-evidence/{name}-{field}.raw"
            require((digest(path) if path.exists() else None) == row[f"{field}_sha256"],
                    "navigation business snapshot differs")
    if "quick_add_refresh_pending" in stages["expired"]["ui"]:
        rows = {"expired": stages["expired"]}
        for name, (button, _, _) in QUICK_EXITS.items():
            for suffix in (("pending", "cleared", "refreshed") if button else ("cleared", "refreshed")):
                key = f"{name}-{suffix}"
                row = read(output / f"refresh-evidence/{key}.json")
                rows[key] = row
                originals[(row["instance"], row["sequence"])] = {
                    k: v for k, v in row.items() if k not in ("late_id", "refresh_id")}
        validate_quick_add(rows, {p.stem: read(p) for p in (output / "receipts").glob("*.json")})
    found = set()
    streams = list((output / "ui-streams").glob("*.jsonl")) + [output / "app-final/support/automation-ui.jsonl"]
    for path in streams:
        with path.open("rb") as stream:
            for line in stream:
                require(len(line) <= 65536 and line.endswith(b"\n"), "incomplete refresh UI stream")
                observed = decode(line)
                key = (observed["instance"], observed["sequence"])
                if key in originals:
                    require(observed == originals[key], "refresh observation differs from raw stream")
                    found.add(key)
    require(found == set(originals), "refresh observation missing from raw stream")
    before = read(output / "checkpoints/refresh-before-reopen.json")
    after = read(output / "checkpoints/refresh_reopen.json")
    require(before["instance"] != after["instance"] and after["ui"]["view"] == 0 and
            after["ui"]["today_minutes"] == 120 and after["ui"]["restricted_now"] == 0,
            "refresh reopen does not prove usable persisted settings")
    rules = read(output / "app-final/rules.json")
    require(rules["today_override_present"] is True and rules["today_override_mode"] == "limit" and
            rules["today_override_minutes"] == 120, "refresh final rules differ")
    writes = []
    for path in (output / "receipts").glob("*.json"):
        row = read(path)
        require(row.get("request_id") == path.stem, "archived refresh receipt ID differs")
        writes.append(row)
    writes = [row for row in writes if row.get("type") == "set_today_limit"]
    require(len(writes) == 2 and len({r["request_id"] for r in writes}) == 2 and
            all(row["status"] == "ok" for row in writes), "restriction/restore receipts missing or duplicated")
    require(read(output / "assertions/refresh_reopen.json")["rules_sha256"] == digest(output / "app-final/rules.json"),
            "reopen changed persisted rules")


class RefreshFlow(MainFlow):
    def execute(self) -> None:
        self.start()
        for name in REFRESH_SCENARIOS:
            self.run_case(name, getattr(self, name))

    def refresh_snapshot(self, name: str) -> dict:
        observed = self.wait_ui(view=1, overlay=0, waiting=False)
        ids = sorted(self.ids())
        for request_id in ids:
            source = self.app / f"results/{request_id}.json"
            target = self.output / f"refresh-evidence/results/{request_id}.json"
            target.parent.mkdir(parents=True, exist_ok=True)
            raw = source.read_bytes()
            if target.exists():
                require(target.read_bytes() == raw, "original result changed during navigation")
            else:
                with target.open("xb") as stream:
                    stream.write(raw)
        row = {"host_monotonic_ns": time.monotonic_ns(), "result_ids": ids,
               **{key: observed[key] for key in ("instance", "sequence", "ui")}}
        for field, relative in (("rules", "rules.json"), ("config", "config.json"),
                                ("ledger", "ledger/used_nonces.jsonl")):
            source = self.app / relative
            target = self.output / f"refresh-evidence/{name}-{field}.raw"
            if source.exists():
                with target.open("xb") as stream:
                    stream.write(source.read_bytes())
                row[f"{field}_sha256"] = digest(target)
            else:
                require(field == "ledger", "required navigation business file missing")
                row[f"{field}_sha256"] = None
        save(self.output / f"refresh-evidence/{name}-ui.json", observed)
        save(self.output / f"refresh-evidence/{name}.json", row)
        return row

    def quick_add_invalidation(self, expired: dict) -> None:
        # The one-minute restriction keeps automatic status polling idle. The
        # isolated Eden fixture consumes one read, never a control operation.
        fixture = self.app / "support/automation-quota-status.txt"
        rows = {"expired": expired}
        before = self.ids()
        for name, (button, view, page) in QUICK_EXITS.items():
            self.wait_ui(view=1, parent_page=0, waiting=False, overlay=0, quick_add_refresh_pending=False)
            ids = self.ids()
            with fixture.open("x", encoding="ascii") as stream:
                stream.write("after_cancel" if button else "fail")
            self.action(target="quick_add_1")
            if button:
                rows[name + "-pending"] = self.wait_ui(quick_add_refresh_pending=True, waiting=True, overlay=0)
                require(self.ids() == ids, "deferred status completed before navigation")
                self.action(button=button, cancel_quick_add=True)
            cleared = self.wait_ui(view=view, parent_page=page, overlay=0, waiting=False,
                                   quick_add_refresh_pending=False)
            require(not fixture.exists(), "quick-add status did not consume the isolated fixture")
            if button:
                late = self.wait_receipt("status", ids)
                require(self.ids() - ids == {late["request_id"]}, "ambiguous delayed status")
                cleared = {**cleared, "late_id": late["request_id"]}
                self.page(0)
            else:
                require(self.ids() == ids, "failed status unexpectedly produced a receipt")
            rows[name + "-cleared"] = cleared
            follow = self.refresh(today_minutes=1, quick_add_refresh_pending=False)
            returned = self.wait_ui(view=1, parent_page=0, overlay=0, waiting=False, quick_add_refresh_pending=False)
            rows[name + "-refreshed"] = {**returned, "refresh_id": follow["request_id"]}
        require(digest(self.app / "rules.json") == expired["rules_sha256"] and
                all(read(self.app / f"results/{key}.json")["type"] == "status" for key in self.ids() - before),
                "invalidated quick add submitted a control write")
        validate_quick_add(rows, {p.stem: read(p) for p in (self.output / "receipts").glob("*.json")})
        for name, row in rows.items():
            if name != "expired":
                save(self.output / f"refresh-evidence/{name}.json", row)

    def navigation_refresh(self) -> None:
        # A normal one-minute rule below the fixture's existing usage stops auto-refresh;
        # it makes navigation requests independently observable without test hooks.
        self.today(1)
        self.refresh(today_minutes=1, restricted_now=1)
        baseline = self.refresh_snapshot("baseline")
        self.capture("refresh-baseline")
        for _ in range(3):
            self.page(1)
            self.page(0)
        cached = self.refresh_snapshot("cached")
        require(cached["result_ids"] == baseline["result_ids"], "cached navigation submitted a request")
        self.capture("refresh-cached")
        self.refresh(today_minutes=1, restricted_now=1)
        self.refresh_snapshot("manual")
        self.capture("refresh-manual")
        self.page(1)
        idle = self.refresh_snapshot("idle_begin")
        until = time.monotonic() + 122
        while time.monotonic() < until:
            self.bounded()
            self.wait_ui(view=1, parent_page=1, overlay=0, waiting=False)
            time.sleep(1)
        idle_end = self.refresh_snapshot("idle_end")
        require(idle_end["result_ids"] == idle["result_ids"], "idle plan page submitted a request")
        before = set(idle["result_ids"])
        self.page(0)
        require(self.wait_receipt("status", before)["status"] == "ok", "expired navigation did not refresh")
        self.refresh_snapshot("expired")
        self.capture("refresh-expired")
        stages = {name: read(self.output / f"refresh-evidence/{name}.json") for name in STAGES}
        receipts = {path.stem: read(path) for path in (self.output / "refresh-evidence/results").glob("*.json")}
        validate_stages(stages, receipts)
        self.quick_add_invalidation(stages["expired"])
        self.today(120)
        self.refresh(today_minutes=120, restricted_now=0)
        self.checked("navigation_refresh", ["three page round trips issue no requests or business writes",
                     "Y refresh obtains a new successful status", "expired navigation refreshes after 122 seconds",
                     "leaving, tab switching and failed +30 refresh discard the selection across later receipts",
                     "normal confirmation restores a usable limit without duplicate writes"])

    def refresh_reopen(self) -> None:
        self.capture("refresh-before-reopen")
        rules = digest(self.app / "rules.json")
        self.reopen()
        self.wait_ui(view=0, overlay=0, waiting=False, today_minutes=120, restricted_now=0)
        require(digest(self.app / "rules.json") == rules, "reopen changed the saved rules")
        self.checked("refresh_reopen", ["normal reopen loads the saved usable allowance"], rules_sha256=rules)
