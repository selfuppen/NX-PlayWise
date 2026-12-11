from __future__ import annotations

import argparse
from collections.abc import Iterator
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from datetime import date, datetime, timezone
import gzip
import hashlib
import hmac
import json
import os
from pathlib import Path
import re
import select
import socket
import subprocess
import tempfile
import time
from typing import Any


DEVICE = "lan-e2e-switch"
NOW = int(datetime(2026, 10, 20, 12, tzinfo=timezone.utc).timestamp())
DAY = (date(2026, 10, 20) - date(2020, 1, 1)).days
REMOTE_SECRET = hashlib.sha256(b"LAN e2e initial remote secret").hexdigest()
ROTATED_SECRET = hashlib.sha256(b"LAN e2e rotated remote secret").hexdigest().upper()
GRANT_SECRET = hashlib.sha256(b"LAN e2e offline grant secret").hexdigest()
PIN_HASH = hashlib.sha256(b"LAN e2e PIN hash").hexdigest()
PIN_SALT = "lan-e2e-test-pin-salt"
SECRETS = (REMOTE_SECRET, ROTATED_SECRET, GRANT_SECRET, PIN_HASH, PIN_SALT)
PRIVATE_KEYS = ("remote_secret", "grant_secret", "pin_hash", "pin_salt", "session_key", "lan_key")
TIMEOUT = 5
API = "/api/v1"
DASHBOARD = f"{API}/dashboard"
ACTIONS = f"{API}/actions"
HEALTH = f"{API}/health"
RESULTS = f"{API}/results"
WEEK = [{"mode": "limit", "minutes": 60} for _ in range(7)]
BEDTIME = {
    "bedtime_enabled": True,
    "bedtime_calendar_enabled": False,
    "bedtime_holiday_mode": "inherit",
    "bedtime_makeup_mode": "inherit",
    "bedtime_scheduled_present": False,
}
BEDTIME_WEEK = [{"enabled": True, "start_minute": 1260, "end_minute": 420} for _ in range(7)]
CSP = (
    "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; "
    "connect-src 'self'; img-src 'self' data:; base-uri 'none'; form-action 'none'; "
    "frame-ancestors 'none'"
)
JsonObject = dict[str, Any]


def derive_lan_key(secret: str, device_id: str) -> bytes:
    return hmac.digest(secret.encode(), f"playwise:remote:lan:v1:{device_id}".encode(), "sha256")


def session_proof(key: bytes, device_id: str, challenge_id: str, challenge: str, nonce: str) -> str:
    message = f"session:{device_id}:{challenge_id}:{challenge}:{nonce}"
    return hmac.digest(key, message.encode(), "sha256").hex()


def derive_session_key(key: bytes, session_id: str, challenge: str, nonce: str) -> bytes:
    return hmac.digest(key, f"skey:{session_id}:{challenge}:{nonce}".encode(), "sha256")


def http_signature(key: bytes, method: str, path: str, timestamp: int, nonce: str, body: bytes) -> str:
    message = "\n".join((method, path, str(timestamp), nonce, hashlib.sha256(body).hexdigest()))
    return hmac.digest(key, message.encode(), "sha256").hex()


def envelope_signature(key: bytes, metadata: JsonObject, payload_raw: bytes) -> str:
    fields = ("device_id", "request_id", "timestamp", "nonce", "seq", "expected_day_index",
              "expected_rules_sha256")
    message = "\n".join(("env:v1", *(str(metadata[name]) for name in fields),
                         hashlib.sha256(payload_raw).hexdigest()))
    return hmac.digest(key, message.encode(), "sha256").hex()


def json_bytes(data: JsonObject) -> bytes:
    return json.dumps(data, ensure_ascii=False).encode("utf-8")


def replace_bytes(path: Path, data: bytes) -> None:
    staging = path.with_suffix(path.suffix + ".new")
    staging.write_bytes(data)
    staging.replace(path)


def credentials(secret: str) -> JsonObject:
    return {"version": 1, "grant_secret": GRANT_SECRET, "remote_secret": secret}


