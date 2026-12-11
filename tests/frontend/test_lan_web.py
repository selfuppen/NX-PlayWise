#!/usr/bin/env python3
from __future__ import annotations

from collections.abc import Iterator
from contextlib import contextmanager
import gzip
import hashlib
import hmac
from http.client import HTTPConnection
import json
from pathlib import Path
from queue import Queue
import re
import shutil
import subprocess
import sys
import tempfile
from threading import Thread
import time
from typing import Any
from urllib.parse import parse_qs, urlsplit


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "tools" / "build" / "build_lan_web.py"
PREVIEW = BUILD.with_name("lan_preview.py")
SOURCE = ROOT / "tools" / "ptc_frontend" / "lan"
API = "/api/v1"
DASH = API + "/dashboard"
ACTIONS = API + "/actions"
SECURITY_HEADERS = {
    "Cache-Control": "no-store", "X-Content-Type-Options": "nosniff",
    "X-Frame-Options": "DENY", "Referrer-Policy": "no-referrer", "Connection": "close",
}
META_FIELDS = ("device_id", "request_id", "timestamp", "nonce", "seq",
               "expected_day_index", "expected_rules_sha256")
Json = dict[str, Any]


def sha(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def sign(key: bytes, *parts: object, delimiter: str = "\n") -> str:
    return hmac.new(key, delimiter.join(map(str, parts)).encode(), hashlib.sha256).hexdigest()


def encode(value: Json) -> bytes:
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False).encode()


def command(args: list[str], cwd: Path) -> str:
    result = subprocess.run(args, cwd=cwd, capture_output=True, text=True, encoding="utf-8", timeout=15)
    assert result.returncode == 0, (result.stdout, result.stderr)
    return result.stdout


def test_bundle() -> tuple[bytes, bytes]:
    with tempfile.TemporaryDirectory(prefix="playwise-lan-bundle-") as temp:
        cwd = Path(temp)
        compressed, html = cwd / "page.gz", cwd / "page.html"
        args = [sys.executable, str(BUILD), "--output", str(compressed), "--html-output", str(html)]
        command(args, cwd)
        first_gzip, first_page = compressed.read_bytes(), html.read_bytes()
        command(args, cwd)
        assert compressed.read_bytes() == first_gzip
        assert html.read_bytes() == first_page
        assert gzip.decompress(first_gzip) == first_page
        assert first_gzip[:3] == b"\x1f\x8b\x08" and first_gzip[4:8] == b"\0" * 4
        assert len(first_gzip) <= 51200
        command(args + ["--check"], cwd)
        html.write_bytes(b"stale")
        stale = subprocess.run(args + ["--check"], cwd=cwd, capture_output=True, timeout=15)
        assert stale.returncode == 1 and html.read_bytes() == b"stale"
    assert first_page.count(b"<style>") == first_page.count(b"<script>") == 1
    assert not re.search(rb"https?://|\b(?:src|href|on\w+)\s*=\s*[\"']|type=\"module\"|crypto\.subtle|\beval\s*\(|new Function", first_page, re.I)
    return first_page, first_gzip


def test_translations() -> None:
    source = (SOURCE / "i18n.js").read_text(encoding="utf-8")
    languages = json.loads(re.search(r"const LAN_LANGUAGES = (\[.*\]);", source)[1])
    rows, _ = json.JSONDecoder().raw_decode(source.split("const LAN_MESSAGES = ", 1)[1])
    assert languages == ["zh-Hans", "zh-Hant", "en"]
    assert all(len(row) == len(languages) and all(value.strip() for value in row) for row in rows.values())
    dictionaries = [dict(zip(rows, values)) for values in zip(*rows.values())]
    assert all(dictionary.keys() == dictionaries[0].keys() for dictionary in dictionaries)
    for row in rows.values():
        assert all(set(re.findall(r"\{\w+\}", item)) == set(re.findall(r"\{\w+\}", row[0])) for item in row)
    for code in [103, 300, 301, 317, 318, 322, 324, 326, 329, 331, 332, 333, *range(600, 608)]:
        assert f"error{code}" in rows
    html = (SOURCE / "index.html").read_text(encoding="utf-8")
    assert set(re.findall(r'data-(?:i18n|label)="([^"]+)"', html)) <= rows.keys()


