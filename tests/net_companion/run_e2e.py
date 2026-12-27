from __future__ import annotations

import argparse
from collections.abc import Iterator
from concurrent.futures import ThreadPoolExecutor, as_completed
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
import sys
import tempfile
from threading import Barrier
import time
from typing import Any


DEVICE = "lan-e2e-switch"
NOW = int(datetime(2026, 10, 20, 12, tzinfo=timezone.utc).timestamp())
DAY = (date(2026, 10, 20) - date(2020, 1, 1)).days
ACTIVE_EYE_BREAK_ID = 777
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
RULE_EDITS = {
    "set_weekly_template", "set_scheduled_override", "set_holiday_policy", "set_autonomy_policy",
    "set_bedtime_policy", "set_school_policy", "set_eye_care_policy", "set_dock_policy",
}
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
    (root / "stats").mkdir(exist_ok=True)
    (root / "stats" / "daily-timeline-current.jsonl").write_bytes(
        json_bytes({"version": 1, "day_index": DAY, "total_s": 960, "unattributed_s": 60,
                    "captured_at": NOW, "updated_at": NOW, "slots": [[32, 900]]}) + b"\n"
    )


def seed_active_eye_care_rest(root: Path) -> None:
    # The core loads state.json into its cache during initialization.
    (root / "state.json").write_bytes(json_bytes({
        "version": 1,
        "eye_care_day_index": DAY,
        "eye_care_accumulated_minutes": 40,
        "eye_care_last_used_minutes": 40,
        "eye_care_usage_known": True,
        "eye_care_resting": True,
        "eye_care_break_id": ACTIVE_EYE_BREAK_ID,
        "eye_care_rest_deadline": NOW + 300,
    }))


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

    def receipt(self, request_id: str, kind: str, *, error: bool = False) -> JsonObject:
        assert_redacted(self)
        ready = self.json(200)
        assert ready["status"] == "ready", ready
        result = ready["receipt"]
        assert result["request_id"] == request_id and result["type"] == kind, result
        assert result["status"] == ("error" if error else "ok"), result
        return result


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
    def __init__(self, port: int, root: Path, *, nonce_namespace: int = 0) -> None:
        self.port = port
        self.root = root
        self.now = NOW
        # The server tracks HTTP and action nonces globally across sessions.
        self.counter = nonce_namespace << 32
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
               envelope_timestamp: int | None = None, inner_rules_hash: str | None = None,
               omit_inner_rules_hash: bool = False, omit_outer_rules_hash: bool = False) -> Response:
        if seq is None:
            self.seq += 1
            seq = self.seq
        # Keep spaces and field order in the actual bytes signed and sent.
        request = {"version": 1, "request_id": request_id, "type": kind,
                   "created_at": self.now, "payload": arguments or {}}
        if inner_rules_hash is None and kind in RULE_EDITS and rules_hash:
            inner_rules_hash = rules_hash
        if inner_rules_hash is not None and not omit_inner_rules_hash:
            request["expected_rules_sha256"] = inner_rules_hash
        payload = json_bytes(request)
        meta = {"envelope_version": 1, "device_id": DEVICE, "request_id": request_id,
                "timestamp": self.now if envelope_timestamp is None else envelope_timestamp,
                "nonce": action_nonce or self.nonce(), "seq": seq,
                "expected_day_index": day, "expected_rules_sha256": rules_hash}
        signature = envelope_signature(self.key, meta, payload)
        if omit_outer_rules_hash:
            del meta["expected_rules_sha256"]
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
    return response.receipt(request_id, kind, error=error)


def streaming_page(root: Path) -> tuple[bytes, bytes]:
    html = b"<!doctype html><title>PlayWise LAN</title><pre>" + hashlib.shake_256(
        b"PlayWise host HTTP streaming"
    ).hexdigest(48 * 1024).encode("ascii") + b"</pre>"
    content = gzip.compress(html, mtime=0)
    assert len(content) > 20 * 1024
    (root / "web" / "index.html.gz").write_bytes(content)
    return content, hashlib.sha256(html).digest()


def test_health_and_page(client: Client) -> None:
    health = client.request("GET", HEALTH)
    assert_redacted(health)
    # The health field describes remote.json. READY reports the actual test socket.
    assert health.json(200) == {
        "ok": True, "protocol_version": 1, "lan_port": 8787,
        "backend_ready": True, "quiescing": False,
    }
    content, html_sha256 = streaming_page(client.root)
    page = client.root / "web" / "index.html.gz"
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
            assert hashlib.sha256(gzip.decompress(response.body)).digest() == html_sha256
    page.unlink()
    client.request("GET", "/").json(503, reason="web_unavailable")
    page.write_bytes(content)
    assert client.request("GET", "/").body == content

    # Exercise the shipping page over the same TCP path as the large stream fixture.
    builder = Path(__file__).resolve().parents[2] / "tools" / "build" / "build_lan_web.py"
    with tempfile.TemporaryDirectory(prefix="playwise-lan-page-") as directory:
        html = Path(directory) / "index.html"
        subprocess.run([sys.executable, str(builder), "--output", str(page), "--html-output", str(html)],
                       check=True, capture_output=True, timeout=TIMEOUT)
        original_sha256 = hashlib.sha256(html.read_bytes()).digest()
        content = page.read_bytes()
    expected_headers["content-length"] = str(len(content))
    for method, path in (("GET", "/"), ("GET", "/index.html"), ("HEAD", "/")):
        response = client.request(method, path)
        assert response.status == 200, (method, path, response.status)
        assert {name: response.headers.get(name) for name in expected_headers} == expected_headers
        if method == "HEAD":
            assert response.body == b""
        else:
            assert response.body == content
            assert hashlib.sha256(gzip.decompress(response.body)).digest() == original_sha256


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
    timeline = client.request("GET", f"{API}/usage-timeline", signed=True).json(200)
    assert timeline["ok"] is True and timeline["slot_minutes"] == 30, timeline
    assert any(row["day_index"] == DAY and row["total_s"] == 960 and row["slots"] == [[32, 900]]
               for row in timeline["days"]), timeline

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