def remote_config(epoch: int) -> JsonObject:
    return {"version": 1, "lan_enabled": True, "lan_port": 8787, "key_epoch": epoch}


def seed(root: Path) -> None:
    for directory in ("activity", "flags", "web"):
        (root / directory).mkdir()
    # The real scheduler checks the active installation's build and environment
    # fingerprint before accepting changes, even on Host.
    version_header = Path(__file__).resolve().parents[2] / "common" / "version.h"
    version = re.search(r'^#define PLAYWISE_VERSION "([^"]+)"$', version_header.read_text(encoding="utf-8"),
                        re.MULTILINE)
    assert version is not None, version_header
    release_id = "lan-e2e-fixture"
    environment = {
        "hos": "22.5.0", "firmware_hash": "lan-e2e-firmware", "model": "mariko-oled",
        "atmosphere": True, "atmosphere_version": "1.11.2",
    }
    fixtures = {
        "config.json": {"version": 1, "device_id": DEVICE, "max_add_minutes": 240},
        "credentials.json": credentials(REMOTE_SECRET),
        "auth.json": {"version": 1, "pin_hash": PIN_HASH, "pin_salt": PIN_SALT},
        "remote.json": remote_config(1),
        "state.json": {"version": 1},
        "setup.json": {
            "version": 1, "phase": "active", "compatibility_status": "verified",
            "restriction_cleared": True, "snapshot_available": True, "activate_after": 0,
            "last_error": "",
        },
        "build.json": {"profile": "release", "playwise_version": version[1], "release_id": release_id},
        "compatibility.json": {"version": 1, "status": "verified", "release_id": release_id,
                               "environment": environment, "accepted_at": NOW},
        "environment.json": {"read_ok": True, **environment},
        "rules.json": {
            "version": 2, "week": WEEK, **BEDTIME, "bedtime_week": BEDTIME_WEEK,
            "school": {"enabled": True, "pause_on_holidays": False, "days": [[[780, 840]]] * 7,
                       "date": {"mode": 0, "start": 0, "end": 0, "windows": []}},
            "eye_care_enabled": True, "eye_care_play_minutes": 40, "eye_care_rest_minutes": 10,
            "force_docked": True, "undocked_limit_enabled": False, "undocked_daily_minutes": 30,
        },
    }
    for filename, data in fixtures.items():
        (root / filename).write_bytes(json_bytes(data))
    (root / "operation-mode.txt").write_bytes(b"docked\n")
    # Keep each valid record below the history line limit while exercising redaction.
    activity = []
    for index, (name, secret) in enumerate(zip(
        ("remote_secret", "grant_secret", "pin_hash", "pin_salt"),
        (REMOTE_SECRET, GRANT_SECRET, PIN_HASH, PIN_SALT),
    )):
        activity.append(json_bytes({
            "version": 1, "occurred_at": NOW - 60 + index, "day_index": DAY, "action": "today_add",
            "minutes": 5, "effective_minutes": 5, name: secret,
        }))
    (root / "activity" / "history.jsonl").write_bytes(b"\n".join(activity) + b"\n")


@contextmanager
def running_server(executable: Path, root: Path) -> Iterator[int]:
    with subprocess.Popen([str(executable), "--root", str(root), "--now", str(NOW)],
                          stdout=subprocess.PIPE, stdin=subprocess.DEVNULL) as process:
        try:
            assert process.stdout is not None
            ready = b""
            deadline = time.monotonic() + TIMEOUT
            while b"\n" not in ready and len(ready) < 32:
                readable, _, _ = select.select([process.stdout], [], [], max(0, deadline - time.monotonic()))
                if not readable:
                    break
                data = os.read(process.stdout.fileno(), 32)
                if not data:
                    break
                ready += data
            match = re.fullmatch(rb"READY ([0-9]+)\n", ready)
            assert match, f"Host server readiness line: {ready!r}, exit code: {process.poll()}"
            port = int(match[1])
            assert 0 < port <= 65535, port
            yield port
            assert process.poll() is None, f"Host server exited early: {process.returncode}"
            (root / ".test-stop").touch()
            assert process.wait(timeout=TIMEOUT) == 0, f"Host server exit code: {process.returncode}"
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=TIMEOUT)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


