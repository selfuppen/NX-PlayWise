#!/usr/bin/env python3
from __future__ import annotations

import argparse
from dataclasses import dataclass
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


API = "/api/v1"
DEVICE = "preview-switch"
RESULTS = API + "/results/"
EPOCH = 1577836800
SCENARIOS = {
    "normal": "常规计划与可用额度",
    "bedtime": "当前处于就寝时段",
    "school": "当前处于上课时段",
    "eye_care": "当前处于护眼休息",
    "dock": "掌机模式受电视规则限制",
    "disabled": "停用保护已开启",
}
ACTIONS = {
    "status", "add_today_minutes", "set_today_limit", "disable_today_limit", "restore_today_policy",
    "skip_bedtime", "clear_bedtime_skip", "skip_school", "clear_school_skip",
    "skip_eye_care_break", "waive_dock_policy_today",
}
ERRORS = {
    101: (400, "bad_request"), 103: (409, "request_expired"),
    300: (200, "disabled"), 317: (200, "bedtime_active"),
    318: (200, "bedtime_instance_not_active"), 322: (200, "eye_care_break_not_active"),
    324: (200, "eye_care_active"), 326: (200, "dock_active"), 329: (200, "dock_date_mismatch"),
    331: (200, "school_active"), 332: (200, "school_instance_not_active"),
    600: (401, "remote_auth_required"), 601: (401, "remote_auth_invalid"),
    602: (401, "remote_challenge_expired"), 603: (409, "remote_replay_detected"),
    604: (429, "remote_auth_locked"), 605: (403, "remote_request_forbidden"),
    606: (409, "remote_rules_conflict"), 607: (503, "remote_quiescing"),
}
ENVELOPE_META = ("device_id", "request_id", "timestamp", "nonce", "seq", "expected_day_index",
                 "expected_rules_sha256")