def test_stage2_rules_and_conflicts(client: Client) -> None:
    rules_path = client.root / "rules.json"

    def replace_rules_with_same_mtime(raw: bytes) -> None:
        # The backend's parsed rules cache compares whole-second mtimes.
        previous = rules_path.stat()
        replace_bytes(rules_path, raw)
        os.utime(rules_path, ns=(previous.st_atime_ns, previous.st_mtime_ns))

    def limit(minutes: int) -> JsonObject:
        return {"mode": "limit", "minutes": minutes}

    def window(start: int, end: int) -> JsonObject:
        return {"enabled": True, "start_minute": start, "end_minute": end}

    edits = {
        "set_weekly_template": {"days": [*WEEK[:2], limit(105), *WEEK[3:6],
                                         {"mode": "unlimited", "minutes": 0}]},
        "set_scheduled_override": {"enabled": True, "start_day_index": DAY, "end_day_index": DAY,
                                   "rule": limit(75)},
        "set_holiday_policy": {"enabled": True, "holiday_rule": limit(180), "makeup_workday_rule": limit(45)},
        "set_autonomy_policy": {"daily_buffer_minutes": 15},
        "set_bedtime_policy": {
            **BEDTIME, "bedtime_days": BEDTIME_WEEK, "bedtime_calendar_enabled": True,
            "bedtime_holiday_mode": "custom", "bedtime_holiday_enabled": True,
            "bedtime_holiday_start_minute": 1320, "bedtime_holiday_end_minute": 450,
            "bedtime_makeup_mode": "custom", "bedtime_makeup_enabled": True,
            "bedtime_makeup_start_minute": 1200, "bedtime_makeup_end_minute": 390,
            "bedtime_scheduled_present": True, "bedtime_scheduled_start_day_index": DAY,
            "bedtime_scheduled_end_day_index": DAY, "bedtime_scheduled_mode": "custom",
            "bedtime_scheduled_enabled": True, "bedtime_scheduled_start_minute": 700,
            "bedtime_scheduled_end_minute": 420, "activation": "next_window",
        },
        "set_school_policy": {"school": {"enabled": True, "pause_on_holidays": True,
                                         "days": [[[480, 540], [600, 660]]] * 7,
                                         "date": {"mode": 2, "start": DAY, "end": DAY,
                                                  "windows": [[750, 780], [800, 840], [855, 900]]}}},
        "set_eye_care_policy": {"enabled": True, "play_minutes": 30, "rest_minutes": 8},
        "set_dock_policy": {"force_docked": False, "undocked_limit_enabled": True, "undocked_daily_minutes": 45},
    }
    assert set(edits) == RULE_EDITS
    rules = json.loads(rules_path.read_bytes())
    rules.update(bedtime_enabled=False, eye_care_enabled=False, force_docked=False)
    rules["school"]["enabled"] = False
    replace_bytes(rules_path, json_bytes(rules))
    original = rules_path.read_bytes()

    client.handshake()
    view = client.dashboard()
    for kind, code, reason in (
        ("set_bedtime_policy", 319, "bedtime_confirmation_required"),
        ("set_school_policy", 319, "bedtime_confirmation_required"),
        ("set_eye_care_policy", 323, "eye_care_confirmation_required"),
        ("set_dock_policy", 328, "dock_confirmation_required"),
    ):
        request_id = f"unconfirmed-{kind}"
        result = receipt(client.action(request_id, kind, edits[kind], rules_hash=view["rules_sha256"]),
                         request_id, kind, error=True)
        assert (result["error"]["code"], result["error"]["reason"]) == (code, reason), result
        assert rules_path.read_bytes() == original
    assert not (client.root / "overlay" / "ready.json").exists()
    confirmation = dict(
        bedtime_confirmed_environment=hashlib.sha256((client.root / "environment.json").read_bytes()).hexdigest(),
        bedtime_confirmation_version=1, bedtime_official_setting_confirmed_at=NOW,
        bedtime_overlay_risk_accepted=True,
    )
    rules.update(confirmation)
    replace_rules_with_same_mtime(json_bytes(rules))
    view = client.dashboard()

    def save(request_id: str, kind: str, args: JsonObject) -> JsonObject:
        nonlocal view
        old_hash = view["rules_sha256"]
        response = receipt(client.action(request_id, kind, args, rules_hash=old_hash), request_id, kind)
        assert client.result(request_id).json(200)["receipt"] == response
        view = client.dashboard()
        raw = rules_path.read_bytes()
        assert view["rules_sha256"] == hashlib.sha256(raw).hexdigest() != old_hash
        saved = json.loads(raw)
        assert {key: saved[key] for key in confirmation} == confirmation
        summary = view["rules_summary"]
        assert summary["today"] == view["state"]["forecast"][0]
        assert all(saved[key] == value for key, value in summary.items() if key != "today")
        return saved

    def allowance(source: str, minutes: int) -> None:
        state = view["state"]
        assert (state["rule_source"], state["remaining_minutes"]) == (source, minutes), state
        forecast = state["forecast"]
        assert [day["day_index"] for day in forecast] == list(range(state["day_index"], state["day_index"] + 7))
        assert (forecast[0]["rule_source"], forecast[0]["minutes"]) == (source, minutes), forecast

    kind = "set_weekly_template"
    assert save("weekly", kind, edits[kind])["week"] == edits[kind]["days"]
    allowance("weekly", 105)
    assert view["state"]["forecast"][4]["mode"] == 2  # Saturday.

    kind = "set_scheduled_override"
    saved = save("schedule", kind, edits[kind])
    assert saved["scheduled_override_enabled"] and saved["scheduled_override_minutes"] == 75
    assert saved["scheduled_override_start_day_index"] == saved["scheduled_override_end_day_index"] == DAY
    allowance("scheduled_override", 75)
    assert save("clear-schedule", kind, {"enabled": False})["scheduled_override_enabled"] is False
    allowance("weekly", 105)

    kind = "set_holiday_policy"
    saved = save("holiday", kind, edits[kind])
    assert (saved["holiday_enabled"], saved["holiday_mode"], saved["holiday_minutes"],
            saved["makeup_workday_mode"], saved["makeup_workday_minutes"]) == (True, "limit", 180, "limit", 45)
    allowance("weekly", 105)

    kind = "set_autonomy_policy"
    for minutes in (15, 0):
        saved = save(f"buffer-{minutes}", kind, {"daily_buffer_minutes": minutes})
        assert saved["daily_buffer_minutes"] == view["state"]["autonomy"]["daily_buffer_minutes"] == minutes

    kind = "set_bedtime_policy"
    bedtime = edits[kind]
    saved = save("bedtime-next", kind, bedtime)
    assert saved["bedtime_week"] == bedtime["bedtime_days"]
    assert all(saved[key] == value for key, value in bedtime.items() if key.startswith("bedtime_")
               and key != "bedtime_days")
    state = view["state"]["bedtime"]
    assert state["official_setting_confirmed"] is True and state["overlay_verified"] is False
    assert state["active"] is True and state["skipped"] is True, state
    assert (state["source"], state["start_minute"], state["end_minute"]) == ("scheduled_override", 700, 420)
    saved = save("bedtime-now", kind, {**bedtime, "bedtime_scheduled_start_minute": 705,
                                      "bedtime_days": [window(1275, 405)] * 7, "activation": "immediate"})
    state = view["state"]["bedtime"]
    assert saved["bedtime_week"] == [window(1275, 405)] * 7
    assert state["enabled"] and state["active"] and not state["skipped"]
    assert state["start_minute"] == saved["bedtime_scheduled_start_minute"] == 705
    assert view["state"]["restriction_reasons"]["bedtime"]
    saved = save("bedtime-later", kind, {**bedtime, "bedtime_scheduled_start_minute": 1215,
                                        "bedtime_days": saved["bedtime_week"], "activation": "immediate"})
    state = view["state"]["bedtime"]
    assert not state["active"] and not view["state"]["restriction_reasons"]["bedtime"]
    assert state["next_start_minute"] == saved["bedtime_scheduled_start_minute"] == 1215

    kind = "set_school_policy"
    assert save("school", kind, edits[kind])["school"] == edits[kind]["school"]
    school = view["state"]["school"]
    assert school["enabled"] and school["current"] is None
    assert (school["next"]["start"], school["next"]["end"]) == (750, 780), school
    kind = "set_eye_care_policy"
    save("eye-care", kind, edits[kind])
    eye = view["state"]["eye_care"]
    assert (eye["enabled"], eye["play_minutes"], eye["rest_minutes"]) == (True, 30, 8)
    kind = "set_dock_policy"
    save("dock", kind, edits[kind])
    dock = view["state"]["dock"]
    assert (dock["force_docked"], dock["undocked_limit_enabled"], dock["undocked_daily_minutes"]) == (False, True, 45)

    # Advance beyond the shared nonce retention window before the next batch.
    client.set_clock(601)
    client.handshake()
    old_hash = view["rules_sha256"]
    rules = json.loads(rules_path.read_bytes())
    rules["week"][2] = limit(115)
    external = json_bytes(rules)
    replace_rules_with_same_mtime(external)
    kind = "set_autonomy_policy"
    client.action("stale-edit", kind, edits[kind], rules_hash=old_hash).json(409, 606, "remote_rules_conflict")
    assert rules_path.read_bytes() == external
    client.result("stale-edit").json(404, reason="not_found")
    view = client.dashboard()
    assert view["rules_sha256"] != old_hash
    assert save("retry-edit", kind, edits[kind])["week"][2] == limit(115)
    allowance("weekly", 115)

    current = rules_path.read_bytes()
    h0 = view["rules_sha256"]
    nro_week = [limit(80 + i) for i in range(7)]
    nro_id = "00-nro-weekly"
    inbox = client.root / "inbox"
    nro_pending = inbox / "pending" / f"{nro_id}.json"
    replace_bytes(nro_pending, json_bytes({
        "version": 1, "request_id": nro_id, "type": "set_weekly_template", "created_at": client.now,
        "payload": {"days": nro_week},
    }))
    assert hashlib.sha256(current).hexdigest() == h0 and rules_path.read_bytes() == current
    lan_id = "zz-lan-autonomy"
    (client.root / ".test-defer-once").touch()
    client.action(lan_id, kind, {"daily_buffer_minutes": 5}, rules_hash=h0).json(202)
    assert rules_path.read_bytes() == current
    lan_pending = inbox / "pending" / f"{lan_id}.json"
    assert nro_pending.is_file() and lan_pending.is_file()

    # Pause the claimed LAN edit while the NRO edit runs, independent of directory order.
    lan_processing = inbox / "processing" / lan_pending.name
    lan_pending.replace(lan_processing)
    client.result(lan_id).json(202)
    assert client.result(nro_id).json(200)["receipt"]["status"] == "ok"
    lan_processing.replace(lan_pending)
    receipt(client.action("resume-lan-edit", "status"), "resume-lan-edit", "status")

    result = receipt(client.result(lan_id), lan_id, kind, error=True)
    assert (result["error"]["code"], result["error"]["reason"]) == (606, "remote_rules_conflict"), result
    assert client.result(lan_id).json(200)["receipt"] == result
    saved = json.loads(rules_path.read_bytes())
    assert saved["week"] == nro_week and saved["daily_buffer_minutes"] == 15
    view = client.dashboard()
    assert view["rules_sha256"] == hashlib.sha256(rules_path.read_bytes()).hexdigest() != h0
    assert view["rules_summary"]["week"] == nro_week
    allowance("weekly", 82)

    original = rules_path.read_bytes()
    digest = view["rules_sha256"]
    for kind, args in edits.items():
        for suffix, options in (
            ("outer", {"omit_outer_rules_hash": True}), ("inner", {"omit_inner_rules_hash": True}),
            ("empty", {"inner_rules_hash": ""}), ("mismatch", {"inner_rules_hash": h0}),
        ):
            client.action(f"{kind}-{suffix}", kind, args, rules_hash=digest, **options).json(400, 101, "bad_request")
    for index, (kind, args) in enumerate((
        ("set_weekly_template", {"days": [limit(0), *WEEK[1:]]}),
        ("set_weekly_template", {"days": [limit(1441), *WEEK[1:]]}),
        ("set_scheduled_override", {**edits["set_scheduled_override"], "end_day_index": DAY - 1}),
        ("set_scheduled_override", {**edits["set_scheduled_override"], "end_day_index": DAY + 366}),
        ("set_holiday_policy", {**edits["set_holiday_policy"], "makeup_workday_rule": limit(0)}),
        ("set_autonomy_policy", {"daily_buffer_minutes": 6}),
        ("set_bedtime_policy", {**bedtime, "bedtime_days": [window(420, 420)] + BEDTIME_WEEK[1:]}),
        ("set_bedtime_policy", {**bedtime, "bedtime_days": [window(1000, 900), window(800, 400)]
                                                          + BEDTIME_WEEK[2:]}),
        ("set_school_policy", {"school": {**edits["set_school_policy"]["school"],
                                         "days": [[[1, 2], [3, 4], [5, 6], [7, 8]]] * 7}}),
        ("set_school_policy", {"school": {**edits["set_school_policy"]["school"],
                                         "days": [[[1, 4], [3, 5]]] * 7}}),
        ("set_eye_care_policy", {"enabled": True, "play_minutes": 0, "rest_minutes": 8}),
        ("set_eye_care_policy", {"enabled": True, "play_minutes": 30, "rest_minutes": 61}),
        ("set_dock_policy", {**edits["set_dock_policy"], "undocked_daily_minutes": 1441}),
    )):
        client.action(f"invalid-rule-{index}", kind, args, rules_hash=digest).json(400, 101, "bad_request")
    assert rules_path.read_bytes() == original

    client.set_clock(1202)
    client.handshake()
    disable = client.root / "flags" / "disable.flag"
    disable.write_bytes(b"stage2-test\n")
    for kind, args in edits.items():
        request_id = f"disabled-{kind}"
        result = receipt(client.action(request_id, kind, args, rules_hash=digest), request_id, kind, error=True)
        assert (result["error"]["code"], result["error"]["reason"]) == (300, "disabled"), result
        assert rules_path.read_bytes() == original
    disable.unlink()
    forbidden = {
        "complete_setup": {}, "restore_install_snapshot": {}, "create_config_backup": {},
        "restore_config_backup": {"groups": 1, "stage_id": "stage2", "sha256": "a" * 64},
        "import_holiday_calendar": {"file_name": "calendar.json", "sha256": "a" * 64},
        "confirm_bedtime_requirements": {"official_setting_confirmed": True, "overlay_risk_accepted": True,
                                         "confirmation_version": 1, "environment_fingerprint": "a" * 64},
        "disable_bedtime": {}, "offline_code": {"code": "12345678"},
        "clear_activity_history": {}, "clear_redemption_history": {},
    }
    for kind, args in forbidden.items():
        client.action(kind, kind, args).json(403, 605, "remote_request_forbidden")
        client.result(kind).json(404, reason="not_found")
        assert not (client.root / "results" / f"{kind}.json").exists()

    # A status request runs the real scheduler at the new clock before reading the snapshot.
    client.set_clock(1860)
    receipt(client.action("school-window", "status"), "school-window", "status")
    school = client.dashboard()["state"]["school"]
    assert (school["current"]["start"], school["current"]["end"]) == (750, 780), school
    for month, day, source, minutes in ((10, 1, "statutory_holiday", 180), (10, 10, "makeup_workday", 45)):
        when = datetime(2026, month, day, 12, tzinfo=timezone.utc)
        day_index = (when.date() - date(2020, 1, 1)).days
        client.set_clock(int(when.timestamp()) - NOW)
        client.handshake()
        request_id = f"calendar-{day}"
        receipt(client.action(request_id, "status", day=day_index), request_id, "status")
        view = client.dashboard()
        state = view["state"]
        assert state["day_index"] == day_index
        assert state["calendar_covered"] and state["calendar_day_type"] == source
        allowance(source, minutes)