@dataclass(frozen=True)
class Response:
    status: int
    headers: dict[str, str]
    body: bytes
    wire: bytes

    def json(self, status: int, code: int | None = None, reason: str | None = None) -> JsonObject:
        assert self.status == status, (status, self.status, self.body[:1200])
        assert self.headers["content-type"] == "application/json; charset=utf-8", self.headers
        value = json.loads(self.body)
        assert isinstance(value, dict), value
        if code is not None:
            assert value["error_code"] == code, value
        if reason is not None:
            assert value["reason"] == reason, value
        assert value["ok"] is (status < 400), value
        return value


def receive(sock: socket.socket, *, head: bool = False, allow_reset: bool = False) -> Response:
    chunks = bytearray()
    while True:
        try:
            data = sock.recv(4096)
        except ConnectionResetError:
            if not allow_reset:
                raise
            break
        if not data:
            break
        chunks.extend(data)
        assert len(chunks) <= 256 * 1024, "HTTP response exceeds the test bound"
    wire = bytes(chunks)
    raw_header, separator, body = wire.partition(b"\r\n\r\n")
    assert separator, wire[:200]
    status_line, *header_lines = raw_header.decode("ascii").split("\r\n")
    version, status, _ = status_line.split(" ", 2)
    assert version == "HTTP/1.1", status_line
    headers = {}
    for line in header_lines:
        name, value = line.split(":", 1)
        name = name.lower()
        assert name not in headers, line
        headers[name] = value.strip()
    assert headers["connection"] == "close", headers
    assert len(body) == (0 if head else int(headers["content-length"])), (headers, len(body))
    return Response(int(status), headers, body, wire)


def assert_redacted(response: Response) -> None:
    for secret in SECRETS:
        assert secret.encode() not in response.wire, "HTTP response contains a fixture secret"
    for key in PRIVATE_KEYS:
        assert f'"{key}"'.encode() not in response.wire, f"HTTP response contains {key}"


