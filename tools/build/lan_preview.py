#!/usr/bin/env python3
from __future__ import annotations

import argparse
from dataclasses import dataclass
from datetime import date, timedelta
import hashlib
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import runpy
import secrets
import select
import subprocess
import sys
import tempfile
from threading import Lock
import time
from typing import Any
from urllib.parse import urlencode
import webbrowser


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.build.build_lan_web import build_bundle
from tools.lib import ptc_token_v2


API = "/api/v1"
DEVICE = "preview-switch"
RESULTS = API + "/results/"
EPOCH = 1577836800
EPOCH_DATE = date(2020, 1, 1)
SCHOOL_INSTANCE_TAG = 1 << 38
SCENARIOS = {
    "normal": "常规计划与可用额度",
    "bedtime": "当前处于就寝时段",
    "school": "当前处于上课时段",
    "eye_care": "当前处于护眼休息",
    "dock": "掌机模式受电视规则限制",
    "disabled": "停用保护已开启",
}
RULE_EDIT_ACTIVITY = {
    "set_weekly_template": "weekly_update", "set_scheduled_override": "scheduled_update",
    "set_holiday_policy": "holiday_update", "set_autonomy_policy": "autonomy_update",
    "set_bedtime_policy": "bedtime_update", "set_school_policy": "school_update",
    "set_eye_care_policy": "eye_care_update", "set_dock_policy": "dock_update",
}
ACTIONS = {
    "status", "add_today_minutes", "set_today_limit", "disable_today_limit", "restore_today_policy",
    "skip_bedtime", "clear_bedtime_skip", "skip_school", "clear_school_skip",
    "skip_eye_care_break", "waive_dock_policy_today",
    "upsert_daily_passcode", "set_daily_passcode_enabled", "delete_daily_passcode",
    "issue_offline_code", "activate_holiday_calendar",
    *RULE_EDIT_ACTIVITY,
}
ERRORS = {
    101: (400, "bad_request"), 103: (409, "request_expired"),
    205: (200, "wrong_date"), 207: (200, "minutes_exceed_limit"),
    209: (200, "passcode_used_today"), 210: (200, "passcode_disabled"),
    211: (200, "passcode_expired"), 212: (200, "passcode_limit_reached"),
    213: (200, "passcode_duplicate"), 214: (200, "passcode_not_found"),
    215: (200, "passcode_conflicts_pin"), 216: (200, "passcode_day_not_allowed"),
    217: (200, "offline_code_quota_exhausted"),
    300: (200, "disabled"), 317: (200, "bedtime_active"),
    318: (200, "bedtime_instance_not_active"), 319: (200, "bedtime_confirmation_required"),
    321: (200, "overlay_unverified"), 322: (200, "eye_care_break_not_active"),
    323: (200, "eye_care_confirmation_required"), 324: (200, "eye_care_active"),
    326: (200, "dock_active"), 327: (200, "dock_mode_unavailable"), 328: (200, "dock_confirmation_required"),
    329: (200, "dock_date_mismatch"), 330: (200, "dock_unsupported"),
    331: (200, "school_active"), 332: (200, "school_instance_not_active"),
    500: (500, "storage_read_failed"), 502: (200, "config_invalid"),
    505: (200, "calendar_invalid"), 506: (200, "calendar_catalog_changed"),
    600: (401, "remote_auth_required"), 601: (401, "remote_auth_invalid"),
    602: (401, "remote_challenge_expired"), 603: (409, "remote_replay_detected"),
    604: (429, "remote_auth_locked"), 605: (403, "remote_request_forbidden"),
    606: (409, "remote_rules_conflict"), 607: (503, "remote_quiescing"),
}
ENVELOPE_META = ("device_id", "request_id", "timestamp", "nonce", "seq", "expected_day_index",
                 "expected_rules_sha256")
ENVELOPE_FIELDS = {*ENVELOPE_META, "envelope_version", "payload", "signature"}
REQUEST_ID = re.compile(r"[A-Za-z0-9_-]{1,79}")
HASH_FIELD = "expected_rules_sha256"
CONTAINERS = re.compile(r'"(?:[^"\\]|\\.)*"|[\[\]{}]', re.S)
SPACE = re.compile(r"[ \t\r\n]*")
Json = dict[str, Any]

# Built-in mainland China calendar in common/rules/holiday_calendar.c.
HOLIDAYS = {
    2026: {(1, 1, 3), (2, 15, 23), (4, 4, 6), (5, 1, 5), (6, 19, 21), (9, 25, 27), (10, 1, 7)},
    2027: {(1, 1, 3), (2, 5, 13), (4, 3, 5), (5, 1, 5), (6, 9, 9), (9, 15, 15), (10, 1, 7)},
}
MAKEUP_DAYS = {
    2026: {(1, 4), (2, 14), (2, 28), (5, 9), (9, 20), (10, 10)},
    2027: {(1, 31), (2, 14), (5, 8), (9, 26), (10, 9)},
}
BEDTIME_SPECIALS = {
    "bedtime_holiday": ("custom", True, 1320, 480),
    "bedtime_makeup": ("custom", True, 1260, 420),
    "bedtime_scheduled": ("inherit", False, 1260, 420),
}


def encode(value: Json) -> bytes:
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


def sign(key: bytes, text: str) -> str:
    return hmac.digest(key, text.encode("utf-8"), "sha256").hex()


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def is_hex(value: object, low: int, high: int | None = None) -> bool:
    return isinstance(value, str) and low <= len(value) <= (low if high is None else high) and (
        re.fullmatch("[a-fA-F0-9]+", value) is not None
    )


def matches_signature(provided: object, expected: str) -> bool:
    return is_hex(provided, 64) and hmac.compare_digest(provided.lower(), expected)


def integer(value: object, low: int, high: int) -> bool:
    return type(value) is int and low <= value <= high


class ProtocolError(Exception):
    def __init__(self, code: int, retry_after: int = 0) -> None:
        self.code = code
        self.retry_after = retry_after


def unique_object(pairs: list[tuple[str, Any]]) -> Json:
    values = {}
    for name, value in pairs:
        if name in values:
            raise ValueError("repeated JSON key")
        values[name] = value
    return values


def reject_constant(value: str) -> None:
    raise ValueError(value)


DECODER = json.JSONDecoder(object_pairs_hook=unique_object, parse_constant=reject_constant)


def contains_rules_hash(value: object) -> bool:
    if isinstance(value, dict):
        return HASH_FIELD in value or any(contains_rules_hash(child) for child in value.values())
    return isinstance(value, list) and any(contains_rules_hash(child) for child in value)


def calendar_day(day: int) -> tuple[bool, str]:
    current = EPOCH_DATE + timedelta(days=day)
    year, month, number = current.year, current.month, current.day
    if year not in HOLIDAYS:
        return False, "ordinary"
    if (month, number) in MAKEUP_DAYS[year]:
        return True, "makeup_workday"
    if any(month == holiday_month and start <= number <= end for holiday_month, start, end in HOLIDAYS[year]):
        return True, "statutory_holiday"
    return True, "ordinary"


def weekday(day: int) -> int:
    return (day + 3) % 7  # 2020-01-01 was Wednesday, with Sunday at index zero.


def validated_bool(value: object) -> bool:
    if not isinstance(value, bool):
        raise ProtocolError(101)
    return value


def validated_int(value: object, low: int, high: int) -> int:
    if not integer(value, low, high):
        raise ProtocolError(101)
    return value


def validated_range(start: object, end: object) -> tuple[int, int]:
    first = validated_int(start, 0, 65535)
    return first, validated_int(end, first, min(65535, first + 365))


def validated_day_rule(rule: object) -> Json:
    if not isinstance(rule, dict) or rule.get("mode") not in ("limit", "unlimited"):
        raise ProtocolError(101)
    minutes = rule.get("minutes")
    if rule["mode"] == "limit":
        minutes = validated_int(minutes, 1, 1440)
    elif not integer(minutes, 0, 65535):
        minutes = 0  # The C parser ignores invalid or absent minutes for unlimited.
    return {"mode": rule["mode"], "minutes": minutes}


def bedtime_window(enabled: bool, start: int, end: int) -> Json:
    return {"enabled": enabled, "start_minute": start, "end_minute": end}