def test_concurrent_clients(client: Client) -> None:
    client_count = 4
    rounds = 2
    minutes = 5
    kind = "add_today_minutes"
    clients = [client, *(Client(client.port, client.root, nonce_namespace=index)
                         for index in range(1, client_count))]
    for peer in clients:
        peer.handshake()
    assert len({peer.session_id for peer in clients}) == client_count

    baseline = client.dashboard()
    initial_minutes = baseline["state"]["remaining_minutes"]
    assert initial_minutes == 60
    rules_path = client.root / "rules.json"
    assert baseline["rules_sha256"] == hashlib.sha256(rules_path.read_bytes()).hexdigest()
    total_adds = client_count * rounds
    final_minutes = initial_minutes + total_adds * minutes
    content, html_sha256 = streaming_page(client.root)
    sync_pages = client.root / ".test-sync-pages"
    sync_pages.touch()
    barrier = Barrier(client_count, timeout=TIMEOUT)

    def check_dashboard(view: JsonObject) -> None:
        assert isinstance(view["state"], dict) and isinstance(view["setup"], dict), view
        assert isinstance(view["environment"], dict) and isinstance(view["rules_summary"], dict), view
        assert isinstance(view["recent_events"], list) and isinstance(view["activity"], list), view
        remaining = view["state"]["remaining_minutes"]
        assert type(remaining) is int and initial_minutes <= remaining <= final_minutes, view
        assert view["rules_summary"]["today"]["minutes"] == remaining, view
        assert re.fullmatch("[0-9a-f]{64}", view["rules_sha256"]), view
        assert view["remote"] == baseline["remote"], view

    def check_page(peer: Client) -> None:
        response = peer.request("GET", "/")
        assert response.status == 200 and response.headers["content-encoding"] == "gzip", response.headers
        assert response.body == content, "Interleaved gzip bytes differ from the fixture"
        assert hashlib.sha256(gzip.decompress(response.body)).digest() == html_sha256

    def run_peer(index: int, peer: Client) -> list[int]:
        balances = []
        for round_index in range(rounds):
            barrier.wait()
            check_page(peer)
            barrier.wait()
            check_dashboard(peer.dashboard())
            barrier.wait()
            request_id = f"concurrent-{index}-{round_index}"
            posted = peer.action(request_id, kind, {"minutes": minutes})
            assert posted.json(200)["request_id"] == request_id
            result = receipt(posted, request_id, kind)
            barrier.wait()
            assert receipt(peer.result(request_id), request_id, kind) == result
            balances.append(result["state"]["remaining_minutes"])
            barrier.wait()
            if (index + round_index) % 2 == 0:
                check_page(peer)
            else:
                check_dashboard(peer.dashboard())
        return balances

    with ThreadPoolExecutor(max_workers=client_count) as executor:
        futures = [executor.submit(run_peer, index, peer) for index, peer in enumerate(clients)]
        try:
            balances = [balance for future in as_completed(futures) for balance in future.result()]
        finally:
            barrier.abort()
    assert not sync_pages.exists(), "Four page streams did not reach the server rendezvous"
    assert sorted(balances) == list(range(initial_minutes + minutes, final_minutes + 1, minutes)), balances

    final = client.dashboard()
    check_dashboard(final)
    assert final["state"]["remaining_minutes"] == final_minutes
    assert final["rules_sha256"] == hashlib.sha256(rules_path.read_bytes()).hexdigest()
    activity = final["activity"]
    initial_activity = baseline["activity"]
    assert activity[:len(initial_activity)] == initial_activity, activity
    additions = activity[len(initial_activity):]
    assert len(additions) == total_adds, additions
    assert all((event["action"], event["day_index"], event["minutes"], event["effective_minutes"])
               == ("today_add", DAY, minutes, minutes) for event in additions), additions