class Client:
    def __init__(self, port: int, root: Path) -> None:
        self.port = port
        self.root = root
        self.now = NOW
        self.counter = 0
        self.seq = 0
        self.session_id = ""
        self.key = b""

    def connect(self) -> socket.socket:
        return socket.create_connection(("127.0.0.1", self.port), timeout=TIMEOUT)

    def request_bytes(self, method: str, path: str, fields: str = "", body: bytes = b"") -> bytes:
        header = f"{method} {path} HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\n{fields}\r\n"
        return header.encode("ascii") + body

    def raw(self, wire: bytes, *, head: bool = False, allow_reset: bool = False) -> Response:
        with self.connect() as sock:
            sock.sendall(wire)
            return receive(sock, head=head, allow_reset=allow_reset)

    def request(self, method: str, path: str, body: bytes = b"", *, signed: bool = False,
                nonce: str | None = None, timestamp: int | None = None) -> Response:
        fields = ""
        if method == "POST":
            fields = f"Content-Type: application/json\r\nContent-Length: {len(body)}\r\n"
        if signed:
            assert self.session_id and self.key
            stamp = self.now if timestamp is None else timestamp
            nonce = nonce or self.nonce()
            signature = http_signature(self.key, method, path, stamp, nonce, body)
            fields += (f"X-PlayWise-Session: {self.session_id}\r\nX-PlayWise-Timestamp: {stamp}\r\n"
                       f"X-PlayWise-Nonce: {nonce}\r\nX-PlayWise-Signature: {signature}\r\n")
        return self.raw(self.request_bytes(method, path, fields, body), head=method == "HEAD")

    def set_clock(self, offset: int) -> None:
        replace_bytes(self.root / ".test-clock-offset", f"{offset}\n".encode("ascii"))
        self.now = NOW + offset

    def nonce(self) -> str:
        self.counter += 1
        return f"{0xAB00000000000000 + self.counter:016x}"

    def challenge(self) -> JsonObject:
        response = self.request("GET", f"{API}/challenge")
        assert_redacted(response)
        challenge = response.json(200)
        assert set(challenge) == {"ok", "challenge_id", "challenge", "expires_at", "server_time"}
        for name in ("challenge_id", "challenge"):
            assert re.fullmatch("[0-9a-f]{32}", challenge[name]), challenge
        assert challenge["server_time"] == self.now and challenge["expires_at"] == self.now + 60, challenge
        return challenge

    def session_request(self, challenge: JsonObject, secret: str,
                        *, invalid: bool = False) -> tuple[bytes, str]:
        nonce = self.nonce()
        proof = session_proof(derive_lan_key(secret, DEVICE), DEVICE, challenge["challenge_id"],
                              challenge["challenge"], nonce)
        if invalid:
            proof = ("0" if proof[0] != "0" else "1") + proof[1:]
        return json_bytes({"device_id": DEVICE, "challenge_id": challenge["challenge_id"],
                           "client_nonce": nonce, "proof": proof}), nonce

    def handshake(self, secret: str = REMOTE_SECRET) -> bytes:
        challenge = self.challenge()
        body, nonce = self.session_request(challenge, secret)
        response = self.request("POST", f"{API}/session", body)
        assert_redacted(response)
        session = response.json(200)
        assert set(session) == {"ok", "session_id", "expires_at", "server_time"}, session
        assert re.fullmatch("[0-9a-f]{32}", session["session_id"]), session
        assert session["server_time"] == self.now and session["expires_at"] == self.now + 900, session
        self.session_id = session["session_id"]
        self.key = derive_session_key(derive_lan_key(secret, DEVICE), self.session_id,
                                      challenge["challenge"], nonce)
        self.seq = 0
        return body

    def action(self, request_id: str, kind: str, arguments: JsonObject | None = None, *,
               day: int = DAY, rules_hash: str = "", action_nonce: str | None = None,
               http_nonce: str | None = None, seq: int | None = None,
               envelope_timestamp: int | None = None) -> Response:
        if seq is None:
            self.seq += 1
            seq = self.seq
        # Keep spaces and field order in the actual bytes signed and sent.
        payload = json_bytes({"version": 1, "request_id": request_id, "type": kind,
                              "created_at": self.now, "payload": arguments or {}})
        meta = {"envelope_version": 1, "device_id": DEVICE, "request_id": request_id,
                "timestamp": self.now if envelope_timestamp is None else envelope_timestamp,
                "nonce": action_nonce or self.nonce(), "seq": seq,
                "expected_day_index": day, "expected_rules_sha256": rules_hash}
        signature = envelope_signature(self.key, meta, payload)
        body = (json_bytes(meta)[:-1] + b', "payload": ' + payload
                + b', "signature": "' + signature.encode("ascii") + b'"}')
        return self.request("POST", ACTIONS, body, signed=True, nonce=http_nonce)

    def dashboard(self) -> JsonObject:
        response = self.request("GET", DASHBOARD, signed=True)
        assert_redacted(response)
        return response.json(200)

    def result(self, request_id: str) -> Response:
        return self.request("GET", f"{RESULTS}/{request_id}", signed=True)


def receipt(response: Response, request_id: str, kind: str, *, error: bool = False) -> JsonObject:
    ready = response.json(200)
    assert ready["status"] == "ready", ready
    result = ready["receipt"]
    assert result["request_id"] == request_id and result["type"] == kind, result
    assert result["status"] == ("error" if error else "ok"), result
    return result