def validated_bedtime_window(window: object, maximum: int = 65535) -> Json:
    if not isinstance(window, dict):
        raise ProtocolError(101)
    enabled = validated_bool(window.get("enabled"))
    start = validated_int(window.get("start_minute"), 0, maximum)
    end = validated_int(window.get("end_minute"), 0, maximum)
    if enabled and not 0 <= end < start < 1440:
        raise ProtocolError(101)
    return bedtime_window(enabled, start, end)


def bedtime_fields(prefix: str, mode: str, window: Json) -> Json:
    return {f"{prefix}_mode": mode, **{f"{prefix}_{key}": value for key, value in window.items()}}


def validated_bedtime(args: Json) -> Json:
    week = args.get("bedtime_days")
    if not isinstance(week, list) or len(week) != 7 or args.get("activation") not in ("immediate", "next_window"):
        raise ProtocolError(101)
    week = [validated_bedtime_window(window) for window in week]
    scheduled = validated_bool(args.get("bedtime_scheduled_present"))
    start_key, end_key = "bedtime_scheduled_start_day_index", "bedtime_scheduled_end_day_index"
    if scheduled:
        start, end = validated_range(args.get(start_key), args.get(end_key))
    else:
        start = validated_int(args.get(start_key, 0), 0, 65535)
        end = validated_int(args.get(end_key, 0), 0, 65535)
    fields = {"bedtime_enabled": validated_bool(args.get("bedtime_enabled")), "bedtime_week": week,
              "bedtime_calendar_enabled": validated_bool(args.get("bedtime_calendar_enabled")),
              "bedtime_scheduled_present": scheduled, start_key: start, end_key: end}
    special_windows = []
    for prefix, (default_mode, enabled, start, end) in BEDTIME_SPECIALS.items():
        defaults = bedtime_window(enabled, start, end)
        mode_key = f"{prefix}_mode"
        if prefix == "bedtime_scheduled" and not scheduled and mode_key not in args:
            fields.update(bedtime_fields(prefix, default_mode, defaults))
            continue
        mode = args.get(mode_key)
        if mode not in ("inherit", "disabled", "custom"):
            raise ProtocolError(101)
        window = validated_bedtime_window({
            key: args.get(f"{prefix}_{key}", value if mode != "custom" else None)
            for key, value in defaults.items()
        }, 1439)
        if mode == "custom":
            if not window["enabled"]:
                raise ProtocolError(101)
            special_windows.append(window)
        fields.update(bedtime_fields(prefix, mode, window))

    adjacent = list(zip(week, week[1:] + week[:1]))
    for special in special_windows:
        adjacent.extend((special, other) for other in week + special_windows)
        adjacent.extend((other, special) for other in week)
    if any(previous["enabled"] and following["enabled"] and previous["end_minute"] > following["start_minute"]
           for previous, following in adjacent):
        raise ProtocolError(101)
    return fields


def school_number(value: object, maximum: int) -> int:
    # cJSON accepts numeric representations such as 480.0 only when integral.
    if type(value) not in (int, float) or not 0 <= value <= maximum or value != int(value):
        raise ProtocolError(101)
    return int(value)


def school_windows(windows: object) -> list[list[int]]:
    if not isinstance(windows, list) or len(windows) > 3:
        raise ProtocolError(101)
    result = []
    previous_end = 0
    for window in windows:
        if not isinstance(window, list) or len(window) != 2:
            raise ProtocolError(101)
        start, end = (school_number(value, 1440) for value in window)
        if not previous_end <= start < end:
            raise ProtocolError(101)
        previous_end = end
        result.append([start, end])
    return result


def validated_school(school: object) -> Json:
    if not isinstance(school, dict) or not isinstance(school.get("date"), dict):
        raise ProtocolError(101)
    week, override = school.get("days"), school["date"]
    if not isinstance(week, list) or len(week) != 7:
        raise ProtocolError(101)
    mode = school_number(override.get("mode"), 2)
    start = school_number(override.get("start"), 65535)
    end = school_number(override.get("end"), 65535)
    windows = school_windows(override.get("windows"))
    if mode:
        validated_range(start, end)
    if mode == 2 and not windows:
        raise ProtocolError(101)
    return {"enabled": validated_bool(school.get("enabled")),
            "pause_on_holidays": validated_bool(school.get("pause_on_holidays")),
            "days": [school_windows(day) for day in week],
            "date": {"mode": mode, "start": start, "end": end, "windows": windows}}


def decode_object(raw: bytes) -> tuple[Json, dict[str, bytes]]:
    """Capture top-level byte spans so envelope verification never reserializes payload."""
    try:
        source = raw.decode("utf-8")
        depth = 0
        for match in CONTAINERS.finditer(source):
            char = match[0][0]
            depth += (char in "{[") - (char in "}]")
            if depth > 32:
                raise ValueError("JSON depth")
        index = SPACE.match(source, 0).end()
        if source[index] != "{":
            raise ValueError("expected object")
        value: Json = {}
        spans = {}
        index = SPACE.match(source, index + 1).end()
        if source[index] != "}":
            while True:
                name, end = DECODER.raw_decode(source, index)
                if not isinstance(name, str) or name in value:
                    raise ValueError("invalid or repeated JSON key")
                index = SPACE.match(source, end).end()
                if source[index] != ":":
                    raise ValueError("expected colon")
                start = SPACE.match(source, index + 1).end()
                value[name], end = DECODER.raw_decode(source, start)
                spans[name] = source[start:end].encode("utf-8")
                index = SPACE.match(source, end).end()
                if source[index] != ",":
                    break
                index = SPACE.match(source, index + 1).end()
        if source[index] != "}" or SPACE.match(source, index + 1).end() != len(source):
            raise ValueError("invalid JSON object terminator")
        return value, spans
    except (ValueError, IndexError, RecursionError) as error:
        raise ProtocolError(101) from error


@dataclass
class Session:
    key: bytes
    expires: int
    seq: int = 0
    from_pin: bool = False


@dataclass
class Result:
    payload_raw: bytes
    receipt: Json
    ready_at: float