def test_active_eye_care_skip(client: Client) -> None:
    break_id = ACTIVE_EYE_BREAK_ID
    client.handshake()
    # The status action drives a scheduler tick, which applies the persisted rest to the PCTL stub.
    receipt(client.action("eye-rest-status", "status"), "eye-rest-status", "status")

    def check_resting(state: JsonObject) -> None:
        eye = state["eye_care"]
        assert eye["phase"] == "resting" and eye["break_id"] == break_id, eye
        assert eye["rest_remaining_seconds"] > 0, eye
        assert state["restriction_reasons"]["eye_care"] is True, state
        assert state["blocked_today"] == 1, state

    check_resting(client.dashboard()["state"])
    add = "add_today_minutes"
    skip = "skip_eye_care_break"
    denied = client.action("eye-rest-add", add, {"minutes": 5})
    error = receipt(denied, "eye-rest-add", add, error=True)["error"]
    assert (error["code"], error["reason"]) == (324, "eye_care_active"), error

    wrong_break = client.action("eye-rest-mismatch", skip, {"break_id": break_id + 1})
    error = receipt(wrong_break, "eye-rest-mismatch", skip, error=True)["error"]
    assert (error["code"], error["reason"]) == (322, "eye_care_break_not_active"), error
    check_resting(client.dashboard()["state"])

    skipped = client.action("eye-rest-skip", skip, {"break_id": break_id})
    receipt(skipped, "eye-rest-skip", skip)
    state = client.dashboard()["state"]
    assert state["restriction_reasons"]["eye_care"] is False, state
    assert state["eye_care"]["phase"] != "resting" and state["eye_care"]["break_id"] == 0, state
    assert state["blocked_today"] == 0 and state["remaining_minutes"] == 60, state

    added = client.action("eye-rest-add-after-skip", add, {"minutes": 5})
    assert receipt(added, "eye-rest-add-after-skip", add)["state"]["remaining_minutes"] == 65
    assert client.dashboard()["state"]["remaining_minutes"] == 65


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
        "confirm_bedtime_requirements": {"official_setting_confirmed": True, "overlay_risk_accepted": True,
                                         "confirmation_version": 1, "environment_fingerprint": "a" * 64},
        "disable_bedtime": {},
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