def test_health_and_page(client: Client) -> None:
    health = client.request("GET", HEALTH)
    assert_redacted(health)
    # The health field describes remote.json. READY reports the actual test socket.
    assert health.json(200) == {
        "ok": True, "protocol_version": 1, "lan_port": 8787,
        "backend_ready": True, "quiescing": False,
    }
    html = b"<!doctype html><title>PlayWise LAN</title><pre>" + hashlib.shake_256(
        b"PlayWise host HTTP streaming"
    ).hexdigest(48 * 1024).encode("ascii") + b"</pre>"
    content = gzip.compress(html, mtime=0)
    assert len(content) > 20 * 1024
    page = client.root / "web" / "index.html.gz"
    page.write_bytes(content)
    expected_headers = {
        "content-encoding": "gzip", "content-length": str(len(content)),
        "cache-control": "no-store", "x-content-type-options": "nosniff",
        "x-frame-options": "DENY", "referrer-policy": "no-referrer",
        "content-security-policy": CSP,
    }
    for method, path in (("GET", "/"), ("GET", "/index.html"), ("HEAD", "/")):
        response = client.request(method, path)
        assert response.status == 200, (method, path, response.status)
        assert {name: response.headers.get(name) for name in expected_headers} == expected_headers
        if method == "HEAD":
            assert response.body == b""
        else:
            assert response.body == content
            assert hashlib.sha256(gzip.decompress(response.body)).digest() == hashlib.sha256(html).digest()
    page.unlink()
    client.request("GET", "/").json(503, reason="web_unavailable")
    page.write_bytes(content)
    assert client.request("GET", "/").body == content


def test_handshake(client: Client) -> None:
    client.request("GET", DASHBOARD).json(401, 600, "remote_auth_required")
    body = client.handshake()
    client.request("POST", f"{API}/session", body).json(401, 602, "remote_challenge_expired")

    body, _ = client.session_request(client.challenge(), REMOTE_SECRET)
    client.set_clock(61)
    client.request("POST", f"{API}/session", body).json(401, 602, "remote_challenge_expired")
    for attempt in range(1, 6):
        body, _ = client.session_request(client.challenge(), REMOTE_SECRET, invalid=True)
        response = client.request("POST", f"{API}/session", body)
        if attempt < 5:
            response.json(401, 601, "remote_auth_invalid")
        else:
            assert response.json(429, 604, "remote_auth_locked")["retry_after"] == 60
            assert response.headers["retry-after"] == "60"
    locked = client.request("GET", f"{API}/challenge")
    assert locked.json(429, 604, "remote_auth_locked")["retry_after"] == 60
    assert locked.headers["retry-after"] == "60"
    client.set_clock(122)
    client.handshake()
    for skew in (-301, -300, 300, 301):
        response = client.request("GET", f"{RESULTS}/clock-boundary", signed=True, timestamp=client.now + skew)
        if abs(skew) == 300:
            response.json(404, reason="not_found")
        else:
            response.json(409, 603, "remote_replay_detected")
        response = client.action(f"clock-{skew}", "status", envelope_timestamp=client.now + skew)
        if abs(skew) == 300:
            receipt(response, f"clock-{skew}", "status")
        else:
            response.json(409, 603, "remote_replay_detected")