class Preview:
    def __init__(self, scenario: str, page: bytes) -> None:
        self.page = page
        self.scenario = scenario
        self.secret = secrets.token_hex(32)
        self.lan_key = bytes.fromhex(sign(self.secret.encode(), f"playwise:remote:lan:v1:{DEVICE}"))
        self.challenges: dict[str, tuple[str, int]] = {}
        self.sessions: dict[str, Session] = {}
        self.nonces: dict[str, int] = {}
        self.results: dict[str, Result] = {}
        self.guard = Lock()
        self.failed = self.locked_until = 0
        self.pin_salt = secrets.token_bytes(16)
        self.pin_hash = hmac.digest(b"123456", b"PTC-PIN1" + self.pin_salt, "sha256").hex()
        self.pin_failed = self.pin_locked_until = self.device_cooldown_until = 0
        self.day = (int(time.time()) - EPOCH) // 86400
        self.minute = {"bedtime": 1270, "school": 790}.get(scenario, 720)
        self.port = 0
        self.rule_model = {
            "week": [{"mode": "limit", "minutes": 90} for _ in range(7)],
            "today_override_present": False, "today_override_day_index": 0,
            "today_override_mode": "limit", "today_override_minutes": 60,
            "scheduled_override_enabled": False, "scheduled_override_start_day_index": 0,
            "scheduled_override_end_day_index": 0, "scheduled_override_mode": "limit",
            "scheduled_override_minutes": 60, "holiday_enabled": False, "holiday_mode": "unlimited",
            "holiday_minutes": 120, "makeup_workday_mode": "limit", "makeup_workday_minutes": 60,
            "daily_buffer_minutes": 0, "bedtime_enabled": True,
            "bedtime_week": [bedtime_window(True, 1260, 420) for _ in range(7)],
            "bedtime_calendar_enabled": False, "bedtime_scheduled_present": False,
            "bedtime_scheduled_start_day_index": 0, "bedtime_scheduled_end_day_index": 0,
            "school": {"enabled": True, "pause_on_holidays": False,
                       "days": [[[780, 840]] for _ in range(7)],
                       "date": {"mode": 0, "start": 0, "end": 0, "windows": []}},
            "eye_care_enabled": True, "eye_care_play_minutes": 40, "eye_care_rest_minutes": 5,
            "force_docked": scenario == "dock", "undocked_limit_enabled": True, "undocked_daily_minutes": 30,
        }
        for prefix, (mode, enabled, start, end) in BEDTIME_SPECIALS.items():
            self.rule_model.update(bedtime_fields(prefix, mode, bedtime_window(enabled, start, end)))
        self.used = 35
        self.disabled = scenario == "disabled"
        self.waived = False
        self.bed_skip = 0
        self.school_skips: set[int] = set()
        self.break_id = self.day * (1 << 32) + 1
        self.eye_used = 12
        self.rest_end = time.monotonic() + 300 if scenario == "eye_care" else 0
        self.activity: list[Json] = []
        self.next_passcode_id = 3
        self.passcodes: list[Json] = [
            {"id": 1, "label": "大宝", "code": "11223344", "minutes": 30, "enabled": True,
             "start_day_index": self.day, "end_day_index": 0, "created_at": int(time.time()) - 86400,
             "period": "daily", "interval_days": 1, "max_uses": 1, "day_filter": "any",
             "used_count": 1, "day_allowed": True, "used_today": True},
            {"id": 2, "label": "二宝", "code": "55667788", "minutes": 20, "enabled": True,
             "start_day_index": self.day, "end_day_index": self.day + 30, "created_at": int(time.time()) - 3600,
             "period": "weekly", "interval_days": 1, "max_uses": 2, "day_filter": "weekend",
             "used_count": 0, "day_allowed": weekday(self.day) in (0, 6), "used_today": False},
        ]
        self.max_add_minutes = 240
        self.grant_secret = secrets.token_hex(32)
        self.issued_nonces: dict[int, set[int]] = {}
        self.redemptions: list[Json] = [
            {"redeemed_at": int(time.time()) - 7200, "day_index": self.day, "token_version": 2,
             "grant_minutes": 30, "effective_add_minutes": 30, "remaining_after_available": True,
             "remaining_after_minutes": 55, "passcode_id": 0, "passcode_label": ""},
            {"redeemed_at": int(time.time()) - 3600, "day_index": self.day, "token_version": 3,
             "grant_minutes": 30, "effective_add_minutes": 30, "remaining_after_available": True,
             "remaining_after_minutes": 85, "passcode_id": 1, "passcode_label": "大宝"},
        ]
        self.active_calendar = "builtin-cn"
        self.calendar_catalog_sha = sha256(b"preview-calendar-catalog-v1")
        self.record("today_add", 15, int(time.time()) - 1200)

    def check_lock(self, now: int) -> None:
        if now < self.locked_until:
            raise ProtocolError(604, self.locked_until - now)

    def challenge(self, now: int) -> Json:
        self.check_lock(now)
        self.challenges = {key: entry for key, entry in self.challenges.items() if now < entry[1]}
        if len(self.challenges) >= 8:
            del self.challenges[next(iter(self.challenges))]
        key, value = secrets.token_hex(16), secrets.token_hex(16)
        self.challenges[key] = (value, now + 60)
        return {"ok": True, "challenge_id": key, "challenge": value, "expires_at": now + 60, "server_time": now}

    def exchange(self, raw: bytes, now: int) -> Json:
        self.check_lock(now)
        body, _ = decode_object(raw)
        fields = {"device_id": 32, "challenge_id": 32, "client_nonce": 32, "proof": 64}
        if set(body) != set(fields) or any(
            not isinstance(body[key], str) or not body[key].isascii() or len(body[key]) > size
            for key, size in fields.items()
        ):
            raise ProtocolError(101)
        if self.failed >= 5:
            self.failed = 0
        entry = self.challenges.pop(body["challenge_id"], None)
        if entry is None or now >= entry[1]:
            raise ProtocolError(602)
        challenge = entry[0]
        nonce = body["client_nonce"]
        expected = sign(self.lan_key, f"session:{DEVICE}:{body['challenge_id']}:{challenge}:{nonce}")
        if body["device_id"] != DEVICE or not is_hex(nonce, 16, 32) or not matches_signature(body["proof"], expected):
            self.failed += 1
            if self.failed >= 5:
                self.locked_until = now + 60
                self.check_lock(now)
            raise ProtocolError(601)
        self.failed = 0
        self.sessions = {key: entry for key, entry in self.sessions.items() if now < entry.expires}
        if len(self.sessions) >= 4:
            del self.sessions[next(iter(self.sessions))]
        session_id = secrets.token_hex(16)
        key = bytes.fromhex(sign(self.lan_key, f"skey:{session_id}:{challenge}:{nonce}"))
        self.sessions[session_id] = Session(key, now + 900)
        return {"ok": True, "session_id": session_id, "expires_at": now + 900, "server_time": now}

    def check_pin_lock(self, now: int) -> None:
        until = max(self.pin_locked_until, self.device_cooldown_until)
        if now < until:
            raise ProtocolError(604, until - now)

    def pin_login(self, raw: bytes, now: int) -> Json:
        self.check_pin_lock(now)
        body, _ = decode_object(raw)
        pin = body.get("pin")
        if set(body) != {"pin"} or not isinstance(pin, str) or not pin.isascii() or not pin.isdigit() or not 4 <= len(pin) <= 64:
            raise ProtocolError(101)
        actual = hmac.digest(pin.encode("ascii"), b"PTC-PIN1" + self.pin_salt, "sha256").hex()
        if not hmac.compare_digest(actual, self.pin_hash):
            self.pin_failed = min(1000, self.pin_failed + 1)
            if self.pin_failed >= 3:
                delays = (60, 300, 900, 1800)
                self.pin_locked_until = now + delays[min(self.pin_failed - 3, len(delays) - 1)]
                self.check_pin_lock(now)
            raise ProtocolError(601)
        self.pin_failed = self.pin_locked_until = 0
        self.sessions = {key: entry for key, entry in self.sessions.items() if now < entry.expires}
        pin_sessions = [key for key, entry in self.sessions.items() if entry.from_pin]
        if len(pin_sessions) >= 2:
            del self.sessions[pin_sessions[0]]
        elif len(self.sessions) >= 4:
            del self.sessions[pin_sessions[0] if pin_sessions else next(iter(self.sessions))]
        session_id = secrets.token_hex(16)
        key = secrets.token_bytes(32)
        self.sessions[session_id] = Session(key, now + 900, from_pin=True)
        return {"ok": True, "device_id": DEVICE, "session_id": session_id,
                "session_key": key.hex(), "expires_at": now + 900, "server_time": now}

    def nonce_available(self, nonce: str, now: int) -> None:
        self.nonces = {value: until for value, until in self.nonces.items() if now <= until}
        if len(self.nonces) >= 64 or nonce.lower() in self.nonces:
            raise ProtocolError(603)

    def authenticate(self, method: str, path: str, headers: Any, raw: bytes, now: int) -> Session:
        fields = ("Session", "Timestamp", "Nonce", "Signature")
        values = [headers.get_all("X-PlayWise-" + field, []) for field in fields]
        if any(len(items) > 1 for items in values):
            raise ProtocolError(101)
        if not all(values):
            raise ProtocolError(600)
        session_id, stamp, nonce, signature = (items[0] for items in values)
        if not re.fullmatch(r"0|-?[1-9][0-9]{0,18}", stamp) or not -(1 << 63) <= int(stamp) < (1 << 63):
            raise ProtocolError(601)
        session = self.sessions.get(session_id)
        if session is None or now >= session.expires:
            raise ProtocolError(600)
        if abs(int(stamp) - now) > 300 or not is_hex(nonce, 16):
            raise ProtocolError(603)
        self.nonce_available(nonce, now)
        expected = sign(session.key, "\n".join((method, path, stamp, nonce, sha256(raw))))
        if not matches_signature(signature, expected):
            raise ProtocolError(601)
        self.nonces[nonce.lower()] = now + 600
        return session

    def record(self, action: str, minutes: int, now: int, label: str = "") -> None:
        item: Json = {"version": 1, "day_index": self.day, "occurred_at": now,
                      "action": action, "minutes": minutes, "effective_minutes": minutes}
        if label:
            item["label"] = label
        self.activity.append(item)
        del self.activity[:-500]

    def allowance(self, day: int) -> Json:
        rules = self.rule_model
        covered, day_type = calendar_day(day)
        if rules["today_override_present"] and rules["today_override_day_index"] == day:
            prefix, source = "today_override", "today_override"
        elif (rules["scheduled_override_enabled"] and
              rules["scheduled_override_start_day_index"] <= day <= rules["scheduled_override_end_day_index"]):
            prefix, source = "scheduled_override", "scheduled_override"
        elif rules["holiday_enabled"] and day_type == "statutory_holiday":
            prefix, source = "holiday", day_type
        elif rules["holiday_enabled"] and day_type == "makeup_workday":
            prefix, source = "makeup_workday", day_type
        else:
            prefix, source = "", "weekly"
        rule = ({"mode": rules[f"{prefix}_mode"], "minutes": rules[f"{prefix}_minutes"]}
                if prefix else rules["week"][weekday(day)])
        return {"day_index": day, "mode": 2 if rule["mode"] == "unlimited" else 1, "minutes": rule["minutes"],
                "rule_source": source, "calendar_covered": covered}

    def bedtime_on(self, day: int) -> Json:
        rules = self.rule_model
        source = "weekly"
        prefix = ""
        _, day_type = calendar_day(day)
        if (rules["bedtime_scheduled_present"] and
            rules["bedtime_scheduled_start_day_index"] <= day <= rules["bedtime_scheduled_end_day_index"]):
            prefix, source = "bedtime_scheduled", "scheduled_override"
        elif rules["bedtime_calendar_enabled"] and day_type == "statutory_holiday":
            prefix, source = "bedtime_holiday", day_type
        elif rules["bedtime_calendar_enabled"] and day_type == "makeup_workday":
            prefix, source = "bedtime_makeup", day_type
        window = rules["bedtime_week"][weekday(day)]
        mode = rules[f"{prefix}_mode"] if prefix else "inherit"
        if mode == "custom":
            window = {key: rules[f"{prefix}_{key}"] for key in window}
        if mode == "inherit":
            source = "weekly"
        return {"available": rules["bedtime_enabled"] and window["enabled"] and mode != "disabled",
                "window_instance_id": (day << 16) | window["start_minute"], "start_day_index": day,
                "start_minute": window["start_minute"], "end_minute": window["end_minute"], "source": source}

    def bedtime_state(self) -> Json:
        windows = [self.bedtime_on(day) for day in range(self.day - 1, self.day + 8)]
        empty = {"available": False, "window_instance_id": 0, "start_day_index": 0,
                 "start_minute": 0, "end_minute": 0, "source": "weekly"}
        yesterday, today = windows[:2]
        active = empty
        if today["available"] and today["start_minute"] <= self.minute:
            active = today
        elif yesterday["available"] and self.minute < yesterday["end_minute"]:
            active = yesterday
        upcoming = [window for window in windows[1:] if window["available"] and
                    (window["start_day_index"] > self.day or window["start_minute"] > self.minute)]
        next_window = next((window for window in upcoming if window["window_instance_id"] != self.bed_skip), empty)
        skipped = next((window for window in [active, *upcoming]
                        if window["available"] and window["window_instance_id"] == self.bed_skip), empty)
        return {"enabled": self.rule_model["bedtime_enabled"], "active": active["available"],
                "skipped": active["available"] and active == skipped,
                **{key: value for key, value in active.items() if key != "available"},
                **{f"next_{key}": value for key, value in next_window.items() if key != "source"},
                "skipped_window": skipped, "official_setting_confirmed": True, "overlay_verified": True,
                "recovery_phase": "restricted" if active["available"] and active != skipped else "idle"}

    def school_on(self, day: int) -> list[Json]:
        school = self.rule_model["school"]
        if not school["enabled"]:
            return []
        override = school["date"]
        if override["mode"] and override["start"] <= day <= override["end"]:
            windows = override["windows"] if override["mode"] == 2 else []
        else:
            _, day_type = calendar_day(day)
            if school["pause_on_holidays"] and day_type == "statutory_holiday":
                return []
            if school["pause_on_holidays"] and day_type == "makeup_workday":
                windows = school["days"][1]
            else:
                windows = school["days"][weekday(day)]
        return [{"id": SCHOOL_INSTANCE_TAG | (day << 22) | (start << 11) | end,
                 "day": day, "start": start, "end": end} for start, end in windows]

    def school_state(self) -> Json:
        days = [self.school_on(day) for day in range(self.day, self.day + 8)]
        windows = [window for day in days for window in day
                   if window["day"] > self.day or window["end"] > self.minute]
        eligible = [window for window in windows if window["id"] not in self.school_skips]
        current = next((window for window in eligible if window["day"] == self.day and
                        window["start"] <= self.minute), None)
        upcoming = next((window for window in eligible if window != current), None)
        skipped = next((window for window in windows if window["id"] in self.school_skips), None)
        return {"enabled": self.rule_model["school"]["enabled"], "forecast": [len(day) for day in days[:7]],
                "current": current, "next": upcoming, "skipped": skipped}

    def usage_timeline(self, now: int) -> Json:
        del now
        today = self.day
        days = []
        for age in range(7):
            if age in (3, 4):
                continue
            day = today - age
            if age == 0:
                slots = [[20, 600], [21, 1500], [32, 900], [33, 1800], [34, 420]]
                total_s = sum(sec for _, sec in slots)
                days.append({"day_index": day, "total_s": total_s, "unattributed_s": 0, "slots": slots})
            elif age % 2 == 1:
                slots = [[34, 1200], [35, 1620], [42, 780]]
                total_s = sum(sec for _, sec in slots) + 180
                days.append({"day_index": day, "total_s": total_s, "unattributed_s": 180, "slots": slots})
            else:
                slots = [[28, 960], [29, 1380], [39, 1080]]
                total_s = sum(sec for _, sec in slots)
                days.append({"day_index": day, "total_s": total_s, "unattributed_s": 0, "slots": slots})
        return {"ok": True, "today": today, "slot_minutes": 30, "days": days}

    def dashboard(self, now: int) -> Json:
        forecast = [self.allowance(day) for day in range(self.day, self.day + 7)]
        today = forecast[0]
        unlimited = today["mode"] == 2
        remaining = -1 if unlimited else max(0, today["minutes"] - self.used)
        bedtime, school = self.bedtime_state(), self.school_state()
        rules = self.rule_model
        rest_seconds = max(0, int(self.rest_end - time.monotonic()))
        undocked = self.scenario == "dock"
        dock_used = 30 if undocked else 0
        dock_remaining = max(0, rules["undocked_daily_minutes"] - dock_used)
        reasons = {"daily_allowance": remaining == 0, "bedtime": bedtime["active"] and not bedtime["skipped"],
                   "school": school["current"] is not None, "eye_care": rest_seconds > 0,
                   "dock": undocked and not self.waived and (rules["force_docked"] or
                                                            (rules["undocked_limit_enabled"] and dock_remaining == 0))}
        buffer = rules["daily_buffer_minutes"]
        if reasons["dock"]:
            buffer_reason = "dock_active"
        elif reasons["school"]:
            buffer_reason = "school_active"
        elif not buffer:
            buffer_reason = "disabled"
        elif unlimited:
            buffer_reason = "today_unlimited"
        else:
            buffer_reason = "available"
        state = {
            "day_index": self.day, "restricted_now": int(any(reasons.values()) or self.disabled),
            "blocked_today": int(remaining == 0), "limited_today": int(not unlimited),
            "unrestricted_today": int(unlimited), "remaining_available": not unlimited,
            "remaining_minutes": remaining, "played_minutes_available": True, "played_minutes": self.used,
            "forecast": forecast, "rule_source": today["rule_source"], "restriction_reasons": reasons,
            "calendar_covered": today["calendar_covered"], "calendar_day_type": calendar_day(self.day)[1],
            "calendar_option_id": self.active_calendar,
            "calendar_source": "builtin" if self.active_calendar == "builtin-cn" else "user_import",
            "calendar_update_warning": False,
            "restriction_enabled_available": True, "restriction_enabled": True,
            "temporary_unlocked_available": True, "temporary_unlocked": False,
            "autonomy": {"daily_buffer_minutes": buffer, "claimed_today": False,
                         "available": buffer_reason == "available", "reason": buffer_reason},
            "bedtime": bedtime, "school": school,
            "eye_care": {"enabled": rules["eye_care_enabled"],
                         "phase": "resting" if rest_seconds else "playing" if rules["eye_care_enabled"] else "off",
                         "used_minutes": rules["eye_care_play_minutes"] if rest_seconds else self.eye_used,
                         "play_minutes": rules["eye_care_play_minutes"], "rest_minutes": rules["eye_care_rest_minutes"],
                         "rest_remaining_seconds": rest_seconds, "break_id": self.break_id if rest_seconds else 0},
            "dock": {"available": True, "operation_mode": "undocked" if undocked else "docked",
                     "force_docked": rules["force_docked"], "undocked_limit_enabled": rules["undocked_limit_enabled"],
                     "undocked_daily_minutes": rules["undocked_daily_minutes"], "dock_supported_available": True,
                     "dock_supported": True, "usage_available": True, "used_minutes": dock_used,
                     "remaining_minutes": dock_remaining, "waived_today": self.waived},
        }
        return {"ok": True, "state": state, "setup": {"phase": "active"}, "environment": None, "recent_events": [],
                "usage_days": {"direct": [None, 43, 22, 58, 36, 51, 90, 74, None, 42, 63, 22, 31, 72, 85,
                                          45, 65, 20, 33, 49, 60, 85, 40, 38, 51, None, 0, 85, 60, self.used],
                               "estimate": [45, 31, 60] + [None] * 27},
                "rules_sha256": sha256(encode(rules)), "rules_summary": {**rules, "today": today},
                "activity": self.activity[-30:], "disable_flag_present": self.disabled,
                "remote": {"protocol_version": 1, "device_id": DEVICE, "lan_port": self.port, "key_epoch": 1,
                           "server_time": now}}

    def action(self, session: Session, raw: bytes, now: int) -> tuple[int, Json]:
        body, spans = decode_object(raw)
        if set(body) != ENVELOPE_FIELDS or not integer(body["envelope_version"], 1, 1):
            raise ProtocolError(101)
        request_id, timestamp, nonce, seq, day, rules_hash = (body[key] for key in ENVELOPE_META[1:])
        if (not isinstance(body["device_id"], str) or not re.fullmatch("[A-Za-z0-9_-]{1,32}", body["device_id"])
            or not isinstance(request_id, str) or not REQUEST_ID.fullmatch(request_id)
            or not integer(timestamp, -(1 << 63), (1 << 63) - 1) or not integer(seq, 0, (1 << 64) - 1)
            or not integer(day, 0, 65535) or (rules_hash != "" and not is_hex(rules_hash, 64))
            or not isinstance(body["payload"], dict) or len(spans["payload"]) > 4096):
            raise ProtocolError(101)
        if body["device_id"] != DEVICE:
            raise ProtocolError(601)
        if abs(timestamp - now) > 300 or not is_hex(nonce, 16):
            raise ProtocolError(603)
        payload_raw = spans["payload"]
        message = "\n".join(("env:v1", *(str(body[key]) for key in ENVELOPE_META), sha256(payload_raw)))
        if not matches_signature(body["signature"], sign(session.key, message)):
            raise ProtocolError(601)
        self.nonce_available(nonce, now)
        if seq <= session.seq:
            raise ProtocolError(603)
        request, _ = decode_object(payload_raw)
        kind = request.get("type")
        args = request.get("payload")
        if (not integer(request.get("version"), 1, 1) or request.get("request_id") != request_id
            or not integer(request.get("created_at"), -(1 << 63), (1 << 63) - 1)
            or not isinstance(args, dict) or not isinstance(kind, str)):
            raise ProtocolError(101)
        if kind not in ACTIONS:
            raise ProtocolError(605)
        inner_hash = request.get(HASH_FIELD, "")
        if (any(contains_rules_hash(value) for name, value in request.items() if name != HASH_FIELD)
            or (inner_hash != "" and not is_hex(inner_hash, 64))
            or (kind in RULE_EDIT_ACTIVITY and not inner_hash)
            or (inner_hash and inner_hash.lower() != rules_hash.lower())):
            raise ProtocolError(101)
        changes = self.validate_args(kind, args)
        if day and day != self.day:
            raise ProtocolError(103)
        if rules_hash and not hmac.compare_digest(rules_hash.lower(), sha256(encode(self.rule_model))):
            raise ProtocolError(606)
        self.nonces[nonce.lower()] = now + 600
        session.seq = seq

        if request_id in self.results:
            if self.results[request_id].payload_raw != payload_raw:
                return 409, {"ok": False, "reason": "request_id_conflict"}
            return self.lookup(request_id, include_id=True)
        code, extra = self.apply(kind, args, now, changes)
        receipt = {"version": 1, "request_id": request_id, "type": kind, "status": "error" if code else "ok",
                   "state": self.dashboard(now)["state"]}
        if code:
            receipt["error"] = {"code": code, "reason": ERRORS[code][1]}
        elif extra:
            receipt.update(extra)
        self.results[request_id] = Result(payload_raw, receipt, time.monotonic() + .2)
        return self.lookup(request_id, include_id=True)

    def get_passcodes(self) -> Json:
        return {"ok": True, "today": self.day, "max_count": 8, "passcodes": [dict(item) for item in self.passcodes]}

    def get_redemptions(self, limit: int) -> Json:
        rows = list(reversed(self.redemptions[-limit:]))
        return {
            "ok": True, "today": self.day, "max_add_minutes": self.max_add_minutes,
            "issued_today_count": len(self.issued_nonces.get(self.day, set())),
            "max_daily_nonces": 512, "total_count": len(self.redemptions),
            "redemptions": rows,
        }

    def get_activity(self, limit: int, offset: int) -> Json:
        total = len(self.activity)
        rev = list(reversed(self.activity))
        page = rev[offset:offset + limit]
        return {"ok": True, "total_count": total, "offset": offset, "limit": limit,
                "has_more": offset + len(page) < total, "activity": page}

    def get_calendars(self, requested_year: int) -> Json:
        today_year = (EPOCH_DATE + timedelta(days=self.day)).year
        target_years = [requested_year] if requested_year else [today_year, today_year + 1]
        names = {
            2026: [(1, 1, 1, 3, "元旦"), (2, 15, 2, 23, "春节"), (4, 4, 4, 6, "清明节"),
                   (5, 1, 5, 5, "劳动节"), (6, 19, 6, 21, "端午节"), (9, 25, 9, 27, "中秋节"),
                   (10, 1, 10, 7, "国庆节")],
            2027: [(1, 1, 1, 3, "元旦"), (2, 5, 2, 13, "春节"), (4, 3, 4, 5, "清明节"),
                   (5, 1, 5, 5, "劳动节"), (6, 9, 6, 9, "端午节"), (9, 15, 9, 15, "中秋节"),
                   (10, 1, 10, 7, "国庆节")],
        }
        jp_names = {
            2026: [(1, 1, 1, 1, "元日"), (5, 3, 5, 5, "黄金周")],
            2027: [(1, 1, 1, 1, "元日"), (5, 3, 5, 5, "黄金周")],
        }
        years_out = []
        for y in target_years:
            if self.active_calendar == "builtin-cn" and y in names:
                holidays = [{"name": label,
                             "start_day": (date(y, sm, sd) - EPOCH_DATE).days,
                             "end_day": (date(y, em, ed) - EPOCH_DATE).days}
                            for sm, sd, em, ed, label in names[y]]
                makeups = [(date(y, m, d) - EPOCH_DATE).days for m, d in sorted(MAKEUP_DAYS.get(y, set()))]
                years_out.append({"year": y, "covered": True, "holidays": holidays, "makeup_workdays": makeups})
            elif self.active_calendar == "demo-jp" and y in jp_names:
                holidays = [{"name": label,
                             "start_day": (date(y, sm, sd) - EPOCH_DATE).days,
                             "end_day": (date(y, em, ed) - EPOCH_DATE).days}
                            for sm, sd, em, ed, label in jp_names[y]]
                years_out.append({"year": y, "covered": True, "holidays": holidays, "makeup_workdays": []})
            else:
                years_out.append({"year": y, "covered": False, "holidays": [], "makeup_workdays": []})
        return {
            "ok": True, "today": self.day,
            "active_option_id": self.active_calendar,
            "active_source": "builtin" if self.active_calendar == "builtin-cn" else "user_import",
            "catalog_sha256": self.calendar_catalog_sha,
            "options": [
                {"option_id": "builtin-cn", "name": "中国大陆（内置）", "source": "builtin", "years": [2026, 2027]},
                {"option_id": "demo-jp", "name": "日本示例（预览）", "source": "user_import", "years": [2026, 2027]},
            ],
            "years": years_out,
        }

    @staticmethod
    def validate_args(kind: str, args: Json) -> Json:
        fields = {
            "add_today_minutes": ("minutes", 1, 1440), "set_today_limit": ("minutes", 1, 1440),
            "skip_bedtime": ("window_instance_id", 1, (1 << 64) - 1),
            "clear_bedtime_skip": ("window_instance_id", 1, (1 << 64) - 1),
            "skip_school": ("window_instance_id", SCHOOL_INSTANCE_TAG, (1 << 39) - 1),
            "clear_school_skip": ("window_instance_id", SCHOOL_INSTANCE_TAG, (1 << 39) - 1),
            "skip_eye_care_break": ("break_id", 1, (1 << 64) - 1),
            "waive_dock_policy_today": ("expected_day_index", 1, 65535),
        }
        if kind in fields:
            key, low, high = fields[kind]
            validated_int(args.get(key), low, high)
        if kind == "set_weekly_template":
            week = args.get("days")
            if not isinstance(week, list) or len(week) != 7:
                raise ProtocolError(101)
            return {"week": [validated_day_rule(day) for day in week]}
        if kind == "set_scheduled_override":
            enabled = validated_bool(args.get("enabled"))
            start, end = validated_range(args.get("start_day_index"), args.get("end_day_index")) if enabled else (0, 0)
            rule = validated_day_rule(args.get("rule")) if enabled else {"mode": "limit", "minutes": 60}
            return {"scheduled_override_enabled": enabled, "scheduled_override_start_day_index": start,
                    "scheduled_override_end_day_index": end, "scheduled_override_mode": rule["mode"],
                    "scheduled_override_minutes": rule["minutes"]}
        if kind == "set_holiday_policy":
            holiday = validated_day_rule(args.get("holiday_rule"))
            makeup = validated_day_rule(args.get("makeup_workday_rule"))
            return {"holiday_enabled": validated_bool(args.get("enabled")),
                    "holiday_mode": holiday["mode"], "holiday_minutes": holiday["minutes"],
                    "makeup_workday_mode": makeup["mode"], "makeup_workday_minutes": makeup["minutes"]}
        if kind == "set_autonomy_policy":
            minutes = validated_int(args.get("daily_buffer_minutes"), 0, 15)
            if minutes not in (0, 5, 10, 15):
                raise ProtocolError(101)
            return {"daily_buffer_minutes": minutes}
        if kind == "set_bedtime_policy":
            return validated_bedtime(args)
        if kind == "set_school_policy":
            return {"school": validated_school(args.get("school"))}
        if kind == "set_eye_care_policy":
            return {"eye_care_enabled": validated_bool(args.get("enabled")),
                    "eye_care_play_minutes": validated_int(args.get("play_minutes"), 1, 240),
                    "eye_care_rest_minutes": validated_int(args.get("rest_minutes"), 1, 60)}
        if kind == "set_dock_policy":
            return {"force_docked": validated_bool(args.get("force_docked")),
                    "undocked_limit_enabled": validated_bool(args.get("undocked_limit_enabled")),
                    "undocked_daily_minutes": validated_int(args.get("undocked_daily_minutes"), 0, 1440)}
        if kind == "upsert_daily_passcode":
            pid = validated_int(args.get("id", 0), 0, 0xFFFFFFFF)
            label = args.get("label")
            code = args.get("code")
            if not isinstance(label, str) or not label or len(label.encode("utf-8")) > 24:
                raise ProtocolError(101)
            if any(ord(ch) < 0x20 or ord(ch) == 0x7F or ch in {'"', "\\"} for ch in label):
                raise ProtocolError(101)
            if not isinstance(code, str) or len(code) != 8 or not code.isascii() or not code.isdigit():
                raise ProtocolError(101)
            minutes = validated_int(args.get("minutes"), 1, 240)
            enabled = validated_bool(args.get("enabled"))
            start_day = validated_int(args.get("start_day_index", 0), 0, 65535)
            end_day = validated_int(args.get("end_day_index", 0), 0, 65535)
            if end_day != 0 and end_day < start_day:
                raise ProtocolError(101)
            period = args.get("period", "daily")
            if period not in {"daily", "weekly", "monthly", "interval", "total"}:
                raise ProtocolError(101)
            interval_days = validated_int(args.get("interval_days", 1), 1, 365)
            if period == "interval" and interval_days < 2:
                raise ProtocolError(101)
            if period != "interval":
                interval_days = 1
            max_limit = 99 if period == "total" else 10
            max_uses = validated_int(args.get("max_uses", 1), 1, max_limit)
            day_filter = args.get("day_filter", "any")
            if day_filter not in {"any", "weekday", "weekend"}:
                raise ProtocolError(101)
            return {"id": pid, "label": label, "code": code, "minutes": minutes,
                    "enabled": enabled, "start_day_index": start_day, "end_day_index": end_day,
                    "period": period, "interval_days": interval_days,
                    "max_uses": max_uses, "day_filter": day_filter}
        if kind == "set_daily_passcode_enabled":
            return {"id": validated_int(args.get("id"), 1, 0xFFFFFFFF),
                    "enabled": validated_bool(args.get("enabled"))}
        if kind == "delete_daily_passcode":
            return {"id": validated_int(args.get("id"), 1, 0xFFFFFFFF)}
        if kind == "issue_offline_code":
            day_index = validated_int(args.get("day_index"), 1, 65535)
            minutes = validated_int(args.get("minutes"), 1, 240)
            try:
                ptc_token_v2.tier_for_minutes(minutes)
            except ptc_token_v2.TokenError as error:
                raise ProtocolError(101) from error
            count = validated_int(args.get("count", 1), 1, 5)
            return {"day_index": day_index, "minutes": minutes, "count": count}
        if kind == "activate_holiday_calendar":
            option_id = args.get("option_id")
            catalog_sha = args.get("catalog_sha256")
            if not isinstance(option_id, str) or not option_id or len(option_id) > 16 or not is_hex(catalog_sha, 64):
                raise ProtocolError(101)
            return {"option_id": option_id, "catalog_sha256": catalog_sha.lower()}
        return {}

    def apply(self, kind: str, args: Json, now: int, changes: Json) -> tuple[int, Json | None]:
        if self.disabled and kind not in {"status", "skip_bedtime", "skip_school",
                                         "waive_dock_policy_today", "skip_eye_care_break"}:
            if not (kind == "set_daily_passcode_enabled" and args.get("enabled") is False):
                return 300, None
        if kind == "issue_offline_code":
            target_day = changes["day_index"]
            minutes = changes["minutes"]
            count = changes["count"]
            if target_day < self.day or target_day > self.day + 365:
                return 205, None
            if minutes > self.max_add_minutes:
                return 207, None
            used_set = self.issued_nonces.setdefault(target_day, set())
            available = 512 - len(used_set)
            if available < count:
                return 217, None
            tier = ptc_token_v2.tier_for_minutes(minutes)
            codes = []
            for _ in range(count):
                start = secrets.randbelow(512)
                for offset in range(512):
                    nonce = (start + offset) & 0x1FF
                    if nonce not in used_set:
                        used_set.add(nonce)
                        codes.append(ptc_token_v2.encode_token(tier, nonce, DEVICE, self.grant_secret, target_day))
                        break
            date_str = (EPOCH_DATE + timedelta(days=target_day)).isoformat()
            label = f"{date_str} x{count}" if count > 1 else date_str
            self.record("grant_lan_issue", minutes, now, label)
            return 0, {"issued": {
                "day_index": target_day, "minutes": minutes, "codes": codes,
                "issued_count": len(used_set), "remaining_nonces": 512 - len(used_set),
                "max_add_minutes": self.max_add_minutes,
            }}
        if kind == "activate_holiday_calendar":
            if changes["catalog_sha256"] != self.calendar_catalog_sha:
                return 506, None
            if changes["option_id"] not in {"builtin-cn", "demo-jp"}:
                return 505, None
            self.active_calendar = changes["option_id"]
            self.record("calendar_activate", 0, now, self.active_calendar)
            return 0, None
        if kind == "upsert_daily_passcode":
            candidate_hash = hmac.digest(
                changes["code"].encode("ascii"), b"PTC-PIN1" + self.pin_salt, "sha256"
            ).hex()
            if hmac.compare_digest(candidate_hash, self.pin_hash):
                return 215, None
            target_id = changes["id"]
            if target_id == 0:
                if len(self.passcodes) >= 8:
                    return 212, None
                if any(item["code"] == changes["code"] for item in self.passcodes):
                    return 213, None
                wd = weekday(self.day)
                day_allowed = (changes["day_filter"] == "any" or
                               (changes["day_filter"] == "weekday" and 1 <= wd <= 5) or
                               (changes["day_filter"] == "weekend" and wd in (0, 6)))
                item = dict(changes, id=self.next_passcode_id, created_at=now,
                            used_count=0, day_allowed=day_allowed, used_today=False)
                self.next_passcode_id += 1
                self.passcodes.append(item)
                self.record("passcode_create", 0, now, changes["label"])
            else:
                match = next((item for item in self.passcodes if item["id"] == target_id), None)
                if match is None:
                    return 214, None
                if any(item["id"] != target_id and item["code"] == changes["code"] for item in self.passcodes):
                    return 213, None
                wd = weekday(self.day)
                match.update({k: v for k, v in changes.items() if k != "id"})
                match["day_allowed"] = (match["day_filter"] == "any" or
                                        (match["day_filter"] == "weekday" and 1 <= wd <= 5) or
                                        (match["day_filter"] == "weekend" and wd in (0, 6)))
                match["used_today"] = match.get("used_count", 0) >= match.get("max_uses", 1)
                self.record("passcode_update", 0, now, match["label"])
            return 0, None
        if kind == "set_daily_passcode_enabled":
            match = next((item for item in self.passcodes if item["id"] == changes["id"]), None)
            if match is None:
                return 214, None
            match["enabled"] = changes["enabled"]
            self.record("passcode_enable" if changes["enabled"] else "passcode_disable", 0, now, match["label"])
            return 0, None
        if kind == "delete_daily_passcode":
            idx = next((i for i, item in enumerate(self.passcodes) if item["id"] == changes["id"]), None)
            if idx is None:
                return 214, None
            removed_label = self.passcodes[idx]["label"]
            del self.passcodes[idx]
            self.record("passcode_delete", 0, now, removed_label)
            return 0, None
        rules = self.rule_model
        if kind in RULE_EDIT_ACTIVITY:
            bedtime_was_active = kind == "set_bedtime_policy" and self.bedtime_state()["active"]
            old_rest_minutes = rules["eye_care_rest_minutes"]
            rules.update(changes)
            if kind == "set_bedtime_policy" and args["activation"] == "next_window" and not bedtime_was_active:
                self.bed_skip = self.bedtime_state()["window_instance_id"]
            if kind == "set_school_policy":
                self.school_skips.intersection_update(window["id"] for day in range(self.day, self.day + 8)
                                                      for window in self.school_on(day)
                                                      if day > self.day or window["end"] > self.minute)
            if kind == "set_eye_care_policy":
                if not rules["eye_care_enabled"]:
                    self.rest_end = 0
                    self.eye_used = 0
                elif self.rest_end > time.monotonic():
                    self.rest_end += (rules["eye_care_rest_minutes"] - old_rest_minutes) * 60
            self.record(RULE_EDIT_ACTIVITY[kind], 0, now)
            return 0, None
        mins = args.get("minutes", 0)
        if kind == "add_today_minutes":
            reasons = self.dashboard(now)["state"]["restriction_reasons"]
            for reason, code in (("bedtime", 317), ("school", 331), ("dock", 326), ("eye_care", 324)):
                if reasons[reason]:
                    return code, None
            today = self.allowance(self.day)
            base = self.used if today["mode"] == 2 else max(today["minutes"], self.used)
            rules.update(today_override_present=True, today_override_day_index=self.day,
                         today_override_mode="limit", today_override_minutes=min(1440, base + min(mins, 240)))
            self.record("today_add", min(mins, 240), now)
        elif kind == "set_today_limit":
            rules.update(today_override_present=True, today_override_day_index=self.day,
                         today_override_mode="limit", today_override_minutes=mins)
            self.record("today_limit", mins, now)
        elif kind == "disable_today_limit":
            rules.update(today_override_present=True, today_override_day_index=self.day,
                         today_override_mode="unlimited", today_override_minutes=0)
            self.record("today_unlimited", 0, now)
        elif kind == "restore_today_policy":
            rules["today_override_present"] = False
            self.record("today_restore", 0, now)
        elif kind in {"skip_bedtime", "clear_bedtime_skip"}:
            skip = kind == "skip_bedtime"
            bedtime = self.bedtime_state()
            if skip:
                target = bedtime["window_instance_id"] or bedtime["next_window_instance_id"]
            else:
                target = bedtime["skipped_window"]["window_instance_id"]
            if not target or args["window_instance_id"] != target or (skip and target == self.bed_skip):
                return 318, None
            self.bed_skip = target if skip else 0
            self.record("bedtime_skip" if skip else "bedtime_skip_cleared", 0, now)
        elif kind in {"skip_school", "clear_school_skip"}:
            skip = kind == "skip_school"
            school = self.school_state()
            target = (school["current"] or school["next"]) if skip else school["skipped"]
            if not target or args["window_instance_id"] != target["id"]:
                return 332, None
            if skip:
                self.school_skips.add(target["id"])
            else:
                self.school_skips.remove(target["id"])
            self.record("school_skip" if skip else "school_skip_cleared", 0, now)
        elif kind == "skip_eye_care_break":
            if time.monotonic() >= self.rest_end or args["break_id"] != self.break_id:
                return 322, None
            self.rest_end = 0
            self.eye_used = 0
            self.record("eye_care_skip", 0, now)
        elif kind == "waive_dock_policy_today":
            if args["expected_day_index"] != self.day:
                return 329, None
            self.waived = True
            self.record("dock_waive", 0, now)
        return 0, None

    def lookup(self, request_id: str, *, include_id: bool = False) -> tuple[int, Json]:
        result = self.results.get(request_id)
        if result is None:
            return 404, {"ok": False, "reason": "not_found"}
        if time.monotonic() < result.ready_at:
            return 202, {"ok": True, "status": "pending", "request_id": request_id}
        data = {"ok": True, "status": "ready", "receipt": result.receipt}
        if include_id:
            data["request_id"] = request_id
        return 200, data