def test_pin_session_e2e(client: Client) -> None:
    salt = bytes.fromhex("00112233445566778899aabbccddeeff")
    salt_hex = salt.hex()
    pin_ok = "246810"
    pin_hash = hmac.digest(pin_ok.encode(), b"PTC-PIN1" + salt, "sha256").hex()
    new_pin_hash = hmac.digest(b"135791", b"PTC-PIN1" + salt, "sha256").hex()
    auth_bytes = json_bytes({
        "version": 1, "pin_hash": pin_hash, "pin_salt": salt_hex,
        "hash": "hmac-sha256", "updated_at": 1, "failed_attempts": 0, "cooldown_until": 0,
    })
    replace_bytes(client.root / "auth.json", auth_bytes)
    client.handshake()
    paired_sid, paired_key = client.session_id, client.key

    for bad in ({}, {"pin": "110"}, {"pin": "12ab"}, {"pin": pin_ok, "extra": 1}):
        client.request("POST", f"{API}/pin-session", json_bytes(bad)).json(400, 101, "bad_request")
    for attempt in range(3):
        resp = client.request("POST", f"{API}/pin-session", json_bytes({"pin": "9999"}))
        payload = resp.json(429 if attempt == 2 else 401, 604 if attempt == 2 else 601)
    assert int(resp.headers["retry-after"]) == payload["retry_after"] == 60
    assert (client.root / "auth.json").read_bytes() == auth_bytes

    client.set_clock(60)
    login = client.request("POST", f"{API}/pin-session", json_bytes({"pin": pin_ok}))
    data = login.json(200)
    assert data["ok"] is True and data["device_id"] == DEVICE
    for secret in SECRETS:
        assert secret.encode() not in login.wire, "PIN login response contains a fixture secret"
    for forbidden in ("remote_secret", "grant_secret", "pin_hash", "pin_salt", "lan_key"):
        assert f'"{forbidden}"'.encode() not in login.wire, f"PIN login response contains {forbidden}"
    assert pin_hash.encode() not in login.wire and salt_hex.encode() not in login.wire

    pin_client = Client(client.port, client.root, nonce_namespace=9)
    pin_client.now = client.now
    pin_client.session_id = data["session_id"]
    pin_client.key = bytes.fromhex(data["session_key"])
    before = pin_client.dashboard()
    assert before["state"]["remaining_minutes"] == 60
    added = pin_client.action("pin-e2e-add", "add_today_minutes", {"minutes": 15})
    assert receipt(added, "pin-e2e-add", "add_today_minutes")["state"]["remaining_minutes"] == 75

    replace_bytes(client.root / "auth.json", json_bytes({
        "version": 1, "pin_hash": new_pin_hash, "pin_salt": salt_hex,
        "hash": "hmac-sha256", "updated_at": 2, "failed_attempts": 0, "cooldown_until": 0,
    }))
    pin_client.request("GET", DASHBOARD, signed=True).json(401)
    client.session_id, client.key = paired_sid, paired_key
    client.request("GET", DASHBOARD, signed=True).json(200)