def test_crypto() -> None:
    node = shutil.which("node")
    if node is None:
        print("SKIP: Node.js is unavailable for LAN crypto vectors")
        return
    secret = "0123456789ABCDEF" * 3
    device = "vector-switch"
    challenge_id, challenge, client_nonce, session_id = "aB" * 16, "cD" * 16, "eF" * 8, "47" * 16
    meta = {"device_id": device, "request_id": "vector_1", "timestamp": 1796780000, "nonce": "Ab" * 8,
            "seq": 42, "expected_day_index": 2380, "expected_rules_sha256": "8E" * 32}
    payload = {"version": 1, "request_id": meta["request_id"], "type": "status", "created_at": meta["timestamp"],
               "payload": {"note": '遊玩 😎 "quoted" \\ newline\n', "empty": {}}}
    vector = {"secret": secret, "device": device, "id": challenge_id, "challenge": challenge,
              "nonce": client_nonce, "session": session_id, "meta": meta, "payload": payload}
    js = """
const fs = require('node:fs');
const vm = require('node:vm');
const moduleStub = {exports: {}};
vm.runInNewContext(fs.readFileSync(process.argv[1], 'utf8'), {module: moduleStub});
const c = moduleStub.exports;
const v = JSON.parse(fs.readFileSync(0, 'utf8'));
const lan = c.deriveLanKey(v.secret, v.device);
const key = c.deriveSessionKey(lan, v.session, v.challenge, v.nonce);
const body = c.buildSignedActionBody(key, v.meta, v.payload);
const raw = c.utf8(JSON.stringify(v.payload));
console.log(JSON.stringify({
  self: c.selfTestCrypto(), lan: c.toHex(lan), key: c.toHex(key), body,
  proof: c.computeSessionProof(lan, v.device, v.id, v.challenge, v.nonce),
  envelope: c.computeEnvelopeSignature(key, v.meta, raw),
  http: c.computeHttpSignature(key, 'POST', '/api/v1/actions', v.meta.timestamp, v.meta.nonce, c.utf8(body)),
  sha: c.toHex(c.sha256(raw)), utf8: c.toHex(raw),
  random: c.randomHex(8, {getRandomValues: bytes => bytes.fill(0xA5)}),
  fallback: [c.randomHex(8, null), c.randomHex(8, null), c.randomStatus.fallback]
}));
"""
    raw_payload = encode(payload)
    lan = bytes.fromhex(sign(secret.encode(), "playwise:remote:lan:v1:" + device))
    key = bytes.fromhex(sign(lan, "skey", session_id, challenge, client_nonce, delimiter=":"))
    signature = sign(key, "env:v1", *(meta[name] for name in META_FIELDS), sha(raw_payload))
    expected_body = encode({"envelope_version": 1, **meta, "signature": signature, "payload": payload})
    result = subprocess.run([node, "-e", js, str(SOURCE / "crypto.js")], input=encode(vector),
                            capture_output=True, check=True, timeout=15)
    actual = json.loads(result.stdout)
    fallback = actual.pop("fallback")
    assert fallback[2] is True and fallback[0] != fallback[1]
    assert all(re.fullmatch("[a-f0-9]{16}", value) for value in fallback[:2])
    assert actual == {
        "self": True, "lan": lan.hex(), "key": key.hex(), "body": expected_body.decode(),
        "proof": sign(lan, "session", device, challenge_id, challenge, client_nonce, delimiter=":"),
        "envelope": signature, "http": sign(key, "POST", ACTIONS, meta["timestamp"], meta["nonce"], sha(expected_body)),
        "sha": sha(raw_payload), "utf8": raw_payload.hex(), "random": "a5" * 8,
    }


@contextmanager
def running_preview(scenario: str) -> Iterator[tuple[int, str, str]]:
    args = [sys.executable, "-u", str(PREVIEW), "--port", "0", "--scenario", scenario, "--no-browser"]
    with subprocess.Popen(args, stdout=subprocess.PIPE, encoding="utf-8", text=True) as process:
        output: Queue[str] = Queue()

        def read_startup() -> None:
            output.put(process.stdout.readline())
            output.put(process.stdout.readline())

        reader = Thread(target=read_startup, daemon=True)
        reader.start()
        try:
            assert "本地预览模式" in output.get(timeout=10)
            url = urlsplit(output.get(timeout=5).strip())
            fragment = parse_qs(url.fragment)
            assert url.hostname == "127.0.0.1" and url.port > 0
            yield url.port, fragment["device_id"][0], fragment["remote_secret"][0]
        finally:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            reader.join(timeout=5)