def page_csp() -> str:
    header = (ROOT / "net_companion" / "lan_api.h").read_text(encoding="utf-8")
    match = re.search(r'^#define PTC_NET_CSP "([^"]+)"$', header, re.M)
    if not match:
        raise ValueError("PTC_NET_CSP was not found")
    return match[1]


class PreviewServer(ThreadingHTTPServer):
    def __init__(self, address: tuple[str, int], preview: Preview) -> None:
        self.preview = preview
        self.csp = page_csp()
        super().__init__(address, Handler)
        preview.port = self.server_port


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server: PreviewServer

    def setup(self) -> None:
        self.request.settimeout(10)
        super().setup()

    def log_message(self, format: str, *args: object) -> None:
        # Request targets should never be persisted by the preview.
        pass

    def reply(self, status: int, body: bytes, *, page: bool = False,
              retry: int = 0, allow: str = "") -> None:
        self.close_connection = True
        self.send_response_only(status)
        headers = {"Content-Length": str(len(body)), "Cache-Control": "no-store",
                   "X-Content-Type-Options": "nosniff", "X-Frame-Options": "DENY",
                   "Referrer-Policy": "no-referrer", "Connection": "close",
                   "Content-Type": ("text/html" if page else "application/json") + "; charset=utf-8"}
        if page:
            headers.update({"Content-Encoding": "gzip", "Content-Security-Policy": self.server.csp})
        if retry:
            headers["Retry-After"] = str(retry)
        if allow:
            headers["Allow"] = allow
        for key, value in headers.items():
            self.send_header(key, value)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def send_error(self, code: int, message: str | None = None, explain: str | None = None) -> None:
        status = 405 if code == 501 else code
        self.reply(status, encode({"ok": False, "error_code": 101, "reason": "bad_request"}),
                   allow="GET, HEAD" if status == 405 else "")

    def route(self) -> None:
        path = self.path
        qmark = path.find("?")
        base_path = path[:qmark] if qmark >= 0 else path
        query = path[qmark + 1:] if qmark >= 0 else None
        app = self.server.preview
        page = qmark < 0 and path in {"/", "/index.html"}
        post = qmark < 0 and path in {API + "/actions", API + "/session", API + "/pin-session"}
        query_gets = {API + "/redemptions", API + "/activity", API + "/calendars"}
        known_get = (qmark < 0 and (path in {API + "/health", API + "/challenge", API + "/dashboard", API + "/usage-timeline", API + "/passcodes"} or path.startswith(RESULTS))) or (base_path in query_gets)
        if not (page or post or known_get):
            self.reply(404, encode({"ok": False, "reason": "not_found"}))
            return
        if self.command not in ({"POST"} if post else {"GET", "HEAD"}):
            self.reply(405, encode({"ok": False, "error_code": 101, "reason": "bad_request"}),
                       allow="POST" if post else "GET, HEAD")
            return
        try:
            header_size = len(self.raw_requestline) + 2 + sum(
                len(name) + len(value) + 4 for name, value in self.headers.raw_items()
            )
            if header_size > 4096:
                self.send_error(431)
                return
            lengths = self.headers.get_all("Content-Length", [])
            length = lengths[0] if len(lengths) == 1 else "0"
            if len(lengths) > 1 or not length.isascii() or not length.isdecimal() or self.headers.get("Transfer-Encoding"):
                raise ProtocolError(101)
            length = length.lstrip("0") or "0"
            if len(length) > 4 or int(length) > 6144:
                self.send_error(413)
                return
            if not post and int(length):
                raise ProtocolError(101)
            body = self.rfile.read(int(length))
            if len(body) != int(length):
                raise ProtocolError(101)
            if page:
                self.reply(200, app.page, page=True)
                return
            with app.guard:
                status, data = self.route_api(app, path, body, int(time.time()))
                response = encode(data)
            self.reply(status, response)
        except ProtocolError as error:
            status, reason = ERRORS[error.code]
            data = {"ok": False, "error_code": error.code, "reason": reason}
            if error.retry_after:
                data["retry_after"] = error.retry_after
            self.reply(status, encode(data), retry=error.retry_after)
        except (ConnectionError, TimeoutError):
            self.close_connection = True

    def route_api(self, app: Preview, path: str, body: bytes, now: int) -> tuple[int, Json]:
        if path == API + "/health":
            return 200, {"ok": True, "protocol_version": 1, "lan_port": app.port,
                         "backend_ready": True, "quiescing": False}
        if path == API + "/challenge":
            return 200, app.challenge(now)
        if path == API + "/session":
            return 200, app.exchange(body, now)
        if path == API + "/pin-session":
            return 200, app.pin_login(body, now)
        session = app.authenticate(self.command, path, self.headers, body, now)
        qmark = path.find("?")
        base_path = path[:qmark] if qmark >= 0 else path
        query = path[qmark + 1:] if qmark >= 0 else None
        def parse_q(specs: dict[str, tuple[int, int, int]]) -> dict[str, int]:
            values = {k: default for k, (default, _, _) in specs.items()}
            if qmark >= 0 and not query:
                raise ProtocolError(101)
            if not query:
                return values
            seen: set[str] = set()
            for part in query.split("&"):
                if "=" not in part:
                    raise ProtocolError(101)
                k, v = part.split("=", 1)
                if k not in specs or k in seen or not v or not v.isascii() or not v.isdecimal():
                    raise ProtocolError(101)
                seen.add(k)
                num = int(v)
                _, lo, hi = specs[k]
                if not lo <= num <= hi:
                    raise ProtocolError(101)
                values[k] = num
            return values
        if path == API + "/dashboard":
            return 200, app.dashboard(now)
        if path == API + "/usage-timeline":
            return 200, app.usage_timeline(now)
        if path == API + "/passcodes":
            return 200, app.get_passcodes()
        if base_path == API + "/redemptions":
            q = parse_q({"limit": (50, 1, 100)})
            return 200, app.get_redemptions(q["limit"])
        if base_path == API + "/activity":
            q = parse_q({"limit": (80, 1, 100), "offset": (0, 0, 500)})
            return 200, app.get_activity(q["limit"], q["offset"])
        if base_path == API + "/calendars":
            q = parse_q({"year": (0, 2020, 2198)})
            return 200, app.get_calendars(q["year"])
        if path == API + "/actions":
            return app.action(session, body, now)
        request_id = path[len(RESULTS):]
        if not REQUEST_ID.fullmatch(request_id):
            raise ProtocolError(101)
        return app.lookup(request_id)

    do_GET = do_HEAD = do_POST = do_OPTIONS = do_PUT = do_PATCH = do_DELETE = route