def test_daily_passcodes_e2e(client: Client) -> None:
    client.handshake()
    initial = client.request("GET", f"{API}/passcodes", signed=True)
    assert_redacted(initial)
    listed = initial.json(200)
    assert listed == {"ok": True, "today": DAY, "max_count": 8, "passcodes": []}, listed

    # Create two passcodes (one default daily, one enhanced weekly multi-use weekend)
    created_a = client.action("pc-add-a", "upsert_daily_passcode", {
        "id": 0, "label": "大宝", "code": "11223344", "minutes": 30,
        "enabled": True, "start_day_index": DAY, "end_day_index": 0,
    })
    assert receipt(created_a, "pc-add-a", "upsert_daily_passcode")["status"] == "ok"
    created_b = client.action("pc-add-b", "upsert_daily_passcode", {
        "id": 0, "label": "二宝", "code": "55667788", "minutes": 20,
        "enabled": True, "start_day_index": DAY, "end_day_index": DAY + 30,
        "period": "weekly", "interval_days": 1, "max_uses": 3, "day_filter": "weekend",
    })
    assert receipt(created_b, "pc-add-b", "upsert_daily_passcode")["status"] == "ok"

    listed_resp = client.request("GET", f"{API}/passcodes", signed=True)
    assert_redacted(listed_resp)
    listed = listed_resp.json(200)
    assert len(listed["passcodes"]) == 2
    p0, p1 = listed["passcodes"][0], listed["passcodes"][1]
    assert p0["label"] == "大宝" and p0["used_today"] is False
    assert p0["period"] == "daily" and p0["max_uses"] == 1 and p0["day_filter"] == "any" and p0["used_count"] == 0
    assert p1["label"] == "二宝" and p1["used_today"] is False
    assert p1["period"] == "weekly" and p1["max_uses"] == 3 and p1["day_filter"] == "weekend" and p1["used_count"] == 0
    id_a, id_b = p0["id"], p1["id"]

    # Reflect today's usage ledger accurately
    (client.root / "ledger").mkdir(exist_ok=True)
    (client.root / "ledger" / "used_passcodes.jsonl").write_bytes(
        json_bytes({"day_index": DAY, "passcode_id": id_a, "used_at": NOW, "effective_minutes": 30}) + b"\n" +
        json_bytes({"day_index": DAY, "passcode_id": id_b, "used_at": NOW, "effective_minutes": 20}) + b"\n"
    )
    listed = client.request("GET", f"{API}/passcodes", signed=True).json(200)
    by_id = {item["id"]: item for item in listed["passcodes"]}
    assert by_id[id_a]["used_today"] is True and by_id[id_a]["used_count"] == 1
    assert by_id[id_b]["used_today"] is False and by_id[id_b]["used_count"] == 1

    # Duplicate code rejected with 213
    dup = client.action("pc-dup", "upsert_daily_passcode", {
        "id": 0, "label": "重码", "code": "11223344", "minutes": 15,
        "enabled": True, "start_day_index": DAY, "end_day_index": 0,
    })
    assert receipt(dup, "pc-dup", "upsert_daily_passcode", error=True)["error"]["code"] == 213

    # Edit existing passcode
    edit = client.action("pc-edit-b", "upsert_daily_passcode", {
        "id": id_b, "label": "二宝改", "code": "55667799", "minutes": 25,
        "enabled": True, "start_day_index": DAY, "end_day_index": DAY + 15,
    })
    assert receipt(edit, "pc-edit-b", "upsert_daily_passcode")["status"] == "ok"

    # Conflict with 8-digit parent PIN returns 215
    salt = bytes.fromhex("00112233445566778899aabbccddeeff")
    pin_hash = hmac.digest(b"88776655", b"PTC-PIN1" + salt, "sha256").hex()
    replace_bytes(client.root / "auth.json", json_bytes({
        "version": 1, "pin_hash": pin_hash, "pin_salt": salt.hex(),
        "hash": "hmac-sha256", "updated_at": 1, "failed_attempts": 0, "cooldown_until": 0,
    }))
    pin_conflict = client.action("pc-pin", "upsert_daily_passcode", {
        "id": 0, "label": "PIN冲突", "code": "88776655", "minutes": 15,
        "enabled": True, "start_day_index": DAY, "end_day_index": 0,
    })
    assert receipt(pin_conflict, "pc-pin", "upsert_daily_passcode", error=True)["error"]["code"] == 215

    # Emergency disable allowed under disable.flag, re-enable/create/delete blocked with 300
    (client.root / "flags" / "disable.flag").write_bytes(b"e2e\n")
    em_dis = client.action("pc-em-dis", "set_daily_passcode_enabled", {"id": id_a, "enabled": False})
    assert receipt(em_dis, "pc-em-dis", "set_daily_passcode_enabled")["status"] == "ok"
    em_en = client.action("pc-em-en", "set_daily_passcode_enabled", {"id": id_a, "enabled": True})
    assert receipt(em_en, "pc-em-en", "set_daily_passcode_enabled", error=True)["error"]["code"] == 300
    em_add = client.action("pc-em-add", "upsert_daily_passcode", {
        "id": 0, "label": "禁用期", "code": "22334455", "minutes": 15,
        "enabled": True, "start_day_index": DAY, "end_day_index": 0,
    })
    assert receipt(em_add, "pc-em-add", "upsert_daily_passcode", error=True)["error"]["code"] == 300
    em_del = client.action("pc-em-del", "delete_daily_passcode", {"id": id_b})
    assert receipt(em_del, "pc-em-del", "delete_daily_passcode", error=True)["error"]["code"] == 300
    (client.root / "flags" / "disable.flag").unlink()

    # Delete and repeat delete (214)
    deleted = client.action("pc-del-b", "delete_daily_passcode", {"id": id_b})
    assert receipt(deleted, "pc-del-b", "delete_daily_passcode")["status"] == "ok"
    deleted_again = client.action("pc-del-b2", "delete_daily_passcode", {"id": id_b})
    assert receipt(deleted_again, "pc-del-b2", "delete_daily_passcode", error=True)["error"]["code"] == 214

    final_list = client.request("GET", f"{API}/passcodes", signed=True).json(200)
    assert len(final_list["passcodes"]) == 1 and final_list["passcodes"][0]["id"] == id_a
    assert final_list["passcodes"][0]["enabled"] is False