class Client:
    def __init__(self, port: int, device: str, secret: str) -> None:
        self.port, self.device, self.secret = port, device, secret
        self.count = self.seq = 0

    def nonce(self) -> str:
        self.count += 1
        return f"{self.count:016x}"

    def send(self, method: str, path: str, status: int | tuple[int, ...], *, body: bytes = b"",
             signed: bool = False, headers: dict[str, str] | None = None) -> tuple[dict[str, str], bytes]:
        headers = dict(headers or {})
        if signed:
            nonce = self.nonce()
            headers.update({
                "X-PlayWise-Session": self.session_id, "X-PlayWise-Timestamp": str(self.now), "X-PlayWise-Nonce": nonce,
                "X-PlayWise-Signature": sign(self.key, method, path, self.now, nonce, sha(body)),
            })
        connection = HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            connection.request(method, path, body=body, headers=headers)
            response = connection.getresponse()
            data = response.read()
            expected = status if isinstance(status, tuple) else (status,)
            assert response.status in expected, (response.status, status, data[:300])
            for key, value in SECURITY_HEADERS.items():
                assert response.getheader(key) == value
            return dict(response.getheaders()), data
        finally:
            connection.close()

    def get(self, path: str, status: int = 200) -> Json:
        return json.loads(self.send("GET", path, status, signed=True)[1])

    def handshake(self) -> None:
        challenge = json.loads(self.send("GET", API + "/challenge", 200)[1])
        nonce = self.nonce()
        lan_key = bytes.fromhex(sign(self.secret.encode(), "playwise:remote:lan:v1:" + self.device))
        proof = sign(lan_key, "session", self.device, challenge["challenge_id"], challenge["challenge"], nonce, delimiter=":")
        request = encode({"device_id": self.device, "challenge_id": challenge["challenge_id"],
                          "client_nonce": nonce, "proof": proof})
        session = json.loads(self.send("POST", API + "/session", 200, body=request)[1])
        self.session_id, self.now = session["session_id"], session["server_time"]
        self.key = bytes.fromhex(sign(lan_key, "skey", self.session_id, challenge["challenge"], nonce, delimiter=":"))
        assert json.loads(self.send("POST", API + "/session", 401, body=request)[1])["error_code"] == 602

    def action(self, view: Json, request_id: str, kind: str, args: Json, status: int = 202,
               *, seq: int | None = None, action_nonce: str | None = None) -> Json:
        self.seq += 1
        payload = {"version": 1, "request_id": request_id, "type": kind, "created_at": self.now, "payload": args}
        raw = json.dumps(payload, ensure_ascii=False).encode()
        meta = {"device_id": self.device, "request_id": request_id, "timestamp": self.now,
                "nonce": action_nonce or self.nonce(), "seq": self.seq if seq is None else seq,
                "expected_day_index": view["state"]["day_index"], "expected_rules_sha256": view["rules_sha256"]}
        signature = sign(self.key, "env:v1", *(meta[name] for name in META_FIELDS), sha(raw))
        envelope = encode({"envelope_version": 1, **meta, "signature": signature})
        body = envelope[:-1] + b',"payload":' + raw + b"}"
        return json.loads(self.send("POST", ACTIONS, status, body=body, signed=True)[1])

    def receipt(self, request_id: str, kind: str) -> Json:
        path = API + "/results/" + request_id
        for _ in range(10):
            data = json.loads(self.send("GET", path, (200, 202), signed=True)[1])
            if data["status"] == "pending":
                time.sleep(.22)
                continue
            receipt = data["receipt"]
            assert data["status"] == "ready" and receipt["request_id"] == request_id and receipt["type"] == kind
            return receipt
        raise AssertionError("preview did not publish its receipt")


