from __future__ import annotations

from datetime import date, datetime, timezone
import hashlib
import json
from pathlib import Path
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from run_e2e import Client, JsonObject


DAY_EPOCH = date(2020, 1, 1)
LIMIT = 1  # PTC_PCTL_TARGET_LIMIT
BLOCKED = 3  # PTC_PCTL_TARGET_BLOCKED


def seed_time_rules(root: Path, *, bedtime: bool) -> None:
    path = root / "rules.json"
    rules = json.loads(path.read_bytes())
    rules.update(bedtime_enabled=bedtime, eye_care_enabled=False, force_docked=False)
    rules["school"]["enabled"] = False
    # Sun through Sat. Distinct consecutive quotas reveal stale PCTL settings.
    rules["week"] = [{"mode": "limit", "minutes": minutes}
                     for minutes in (55, 65, 60, 95, 120, 70, 80)]
    rules["bedtime_week"][3] = {"enabled": True, "start_minute": 1320, "end_minute": 480}
    path.write_text(json.dumps(rules), encoding="utf-8")


def advance_clock(client: Client, origin: int, local_time: str) -> int:
    # The POSIX Host fixture interprets its injected wall clock in UTC.
    when = datetime.fromisoformat(local_time).replace(tzinfo=timezone.utc)
    client.set_clock(int(when.timestamp()) - origin)
    client.handshake()
    return (when.date() - DAY_EPOCH).days


def submit(client: Client, request_id: str, kind: str, day: int,
           arguments: JsonObject | None = None, *, rules_hash: str = "",
           error: bool = False) -> JsonObject:
    result = client.action(request_id, kind, arguments, day=day, rules_hash=rules_hash).receipt(
        request_id, kind, error=error)
    assert result["completed_at"] == client.now, (request_id, result["completed_at"], client.now)
    assert result == json.loads((client.root / "results" / f"{request_id}.json").read_bytes()), request_id
    return result


def check_point(client: Client, label: str, day: int, minutes: int, *, source: str = "weekly",
                calendar_type: str = "ordinary", bedtime_id: int = 0) -> JsonObject:
    # The queued status is processed before enforcement in the same scheduler
    # tick. Check its date, then check enforcement on disk before the fresh readback.
    result = submit(client, f"time-{label}", "status", day)
    assert result["state"]["day_index"] == day, label
    blocked = bedtime_id != 0
    start_day = bedtime_id >> 16
    expected = (day, BLOCKED if blocked else LIMIT, 0 if blocked else minutes)
    runtime = json.loads((client.root / "state.json").read_bytes())
    actual = (runtime["last_enforced_day_index"], runtime["last_enforced_mode"],
              runtime["last_enforced_minutes"])
    assert actual == expected, (label, actual, expected)
    assert runtime["bedtime_enforced"] is blocked, (label, runtime)
    assert (runtime["bedtime_window_instance_id"], runtime["bedtime_start_day_index"]) == (
        bedtime_id, start_day), (label, runtime)
    assert runtime["apply_pending_confirmation"] is False, (label, runtime)
    assert not (client.root / "recovery" / "active").exists(), label

    view = client.dashboard()
    state = view["state"]
    assert view["remote"]["server_time"] == client.now and state["day_index"] == day, label
    assert view["disable_flag_present"] is False, label
    assert state["calendar_covered"] and state["calendar_day_type"] == calendar_type, (label, state)
    assert state["rule_source"] == source, (label, state)
    today = view["rules_summary"]["today"]
    assert today == state["forecast"][0], (label, today)
    assert (today["day_index"], today["mode"], today["rule_source"], today["minutes"]) == (
        day, LIMIT, source, minutes), (label, today)
    assert state["remaining_available"] is True, (label, state)
    readback = (state["limited_today"], state["blocked_today"], state["remaining_minutes"])
    expected_readback = (0, 1, 0) if blocked else (1, 0, minutes)
    assert readback == expected_readback, (label, readback, expected_readback)
    bedtime = state["bedtime"]
    assert bedtime["active"] is blocked and state["restriction_reasons"]["bedtime"] is blocked, (label, state)
    assert bedtime["recovery_phase"] == ("restricted" if blocked else "idle"), (label, bedtime)
    assert (bedtime["window_instance_id"], bedtime["start_day_index"]) == (bedtime_id, start_day), (label, bedtime)
    return view