def test_dashboard_and_actions(client: Client) -> None:
    client.handshake()
    dashboard = client.dashboard()
    assert {"state", "setup", "environment", "recent_events", "rules_sha256", "rules_summary",
            "activity", "remote"} <= dashboard.keys(), dashboard.keys()
    assert dashboard["setup"]["phase"] == "active", dashboard["setup"]
    assert dashboard["environment"]["available"] is True, dashboard["environment"]
    assert isinstance(dashboard["recent_events"], list)
    assert dashboard["rules_sha256"] == hashlib.sha256((client.root / "rules.json").read_bytes()).hexdigest()
    assert dashboard["remote"] == {
        "protocol_version": 1, "device_id": DEVICE, "lan_port": 8787, "key_epoch": 1, "server_time": NOW,
    }
    summary = dashboard["rules_summary"]
    assert summary["bedtime_enabled"] and summary["school"]["enabled"] and summary["eye_care_enabled"]
    assert summary["force_docked"]
    assert [(event["occurred_at"], event["minutes"]) for event in dashboard["activity"]] == [
        (NOW - 60 + index, 5) for index in range(4)
    ], dashboard["activity"]
    assert dashboard["state"]["remaining_minutes"] == 60

    assert receipt(client.action("status", "status"), "status", "status")["state"]["remaining_minutes"] == 60
    set_limit = client.action("set-90", "set_today_limit", {"minutes": 90}, rules_hash=dashboard["rules_sha256"])
    assert receipt(set_limit, "set-90", "set_today_limit")["state"]["remaining_minutes"] == 90
    assert client.dashboard()["state"]["remaining_minutes"] == 90
    added = client.action("add-10", "add_today_minutes", {"minutes": 10})
    assert receipt(added, "add-10", "add_today_minutes")["state"]["remaining_minutes"] == 100
    assert client.dashboard()["state"]["remaining_minutes"] == 100
    receipt(client.action("unlimited", "disable_today_limit"), "unlimited", "disable_today_limit")
    assert client.dashboard()["state"]["unrestricted_today"] == 1
    receipt(client.action("restore", "restore_today_policy"), "restore", "restore_today_policy")
    baseline = client.dashboard()
    assert baseline["state"]["unrestricted_today"] == 0 and baseline["state"]["remaining_minutes"] == 60

    eye = client.action("eye-inactive", "skip_eye_care_break", {"break_id": 1})
    eye_error = receipt(eye, "eye-inactive", "skip_eye_care_break", error=True)["error"]
    assert (eye_error["code"], eye_error["reason"]) == (322, "eye_care_break_not_active"), eye_error
    assert not baseline["state"]["dock"]["waived_today"]
    replace_bytes(client.root / "operation-mode.txt", b"undocked\n")
    client.set_clock(1)
    assert client.dashboard()["state"]["restriction_reasons"]["dock"] is True
    waiver = client.action("waiver", "waive_dock_policy_today", {"expected_day_index": DAY})
    receipt(waiver, "waiver", "waive_dock_policy_today")
    after_waiver = client.dashboard()["state"]
    assert after_waiver["dock"]["waived_today"] is True
    assert after_waiver["restriction_reasons"]["dock"] is False
    assert json.loads((client.root / "state.json").read_bytes())["dock_waived"] is True

    client.set_clock(3660)  # 13:01 UTC, inside the school window.
    client.handshake()
    school = client.dashboard()["state"]["school"]
    school_id = school["current"]["id"]
    args = {"window_instance_id": school_id}
    receipt(client.action("skip-school", "skip_school", args), "skip-school", "skip_school")
    school = client.dashboard()["state"]["school"]
    assert school["current"] is None and school["skipped"]["id"] == school_id, school
    clear = client.action("clear-school-skip", "clear_school_skip", args)
    receipt(clear, "clear-school-skip", "clear_school_skip")
    school = client.dashboard()["state"]["school"]
    assert school["current"]["id"] == school_id and school["skipped"] is None, school

    client.set_clock(32460)  # 21:01 UTC, inside the bedtime window.
    client.handshake()
    before_bedtime = client.dashboard()["state"]
    bedtime = before_bedtime["bedtime"]
    assert before_bedtime["restriction_reasons"]["bedtime"] is True, bedtime
    args = {"window_instance_id": bedtime["window_instance_id"]}
    receipt(client.action("skip-bedtime", "skip_bedtime", args), "skip-bedtime", "skip_bedtime")
    skipped = client.dashboard()["state"]
    assert skipped["bedtime"]["skipped"] is True
    assert skipped["restriction_reasons"]["bedtime"] is False
    clear = client.action("clear-bedtime-skip", "clear_bedtime_skip", args)
    receipt(clear, "clear-bedtime-skip", "clear_bedtime_skip")
    restored = client.dashboard()["state"]
    assert restored["bedtime"]["skipped"] is False
    assert restored["restriction_reasons"]["bedtime"] is True