def announce(host: str, port: int, secret: str, scenario: str, mode: str, open_browser: bool) -> None:
    display_host = "127.0.0.1" if host == "0.0.0.0" else host
    url = f"http://{display_host}:{port}/#" + urlencode({"device_id": DEVICE, "remote_secret": secret})
    print(f"本地预览模式（非 Switch 真机） · {mode} · {scenario} · {SCENARIOS[scenario]}", flush=True)
    print(url, flush=True)
    if open_browser:
        webbrowser.open(url)


def run_c_server(executable: Path, scenario: str, page: bytes, open_browser: bool) -> int:
    # Use the integration fixture to match the C scheduler's setup and build identity.
    fixture = runpy.run_path(str(ROOT / "tests" / "net_companion" / "run_e2e.py"))
    with tempfile.TemporaryDirectory(prefix="playwise-lan-preview-") as directory:
        root = Path(directory)
        fixture["seed"](root)
        secret = secrets.token_hex(32)
        (root / "config.json").write_bytes(encode({"version": 1, "device_id": DEVICE, "max_add_minutes": 240}))
        (root / "credentials.json").write_bytes(encode(fixture["credentials"](secret)))
        pin_salt = secrets.token_bytes(16)
        pin_hash = hmac.digest(b"123456", b"PTC-PIN1" + pin_salt, "sha256").hex()
        (root / "auth.json").write_bytes(encode({"version": 1, "pin_hash": pin_hash,
                                                 "pin_salt": pin_salt.hex(), "hash": "hmac-sha256"}))
        (root / "web" / "index.html.gz").write_bytes(page)
        clock = fixture["NOW"] + {"school": 3660, "bedtime": 32460}.get(scenario, 0)
        if scenario == "eye_care":
            fixture["seed_active_eye_care_rest"](root)
        if scenario == "dock":
            (root / "operation-mode.txt").write_text("undocked\n", encoding="ascii")
        if scenario == "disabled":
            (root / "flags" / "disable.flag").touch()
        with subprocess.Popen([str(executable), "--root", directory, "--now", str(clock)],
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True, encoding="ascii") as process:
            try:
                if not select.select([process.stdout], [], [], 10)[0]:
                    raise ValueError("C host server did not report its port")
                ready = process.stdout.readline().strip()
                match = re.fullmatch(r"READY (\d+)", ready)
                if not match:
                    raise ValueError("C host server failed to start")
                announce("127.0.0.1", int(match[1]), secret, scenario, "C Host", open_browser)
                return process.wait()
            except KeyboardInterrupt:
                return 0
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()