def test_today_rollover(client: Client) -> None:
    origin = client.now
    day = advance_clock(client, origin, "2026-09-30T23:59:59")
    view = check_point(client, "weekly-before-adjustment", day, 95)
    rules_path = client.root / "rules.json"
    submit(client, "time-holiday-policy", "set_holiday_policy", day, {
        "enabled": True, "holiday_rule": {"mode": "limit", "minutes": 180},
        "makeup_workday_rule": {"mode": "limit", "minutes": 45},
    }, rules_hash=view["rules_sha256"])
    submit(client, "time-schedule", "set_scheduled_override", day, {
        "enabled": True, "start_day_index": day, "end_day_index": day + 1,
        "rule": {"mode": "limit", "minutes": 85},
    }, rules_hash=client.dashboard()["rules_sha256"])
    check_point(client, "scheduled-before-adjustment", day, 85, source="scheduled_override")
    adjusted = submit(client, "time-adjust-today", "set_today_limit", day, {"minutes": 135})
    assert adjusted["state"]["remaining_minutes"] == 135, adjusted
    check_point(client, "today-before-midnight", day, 135, source="today_override")
    rules = rules_path.read_bytes()
    saved = json.loads(rules)
    assert saved["today_override_present"] is True and saved["today_override_day_index"] == day
    assert saved["today_override_minutes"] == 135
    rules_hash = hashlib.sha256(rules).hexdigest()

    new_day = advance_clock(client, origin, "2026-10-01T00:00:00")
    assert new_day == day + 1
    stale = "time-stale-yesterday"
    client.action(stale, "set_today_limit", {"minutes": 200}, day=day).json(409, 103, "request_expired")
    client.result(stale).json(404, reason="not_found")
    assert not (client.root / "inbox" / "done" / f"{stale}.json").exists()
    view = check_point(client, "midnight", new_day, 85, source="scheduled_override",
                       calendar_type="statutory_holiday")
    assert view["rules_sha256"] == rules_hash and rules_path.read_bytes() == rules

    for local_time, label, source, minutes, calendar_type in (
        ("2026-10-02T00:00:00", "holiday-after-schedule", "statutory_holiday", 180, "statutory_holiday"),
        ("2026-10-09T23:59:59", "ordinary-workday", "weekly", 70, "ordinary"),
        ("2026-10-10T00:00:00", "makeup-workday", "makeup_workday", 45, "makeup_workday"),
    ):
        new_day = advance_clock(client, origin, local_time)
        view = check_point(client, label, new_day, minutes, source=source, calendar_type=calendar_type)
        assert view["rules_sha256"] == rules_hash and rules_path.read_bytes() == rules, label


def test_overnight_bedtime(client: Client) -> None:
    origin = client.now
    snapshot = client.root / "backups" / "bedtime_pctl_snapshot.json"
    active = client.root / "backups" / "bedtime_active.json"
    start_day = advance_clock(client, origin, "2026-10-20T20:59:59")
    check_point(client, "before-bedtime", start_day, 60)
    assert not snapshot.exists() and not active.exists()

    day = advance_clock(client, origin, "2026-10-20T21:00:00")
    assert day == start_day
    instance = (start_day << 16) | (21 * 60)
    check_point(client, "bedtime-start", start_day, 60, bedtime_id=instance)
    captured = snapshot.read_bytes()
    metadata = active.read_bytes()
    assert json.loads(metadata) == {"version": 1, "window_instance_id": instance,
                                    "start_day_index": start_day, "captured_at": client.now}

    for local_time, label in (("2026-10-21T00:00:00", "bedtime-midnight"),
                              ("2026-10-21T06:59:59", "bedtime-before-end")):
        day = advance_clock(client, origin, local_time)
        assert day == start_day + 1
        bedtime = check_point(client, label, day, 95, bedtime_id=instance)["state"]["bedtime"]
        assert (bedtime["start_minute"], bedtime["end_minute"]) == (21 * 60, 7 * 60), bedtime
        assert snapshot.read_bytes() == captured and active.read_bytes() == metadata, label

    denied = submit(client, "time-overnight-add", "add_today_minutes", day, {"minutes": 15}, error=True)
    error = denied["error"]
    assert (error["code"], error["reason"]) == (317, "bedtime_active"), error

    day = advance_clock(client, origin, "2026-10-21T07:00:00")
    assert day == start_day + 1
    bedtime = check_point(client, "bedtime-end", day, 95)["state"]["bedtime"]
    assert bedtime["next_available"] is True, bedtime
    assert (bedtime["next_start_day_index"], bedtime["next_start_minute"], bedtime["next_end_minute"]) == (
        day, 22 * 60, 8 * 60), bedtime
    assert not snapshot.exists() and not active.exists()