def test_deferred_result(client: Client) -> None:
    client.handshake()
    request_id = "deferred-limit"
    kind = "set_today_limit"
    (client.root / ".test-defer-once").touch()
    pending = client.action(request_id, kind, {"minutes": 90})
    assert pending.json(202) == {"ok": True, "status": "pending", "request_id": request_id}
    result_path = client.root / "results" / f"{request_id}.json"
    pending_path = client.root / "inbox" / "pending" / f"{request_id}.json"
    assert json.loads(pending_path.read_bytes())["payload"] == {"minutes": 90}
    assert not result_path.exists()
    client.action(request_id, kind, {"minutes": 95}).json(409, reason="request_id_conflict")
    assert pending_path.exists() and not result_path.exists()
    result = receipt(client.result(request_id), request_id, kind)
    assert result == json.loads(result_path.read_bytes()) and not pending_path.exists()
    assert result["state"]["remaining_minutes"] == 90
    assert client.dashboard()["state"]["remaining_minutes"] == 90
    client.result("absent-result").json(404, reason="not_found")


def test_security_and_operations(client: Client) -> None:
    client.handshake()
    replay = "remote_replay_detected"
    same = client.nonce()
    add = "add_today_minutes"
    client.action("same-nonce", add, {"minutes": 10}, action_nonce=same,
                  http_nonce=same).json(409, 603, replay)
    http_nonce, action_nonce = client.nonce(), client.nonce()
    first = client.action("idempotent", add, {"minutes": 15}, action_nonce=action_nonce, http_nonce=http_nonce)
    initial = receipt(first, "idempotent", add)
    assert initial["state"]["remaining_minutes"] == 75
    client.action("old-http", add, {"minutes": 15}, http_nonce=http_nonce.upper()).json(409, 603, replay)
    client.action("old-action", add, {"minutes": 15}, action_nonce=action_nonce).json(409, 603, replay)
    client.action("old-seq", add, {"minutes": 15}, seq=1).json(409, 603, replay)

    duplicate = client.action("idempotent", add, {"minutes": 15})
    assert receipt(duplicate, "idempotent", add) == initial
    view = client.dashboard()
    assert view["state"]["remaining_minutes"] == 75
    assert sum(event["action"] == "today_add" and event["minutes"] == 15 for event in view["activity"]) == 1

    forbidden = {
        "complete_setup": {},
        "restore_install_snapshot": {},
        "create_config_backup": {},
        "restore_config_backup": {"groups": 1, "stage_id": "forbidden-restore", "sha256": "a" * 64},
        "set_weekly_template": {"days": WEEK},
        "set_bedtime_policy": {**BEDTIME, "bedtime_days": BEDTIME_WEEK, "activation": "immediate"},
        "import_holiday_calendar": {"file_name": "test-calendar.json", "sha256": "b" * 64},
        "offline_code": {"code": "12345678"},
    }
    for kind, args in forbidden.items():
        client.action(kind, kind, args).json(403, 605, "remote_request_forbidden")
        client.result(kind).json(404, reason="not_found")

    rules_path = client.root / "rules.json"
    old_hash = view["rules_sha256"]
    rules = json.loads(rules_path.read_bytes())
    rules["eye_care_play_minutes"] = 45
    replace_bytes(rules_path, json_bytes(rules))
    client.action("stale-rules", add, {"minutes": 15}, rules_hash=old_hash).json(409, 606, "remote_rules_conflict")
    client.action("stale-day", add, {"minutes": 15}, day=DAY - 1).json(409, 103, "request_expired")
    view = client.dashboard()
    assert view["rules_sha256"] == hashlib.sha256(rules_path.read_bytes()).hexdigest() != old_hash
    assert view["rules_summary"]["eye_care_play_minutes"] == 45
    assert view["state"]["remaining_minutes"] == 75

    disable = client.root / "flags" / "disable.flag"
    disable.write_bytes(b"manual-test\n")
    denied = client.action("disabled-add", add, {"minutes": 15})
    error = receipt(denied, "disabled-add", add, error=True)["error"]
    assert (error["code"], error["reason"]) == (300, "disabled"), error
    assert client.dashboard()["disable_flag_present"] is True
    waived = client.action("disabled-waive", "waive_dock_policy_today", {"expected_day_index": DAY})
    receipt(waived, "disabled-waive", "waive_dock_policy_today")
    assert client.dashboard()["state"]["dock"]["waived_today"] is True
    disable.unlink()
    assert client.dashboard()["disable_flag_present"] is False

    quiescing = client.root / ".test-quiescing"
    quiescing.touch()
    client.request("GET", DASHBOARD, signed=True).json(503, 607, "remote_quiescing")
    client.action("quiescing-add", add, {"minutes": 15}).json(503, 607, "remote_quiescing")
    assert client.request("GET", HEALTH).json(200)["quiescing"] is True
    quiescing.unlink()
    assert client.dashboard()["state"]["remaining_minutes"] == 75
    assert client.request("GET", HEALTH).json(200)["quiescing"] is False

    replace_bytes(client.root / "remote.json", json_bytes(remote_config(2)))
    client.request("GET", DASHBOARD, signed=True).json(401, 600, "remote_auth_required")
    client.handshake()
    assert client.dashboard()["remote"]["key_epoch"] == 2
    replace_bytes(client.root / "credentials.json", json_bytes(credentials(ROTATED_SECRET)))
    client.request("GET", DASHBOARD, signed=True).json(401, 600, "remote_auth_required")
    client.handshake(ROTATED_SECRET)
    assert client.dashboard()["state"]["remaining_minutes"] == 75