def test_preview(html: bytes, compressed: bytes) -> None:
    header = (ROOT / "net_companion" / "lan_api.h").read_text(encoding="utf-8")
    csp = re.search(r'^#define PTC_NET_CSP "([^"]+)"$', header, re.M)[1]
    with running_preview("bedtime") as details:
        client = Client(*details)
        for method, path in (("GET", "/"), ("GET", "/index.html"), ("HEAD", "/")):
            headers, data = client.send(method, path, 200)
            assert headers["Content-Encoding"] == "gzip" and headers["Content-Security-Policy"] == csp
            assert headers["Content-Length"] == str(len(compressed))
            assert data == (b"" if method == "HEAD" else compressed)
            if method == "GET":
                assert gzip.decompress(data) == html
        health = json.loads(client.send("GET", API + "/health", 200)[1])
        assert health["protocol_version"] == 1 and health["lan_port"] == details[0]
        assert json.loads(client.send("GET", DASH, 401)[1])["error_code"] == 600
        client.handshake()
        initial = client.get(DASH)
        assert initial["state"]["restriction_reasons"]["bedtime"]
        client.action(initial, "rejected-add", "add_today_minutes", {"minutes": 15})
        assert client.receipt("rejected-add", "add_today_minutes")["error"]["code"] == 317
        window = {"window_instance_id": initial["state"]["bedtime"]["window_instance_id"]}
        client.action(initial, "skip", "skip_bedtime", window)
        assert client.receipt("skip", "skip_bedtime")["status"] == "ok"
        view = client.get(DASH)
        assert view["state"]["bedtime"]["skipped"] and not view["state"]["restriction_reasons"]["bedtime"]
        assert client.action(view, "skip", "skip_bedtime", window, 200)["receipt"]["status"] == "ok"
        assert client.action(view, "add", "add_today_minutes", {"minutes": 15})["status"] == "pending"
        assert client.receipt("add", "add_today_minutes")["status"] == "ok"
        view = client.get(DASH)
        assert view["state"]["remaining_minutes"] == initial["state"]["remaining_minutes"] + 15
        assert view["activity"][-1]["minutes"] == 15
        assert client.action(initial, "add-stale", "add_today_minutes", {"minutes": 15}, 409)["error_code"] == 606
        assert client.action(view, "unsafe", "restore_install_snapshot", {}, 403)["error_code"] == 605
        assert client.action(view, "bad-limit", "set_today_limit", {"minutes": 0}, 400)["error_code"] == 101
        assert client.action(view, "reset-seq", "restore_today_policy", {}, 409, seq=1)["error_code"] == 603
        assert client.action(view, "double-nonce", "restore_today_policy", {}, 409,
                             action_nonce=f"{client.count + 1:016x}")["error_code"] == 603
        client.action(view, "clear", "clear_bedtime_skip", window)
        assert client.receipt("clear", "clear_bedtime_skip")["status"] == "ok"
        view = client.get(DASH)
        assert view["state"]["restriction_reasons"]["bedtime"]
        client.action(view, "unlimited", "disable_today_limit", {})
        assert client.receipt("unlimited", "disable_today_limit")["status"] == "ok"
        view = client.get(DASH)
        assert view["state"]["unrestricted_today"] and view["state"]["restriction_reasons"]["bedtime"]
        client.action(view, "restore", "restore_today_policy", {})
        assert client.receipt("restore", "restore_today_policy")["status"] == "ok"
        assert client.get(DASH)["state"]["remaining_minutes"] == initial["state"]["remaining_minutes"]
        for attempt in range(5):
            challenge = json.loads(client.send("GET", API + "/challenge", 200)[1])
            bad = encode({"device_id": client.device, "challenge_id": challenge["challenge_id"],
                          "client_nonce": client.nonce(), "proof": "0" * 64})
            headers, body = client.send("POST", API + "/session", 429 if attempt == 4 else 401, body=bad)
            assert json.loads(body)["error_code"] == (604 if attempt == 4 else 601)
        assert int(headers["Retry-After"]) == json.loads(body)["retry_after"] == 60
        assert json.loads(client.send("GET", API + "/challenge", 429)[1])["error_code"] == 604

    for scenario, kind, field, value in (
        ("school", "skip_school", "window_instance_id", lambda state: state["school"]["current"]["id"]),
        ("eye_care", "skip_eye_care_break", "break_id", lambda state: state["eye_care"]["break_id"]),
        ("dock", "waive_dock_policy_today", "expected_day_index", lambda state: state["day_index"]),
    ):
        with running_preview(scenario) as details:
            client = Client(*details)
            client.handshake()
            view = client.get(DASH)
            assert view["state"]["restriction_reasons"][scenario]
            client.action(view, "scenario", kind, {field: value(view["state"])})
            assert client.receipt("scenario", kind)["status"] == "ok"
            assert not client.get(DASH)["state"]["restriction_reasons"][scenario]


def main() -> int:
    html, compressed = test_bundle()
    test_translations()
    test_crypto()
    test_preview(html, compressed)
    print(f"PASS: LAN bundle ({len(compressed)} bytes), translations, crypto vectors and HTTP preview")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