def test_extended_lan_e2e(client: Client) -> None:
    client.handshake()
    # Read-only endpoints auth & query boundaries
    client.request("GET", f"{API}/redemptions").json(401, 600, "remote_auth_required")
    client.request("GET", f"{API}/activity").json(401, 600, "remote_auth_required")
    client.request("GET", f"{API}/calendars").json(401, 600, "remote_auth_required")
    client.request("GET", f"{API}/redemptions?limit=0", signed=True).json(400, 101, "bad_request")
    client.request("GET", f"{API}/activity?offset=501", signed=True).json(400, 101, "bad_request")
    client.request("GET", f"{API}/calendars?year=2019", signed=True).json(400, 101, "bad_request")

    red = client.request("GET", f"{API}/redemptions", signed=True)
    assert_redacted(red)
    red_data = red.json(200)
    assert red_data["max_daily_nonces"] == 512 and red_data["issued_today_count"] == 0

    act0_resp = client.request("GET", f"{API}/activity?limit=2&offset=0", signed=True)
    assert_redacted(act0_resp)
    act0 = act0_resp.json(200)
    assert act0["total_count"] == 4 and len(act0["activity"]) == 2 and act0["has_more"] is True
    act1_resp = client.request("GET", f"{API}/activity?limit=2&offset=2", signed=True)
    assert_redacted(act1_resp)
    act1 = act1_resp.json(200)
    assert len(act1["activity"]) == 2 and act1["has_more"] is False

    # issue_offline_code single + batch + idempotent replay + redaction
    r1_resp = client.action("e2e-issue-1", "issue_offline_code",
                            {"day_index": DAY, "minutes": 30, "count": 1})
    assert_redacted(r1_resp)
    r1 = receipt(r1_resp, "e2e-issue-1", "issue_offline_code")
    assert len(r1["issued"]["codes"]) == 1 and r1["issued"]["issued_count"] == 1
    code1 = r1["issued"]["codes"][0]
    assert len(code1) == 8 and code1.isdigit()

    replay_resp = client.action("e2e-issue-1", "issue_offline_code",
                                {"day_index": DAY, "minutes": 30, "count": 1})
    assert receipt(replay_resp, "e2e-issue-1", "issue_offline_code") == r1

    r2_resp = client.action("e2e-issue-2", "issue_offline_code",
                            {"day_index": DAY + 1, "minutes": 15, "count": 2})
    assert_redacted(r2_resp)
    r2 = receipt(r2_resp, "e2e-issue-2", "issue_offline_code")
    assert len(r2["issued"]["codes"]) == 2 and len(set(r2["issued"]["codes"])) == 2
    all_codes = [code1, *r2["issued"]["codes"]]

    assert client.request("GET", f"{API}/redemptions", signed=True).json(200)["issued_today_count"] == 1
    act_after = client.request("GET", f"{API}/activity?limit=10&offset=0", signed=True)
    assert_redacted(act_after)
    act_rows = act_after.json(200)["activity"]
    assert sum(1 for row in act_rows if row["action"] == "grant_lan_issue") == 2
    for secret_code in all_codes:
        assert secret_code.encode() not in act_after.wire

    # disable.flag blocks issuing new codes (300)
    disable = client.root / "flags" / "disable.flag"
    disable.write_bytes(b"e2e\n")
    dis_res = receipt(client.action("e2e-issue-dis", "issue_offline_code",
                                    {"day_index": DAY, "minutes": 15, "count": 1}),
                      "e2e-issue-dis", "issue_offline_code", error=True)
    assert dis_res["error"]["code"] == 300
    disable.unlink()

    # Import a region calendar via local inbox queue, then test LAN listing & activation
    cal_dir = client.root / "calendar-import"
    cal_dir.mkdir(exist_ok=True)
    cal_bytes = json_bytes({
        "format_version": 1, "region_id": "JP", "region_name": "Japan E2E", "year": 2026,
        "holidays": [{"name": "TestDay", "from": "2026-10-20", "to": "2026-10-20"}],
        "workdays": [],
    })
    (cal_dir / "JP-2026.json").write_bytes(cal_bytes)
    cal_sha = hashlib.sha256(cal_bytes).hexdigest()
    inbox = client.root / "inbox" / "pending"
    inbox.mkdir(parents=True, exist_ok=True)
    replace_bytes(inbox / "00-import-jp.json", json_bytes({
        "version": 1, "request_id": "00-import-jp", "type": "import_holiday_calendar",
        "created_at": client.now, "payload": {"file_name": "JP-2026.json", "sha256": cal_sha},
    }))
    receipt(client.action("trigger-cal-import", "status"), "trigger-cal-import", "status")
    import_receipt = json.loads((client.root / "results" / "00-import-jp.json").read_bytes())
    assert import_receipt["status"] == "ok", import_receipt

    cals = client.request("GET", f"{API}/calendars", signed=True).json(200)
    assert cals["active_option_id"] == "builtin-cn"
    assert {opt["option_id"] for opt in cals["options"]} >= {"builtin-cn", "JP"}
    cat_sha = cals["catalog_sha256"]
    assert len(cat_sha) == 64

    stale = receipt(client.action("cal-stale", "activate_holiday_calendar",
                                  {"option_id": "JP", "catalog_sha256": "0" * 64}),
                    "cal-stale", "activate_holiday_calendar", error=True)
    assert stale["error"]["code"] == 506
    receipt(client.action("cal-jp", "activate_holiday_calendar",
                          {"option_id": "JP", "catalog_sha256": cat_sha}),
            "cal-jp", "activate_holiday_calendar")
    assert client.request("GET", f"{API}/calendars?year=2026", signed=True).json(200)["active_option_id"] == "JP"
    receipt(client.action("cal-cn", "activate_holiday_calendar",
                          {"option_id": "builtin-cn", "catalog_sha256": cat_sha}),
            "cal-cn", "activate_holiday_calendar")
    assert client.request("GET", f"{API}/calendars", signed=True).json(200)["active_option_id"] == "builtin-cn"


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the PlayWise LAN v1 TCP/HTTP black-box suite")
    parser.add_argument("host_server", type=Path)
    parser.add_argument("--suite", choices=("all", "time"), default="all",
                        help="run all LAN tests (default) or only the virtual-time transitions")
    args = parser.parse_args()
    executable = args.host_server.resolve(strict=True)
    if not __debug__:
        raise RuntimeError("The LAN regression suite requires Python assertions")
    # Keep the sibling import local to the CLI. The LAN preview loads the
    # fixture with runpy.run_path without adding this directory to sys.path.
    from time_suite import seed_time_rules, test_overnight_bedtime, test_today_rollover

    time_tests = (test_today_rollover, test_overnight_bedtime)
    tests = time_tests
    if args.suite == "all":
        tests = (test_health_and_page, test_handshake, test_dashboard_and_actions,
                 test_stage2_rules_and_conflicts, test_concurrent_clients, test_active_eye_care_skip,
                 test_deferred_result, test_security_and_operations, test_tcp_boundaries,
                 test_pin_session_e2e, test_daily_passcodes_e2e, test_extended_lan_e2e, *time_tests)
    for test in tests:
        with tempfile.TemporaryDirectory(prefix="playwise-lan-") as directory:
            root = Path(directory)
            seed(root)
            if test is test_active_eye_care_skip:
                seed_active_eye_care_rest(root)
            if test in time_tests:
                seed_time_rules(root, bedtime=test is test_overnight_bedtime)
            with running_server(executable, root) as port:
                test(Client(port, root))
        print(f"{test.__name__}: passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