def test_tcp_boundaries(client: Client) -> None:
    get_health = client.request_bytes("GET", HEALTH)
    with client.connect() as sock:
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        for byte in get_health:
            assert sock.send(bytes((byte,))) == 1
            time.sleep(0.001)
        receive(sock).json(200)
    with client.connect() as sock:
        sock.sendall(get_health[:-2])
        sock.shutdown(socket.SHUT_WR)
        assert sock.recv(1) == b"", "Incomplete request on a half-closed socket must close cleanly"
    client.request("GET", HEALTH).json(200)

    client.request("DELETE", HEALTH).json(405, 101, "bad_request")
    for path in ("/../credentials.json", f"{RESULTS}/../../auth"):
        response = client.request("GET", path)
        assert response.status in (400, 404), (path, response.status)
        assert_redacted(response)
    malformed = (
        ("Transfer-Encoding: chunked\r\n", 400),
        ("Content-Length: 0\r\nContent-Length: 0\r\n", 400),
        ("X-Padding: " + "a" * 4096 + "\r\n", 431),
        ("Content-Length: 6145\r\n", 413),
    )
    for fields, status in malformed:
        # The oversized Content-Length must be rejected before the body arrives.
        # For the long header, surplus unread bytes can cause a reset on close.
        wire = client.request_bytes("POST", ACTIONS, fields)
        client.raw(wire, allow_reset=status == 431).json(status, 101, "bad_request")
    # At the exact body limit, parsing proceeds to JSON validation.
    client.request("POST", f"{API}/session", b"a" * 6144).json(400, 101, "bad_request")

    with ExitStack() as sockets:
        slow = [sockets.enter_context(client.connect()) for _ in range(4)]
        for sock in slow:
            sock.sendall(get_health[:-2])
        queued = sockets.enter_context(client.connect())
        queued.sendall(get_health)
        readable, _, _ = select.select([*slow, queued], [], [], 0.2)
        assert not readable, "Four partial requests must occupy every slot before the clock jump"
        replace_bytes(client.root / ".test-tick-jump-ms", b"11000\n")
        for sock in slow:
            assert sock.recv(1) == b"", "Slow connection still open after its 10-second deadline"
        receive(queued).json(200)
    client.request("GET", HEALTH).json(200)


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the PlayWise LAN v1 TCP/HTTP black-box suite")
    parser.add_argument("host_server", type=Path)
    executable = parser.parse_args().host_server.resolve(strict=True)
    if not __debug__:
        raise RuntimeError("The LAN regression suite requires Python assertions")
    for test in (test_health_and_page, test_handshake, test_dashboard_and_actions,
                 test_deferred_result, test_security_and_operations, test_tcp_boundaries):
        with tempfile.TemporaryDirectory(prefix="playwise-lan-") as directory:
            root = Path(directory)
            seed(root)
            with running_server(executable, root) as port:
                test(Client(port, root))
        print(f"{test.__name__}: passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