ENVELOPE_FIELDS = {*ENVELOPE_META, "envelope_version", "payload", "signature"}
REQUEST_ID = re.compile(r"[A-Za-z0-9_-]{1,79}")
DECODER = json.JSONDecoder()
CONTAINERS = re.compile(r'"(?:[^"\\]|\\.)*"|[\[\]{}]', re.S)
SPACE = re.compile(r"[ \t\r\n]*")
Json = dict[str, Any]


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
        self.day = (int(time.time()) - EPOCH) // 86400
        self.port = 0
        self.default_limit = 90
        self.override: int | None = None  # -1 represents unlimited.
        self.used = 35
        self.disabled = scenario == "disabled"
        self.bed_skipped = self.school_skipped = self.waived = False
        self.bed_id = self.day * 1440 + 1260
        self.school_id = self.day * 1440 + 780
        self.break_id = self.day * (1 << 32) + 1
        self.rest_end = time.monotonic() + 300 if scenario == "eye_care" else 0
        self.activity: list[Json] = []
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

    def record(self, action: str, minutes: int, now: int) -> None:
        self.activity.append({"version": 1, "day_index": self.day, "occurred_at": now,
                              "action": action, "minutes": minutes, "effective_minutes": minutes})
        del self.activity[:-30]

    def rules(self) -> Json:
        return {
            "version": 2, "week": [{"mode": "limit", "minutes": self.default_limit} for _ in range(7)],
            "today_override_present": self.override is not None, "today_override_day_index": self.day,
            "today_override_mode": "unlimited" if self.override == -1 else "limit",
            "today_override_minutes": max(0, self.override or 0),
            "bedtime_enabled": True, "eye_care_enabled": True, "eye_care_play_minutes": 40,
            "eye_care_rest_minutes": 5, "force_docked": self.scenario == "dock",
            "undocked_limit_enabled": True, "undocked_daily_minutes": 30,
        }

    def dashboard(self, now: int) -> Json:
        limit = self.default_limit if self.override is None else self.override
        unlimited = limit == -1
        remaining = max(0, limit - self.used) if not unlimited else -1
        bed_active = self.scenario == "bedtime"
        school_active = self.scenario == "school"
        school_window = {"id": self.school_id, "day": self.day, "start": 780, "end": 840}
        rest_seconds = max(0, int(self.rest_end - time.monotonic()))
        reasons = {"daily_allowance": remaining == 0, "bedtime": bed_active and not self.bed_skipped,
                   "school": school_active and not self.school_skipped, "eye_care": rest_seconds > 0,
                   "dock": self.scenario == "dock" and not self.waived}
        today = {"day_index": self.day, "mode": 2 if unlimited else 1, "minutes": max(0, limit),
                 "rule_source": "today_override" if self.override is not None else "weekly", "calendar_covered": False}
        rules = self.rules()
        state = {
            "day_index": self.day, "restricted_now": int(any(reasons.values()) or self.disabled),
            "blocked_today": int(remaining == 0), "limited_today": int(not unlimited),
            "unrestricted_today": int(unlimited), "remaining_available": not unlimited,
            "remaining_minutes": remaining, "played_minutes_available": True, "played_minutes": self.used,
            "forecast": [today], "rule_source": today["rule_source"], "restriction_reasons": reasons,
            "bedtime": {"enabled": True, "active": bed_active, "skipped": self.bed_skipped,
                        "window_instance_id": self.bed_id if bed_active else 0, "start_minute": 1260, "end_minute": 420,
                        "next_available": not bed_active, "next_start_minute": 1260, "next_end_minute": 420,
                        "skipped_window": {"available": self.bed_skipped, "window_instance_id": self.bed_id,
                                           "start_minute": 1260, "end_minute": 420}},
            "school": {"enabled": True, "current": school_window if reasons["school"] else None,
                       "next": None if school_active else school_window,
                       "skipped": school_window if self.school_skipped else None},
            "eye_care": {"enabled": True, "phase": "resting" if rest_seconds else "playing", "used_minutes": 40 if rest_seconds else 12,
                         "play_minutes": 40, "rest_minutes": 5, "rest_remaining_seconds": rest_seconds,
                         "break_id": self.break_id if rest_seconds else 0},
            "dock": {"available": True, "operation_mode": "undocked" if self.scenario == "dock" else "docked",
                     "force_docked": rules["force_docked"], "undocked_limit_enabled": True, "undocked_daily_minutes": 30,
                     "usage_available": True, "remaining_minutes": 0 if self.scenario == "dock" else 30,
                     "waived_today": self.waived},
        }
        return {"ok": True, "state": state, "setup": {"phase": "active"}, "environment": None, "recent_events": [],
                "rules_sha256": sha256(encode(rules)), "rules_summary": {**rules, "today": today},
                "activity": self.activity, "disable_flag_present": self.disabled,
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
        self.validate_args(kind, args)
        if day and day != self.day:
            raise ProtocolError(103)
        if rules_hash and not hmac.compare_digest(rules_hash.lower(), sha256(encode(self.rules()))):
            raise ProtocolError(606)
        self.nonces[nonce.lower()] = now + 600
        session.seq = seq

        if request_id in self.results:
            if self.results[request_id].payload_raw != payload_raw:
                return 409, {"ok": False, "reason": "request_id_conflict"}
            return self.lookup(request_id, include_id=True)
        code = self.apply(kind, args, now)
        receipt = {"version": 1, "request_id": request_id, "type": kind, "status": "error" if code else "ok",
                   "state": self.dashboard(now)["state"]}
        if code:
            receipt["error"] = {"code": code, "reason": ERRORS[code][1]}
        self.results[request_id] = Result(payload_raw, receipt, time.monotonic() + .2)
        return self.lookup(request_id, include_id=True)

    @staticmethod
    def validate_args(kind: str, args: Json) -> None:
        fields = {
            "add_today_minutes": ("minutes", 1, 1440), "set_today_limit": ("minutes", 1, 1440),
            "skip_bedtime": ("window_instance_id", 1, (1 << 64) - 1),
            "clear_bedtime_skip": ("window_instance_id", 1, (1 << 64) - 1),
            "skip_school": ("window_instance_id", 1, (1 << 64) - 1),
            "clear_school_skip": ("window_instance_id", 1, (1 << 64) - 1),
            "skip_eye_care_break": ("break_id", 1, (1 << 64) - 1),
            "waive_dock_policy_today": ("expected_day_index", 1, 65535),
        }
        if kind in fields:
            key, low, high = fields[kind]
            if not integer(args.get(key), low, high):
                raise ProtocolError(101)

    def apply(self, kind: str, args: Json, now: int) -> int:
        if self.disabled and kind not in {"status", "skip_bedtime", "skip_school",
                                         "waive_dock_policy_today", "skip_eye_care_break"}:
            return 300
        mins = args.get("minutes", 0)
        if kind == "add_today_minutes":
            reasons = self.dashboard(now)["state"]["restriction_reasons"]
            for reason, code in (("bedtime", 317), ("school", 331), ("dock", 326), ("eye_care", 324)):
                if reasons[reason]:
                    return code
            base = self.default_limit if self.override is None else self.used if self.override == -1 else self.override
            self.override = min(1440, max(base, self.used) + min(mins, 240))
            self.record("today_add", min(mins, 240), now)
        elif kind == "set_today_limit":
            self.override = mins
            self.record("today_limit", mins, now)
        elif kind == "disable_today_limit":
            self.override = -1
            self.record("today_unlimited", 0, now)
        elif kind == "restore_today_policy":
            self.override = None
            self.record("today_restore", 0, now)
        elif kind in {"skip_bedtime", "clear_bedtime_skip"}:
            skip = kind == "skip_bedtime"
            if self.scenario != "bedtime" or args["window_instance_id"] != self.bed_id or self.bed_skipped == skip:
                return 318
            self.bed_skipped = skip
            self.record("bedtime_skip" if skip else "bedtime_skip_cleared", 0, now)
        elif kind in {"skip_school", "clear_school_skip"}:
            skip = kind == "skip_school"
            if self.scenario != "school" or args["window_instance_id"] != self.school_id or self.school_skipped == skip:
                return 332
            self.school_skipped = skip
            self.record("school_skip" if skip else "school_skip_cleared", 0, now)
        elif kind == "skip_eye_care_break":
            if time.monotonic() >= self.rest_end or args["break_id"] != self.break_id:
                return 322
            self.rest_end = 0
            self.record("eye_care_skip", 0, now)
        elif kind == "waive_dock_policy_today":
            if args["expected_day_index"] != self.day:
                return 329
            self.waived = True
        return 0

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
        app = self.server.preview
        page = path in {"/", "/index.html"}
        post = path in {API + "/actions", API + "/session"}
        known_get = path in {API + "/health", API + "/challenge", API + "/dashboard"} or path.startswith(RESULTS)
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
        session = app.authenticate(self.command, path, self.headers, body, now)
        if path == API + "/dashboard":
            return 200, app.dashboard(now)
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