def main() -> int:
    parser = argparse.ArgumentParser(description="Open the PlayWise LAN dashboard locally without a Switch")
    parser.add_argument("--host", default="127.0.0.1", help="IPv4 address or host name to bind")
    parser.add_argument("--port", type=int, default=None, help="port (default 8787, use 0 for automatic)")
    parser.add_argument("--scenario", choices=SCENARIOS, default="normal")
    parser.add_argument("--server", type=Path, help="use a compiled C net_companion_host_server (POSIX, loopback, auto port)")
    parser.add_argument("--no-browser", action="store_true", help="print the preview link without opening it")
    args = parser.parse_args()
    if args.port is not None and not 0 <= args.port <= 65535:
        parser.error("--port must be between 0 and 65535")
    if args.server and (os.name != "posix" or args.host != "127.0.0.1" or args.port not in (None, 0)):
        parser.error("--server uses the POSIX executable's loopback address and automatic port")
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    try:
        _, page = build_bundle()
        if args.server:
            return run_c_server(args.server.resolve(), args.scenario, page, not args.no_browser)
        preview = Preview(args.scenario, page)
        with PreviewServer((args.host, 8787 if args.port is None else args.port), preview) as server:
            announce(args.host, server.server_port, preview.secret, args.scenario, "Python", not args.no_browser)
            server.serve_forever()
    except KeyboardInterrupt:
        pass
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
