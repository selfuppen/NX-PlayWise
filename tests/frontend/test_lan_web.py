#!/usr/bin/env python3
from __future__ import annotations

import argparse
from collections.abc import Callable, Iterator, Sequence
from contextlib import contextmanager
from datetime import date
import gzip
import hashlib
import hmac
from http.client import HTTPConnection
import json
import os
from pathlib import Path
from queue import Queue
import re
import shutil
import subprocess
import sys
import tempfile
from threading import Thread
import time
from types import SimpleNamespace
from typing import Any
from urllib.parse import parse_qs, urlsplit
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.build import lan_preview
from tools.build.lan_preview import Preview, PreviewServer, calendar_day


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
RULE_ACTIVITY = {
    "set_weekly_template": "weekly_update", "set_scheduled_override": "scheduled_update",
    "set_holiday_policy": "holiday_update", "set_autonomy_policy": "autonomy_update",
    "set_bedtime_policy": "bedtime_update", "set_school_policy": "school_update",
    "set_eye_care_policy": "eye_care_update", "set_dock_policy": "dock_update",
}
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
        assert len(first_gzip) <= 512 * 1024
        command(args + ["--check"], cwd)
        html.write_bytes(b"stale")
        stale = subprocess.run(args + ["--check"], cwd=cwd, capture_output=True, timeout=15)
        assert stale.returncode == 1 and html.read_bytes() == b"stale"
    assert first_page.count(b"<style>") == first_page.count(b"<script>") == 1
    forbidden = re.compile(
        rb"https?://|\b(?:innerHTML|outerHTML|insertAdjacentHTML)\b|\bdocument\s*\.\s*write\b|"
        rb"\bcrypto\s*\.\s*subtle\b|\beval\s*\(|\bnew\s+Function\b", re.I
    )
    for name, content in [(path.name, path.read_bytes()) for path in SOURCE.glob("*.js")] + [("bundle", first_page)]:
        assert not forbidden.search(content), name
    assert not re.search(rb"\b(?:src|href|style|on\w+)\s*=\s*[\"']|type=\"module\"", first_page, re.I)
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
    for code in [103, 205, 207, *range(209, 218), 300, 301, 317, 318, 319, 321, 322, 323, 324, 326, 327, 328, 329, 330,
                 331, 332, 333, 500, 502, 503, 505, 506, *range(600, 608)]:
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
    print("PASS: LAN crypto vectors")


@contextmanager
def running_preview(scenario: str) -> Iterator[tuple[int, str, str]]:
    args = [sys.executable, "-u", str(PREVIEW), "--port", "0", "--scenario", scenario, "--no-browser"]
    env = {**os.environ, "PYTHONIOENCODING": "utf-8"}
    with subprocess.Popen(args, stdout=subprocess.PIPE, encoding="utf-8", env=env) as process:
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
                process.wait(timeout=5)
            reader.join(timeout=5)


class Client:
    def __init__(self, port: int, device: str, secret: str, *, wait: Callable[[float], None] = time.sleep) -> None:
        self.port, self.device, self.secret = port, device, secret
        self.wait = wait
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
               *, seq: int | None = None, action_nonce: str | None = None,
               inner_hash: Any = None, omit_inner: bool = False, omit_outer: bool = False) -> Json:
        self.seq += 1
        payload = {"version": 1, "request_id": request_id, "type": kind, "created_at": self.now, "payload": args}
        digest = view.get("rules_sha256", "")
        if inner_hash is None and kind in RULE_ACTIVITY:
            inner_hash = digest
        if inner_hash is not None and not omit_inner:
            payload["expected_rules_sha256"] = inner_hash
        raw = json.dumps(payload, ensure_ascii=False).encode()
        meta = {"device_id": self.device, "request_id": request_id, "timestamp": self.now,
                "nonce": action_nonce or self.nonce(), "seq": self.seq if seq is None else seq,
                "expected_day_index": view["state"]["day_index"], "expected_rules_sha256": digest}
        signature = sign(self.key, "env:v1", *(meta[name] for name in META_FIELDS), sha(raw))
        if omit_outer:
            del meta["expected_rules_sha256"]
        envelope = encode({"envelope_version": 1, **meta, "signature": signature})
        body = envelope[:-1] + b',"payload":' + raw + b"}"
        return json.loads(self.send("POST", ACTIONS, status, body=body, signed=True)[1])

    def receipt(self, request_id: str, kind: str) -> Json:
        path = API + "/results/" + request_id
        for _ in range(10):
            data = json.loads(self.send("GET", path, (200, 202), signed=True)[1])
            if data["status"] == "pending":
                self.wait(.22)
                continue
            receipt = data["receipt"]
            assert data["status"] == "ready" and receipt["request_id"] == request_id and receipt["type"] == kind
            return receipt
        raise AssertionError("preview did not publish its receipt")


@contextmanager
def running_rules_preview(scenario: str) -> Iterator[Client]:
    day = (date(2026, 10, 4) - date(2020, 1, 1)).days
    elapsed = 1.0

    def advance(seconds: float) -> None:
        nonlocal elapsed
        elapsed += seconds

    clock = SimpleNamespace(monotonic=lambda: elapsed, time=lambda: lan_preview.EPOCH + day * 86400)
    with patch.object(lan_preview, "time", clock):
        preview = Preview(scenario, b"")
        with PreviewServer(("127.0.0.1", 0), preview) as server:
            worker = Thread(target=server.serve_forever, kwargs={"poll_interval": .01})
            worker.start()
            try:
                client = Client(server.server_port, "preview-switch", preview.secret, wait=advance)
                client.handshake()
                yield client
            finally:
                server.shutdown()
                worker.join(timeout=5)


def test_rules_preview() -> None:
    node = shutil.which("node")
    if not node:
        print("SKIP: Node.js is unavailable for LAN rules editor vectors")
        return
    js = """
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const moduleStub = {exports: {}};
vm.runInNewContext(fs.readFileSync(process.argv[1], 'utf8'), {module: moduleStub});
const rules = moduleStub.exports;
const {
  dayIndexToDateStr, dateStrToDayIndex, weekdayFromDayIndex, minutesToHHMM, hhmmToMinutes,
  draftFromSnapshot, validateRuleDraft, buildRuleAction, resolveQuotaForDay, previewRuleImpact,
  resolveBedtimeForStartDay, resolveSchoolForDay
} = rules;
const snapshot = JSON.parse(fs.readFileSync(0, 'utf8'));
const plain = value => JSON.parse(JSON.stringify(value));
const equal = (actual, expected) => assert.deepEqual(plain(actual), plain(expected));
const limit = minutes => ({mode: 'limit', minutes});
const at = (value, source) => ({...value, source});
const valid = (kind, draft, errorKey = null, context) =>
  assert.deepEqual([validateRuleDraft(kind, draft, context).ok, validateRuleDraft(kind, draft, context).errorKey],
    [errorKey === null, errorKey]);
const day = snapshot.state.day_index;

for (const [date, index, weekday] of [['2020-01-01', 0, 3], ['2024-02-29', 1520, 4], ['2026-10-20', 2484, 2]]) {
  assert.equal(dayIndexToDateStr(index), date);
  assert.equal(dateStrToDayIndex(date), index);
  assert.equal(weekdayFromDayIndex(index), weekday);
}
assert.equal(dateStrToDayIndex(dayIndexToDateStr(65535)), 65535);
assert.equal(dayIndexToDateStr(65536), null);
for (const input of ['2019-12-31', '2200-01-01', '2026-02-29', '2024-02-30', '2024-04-31', '2026-1-20', '', null]) {
  assert.equal(dateStrToDayIndex(input), null, String(input));
}
assert.equal(minutesToHHMM(1440), '24:00');
assert.equal(minutesToHHMM(450), '07:30');
assert.equal(hhmmToMinutes('23:59'), 1439);
assert.equal(hhmmToMinutes('24:00', true), 1440);
assert.equal(hhmmToMinutes('24:00'), null);
assert.equal(hhmmToMinutes('12:60'), null);
assert.equal(hhmmToMinutes('12:30' + String.fromCharCode(10)), null);

const all = draftFromSnapshot(snapshot);
const scheduled = {...all.scheduled, enabled: true, rule: limit(75), start_day_index: day, end_day_index: day};
const holiday = {enabled: true, holiday_rule: limit(180), makeup_workday_rule: limit(45)};
const model = {...all, scheduled, holiday, today_override: {present: true, day_index: day, rule: limit(20)}};
equal(resolveQuotaForDay(model, day, true, 'statutory_holiday'), at(limit(20), 'today_override'));
model.today_override.day_index = day - 1;
equal(resolveQuotaForDay(model, day, true, 'statutory_holiday'), at(limit(75), 'scheduled_override'));
model.scheduled = {...scheduled, enabled: false};
equal(resolveQuotaForDay(model, day, true, 'statutory_holiday'), at(limit(180), 'statutory_holiday'));
equal(resolveQuotaForDay(model, day, true, 'makeup_workday'), at(limit(45), 'makeup_workday'));
equal(resolveQuotaForDay(model, day, true, 'ordinary'), at(limit(90), 'weekly'));
equal(resolveQuotaForDay(model, day, false, 'statutory_holiday'), at(limit(90), 'weekly'));
equal(resolveQuotaForDay(model, day, false, 'makeup_workday'), at(limit(90), 'weekly'));

const overridden = {...snapshot, rules_summary: {...snapshot.rules_summary, today_override_present: true,
  today_override_day_index: day, today_override_mode: 'limit', today_override_minutes: 100}};
const weekly = {days: Array.from({length: 7}, () => limit(35))};
const masked = previewRuleImpact(overridden, 'weekly', weekly, true);
assert.equal(masked.overriddenBy, 'today_override');
assert.equal(masked.quotaChanged, false);
const exhausted = previewRuleImpact(snapshot, 'weekly', weekly, true);
assert.equal(exhausted.beforeQuota.minutes, 90);
assert.equal(exhausted.afterQuota.minutes, 35);
assert.equal(exhausted.quotaChanged, true);
assert.equal(exhausted.estimatedRemainingMinutes, 0);
assert.equal(exhausted.willExhaustImmediately, true);
const unknownPlayed = {...snapshot, state: {...snapshot.state, played_minutes_available: false}};
for (const [view, fresh] of [[snapshot, false], [unknownPlayed, true]]) {
  const result = previewRuleImpact(view, 'weekly', weekly, fresh);
  assert.equal(result.estimatedRemainingMinutes, null);
  assert.equal(result.willExhaustImmediately, false);
}
for (const [dayType, quota] of [['statutory_holiday', 180], ['makeup_workday', 45]]) {
  const view = {...snapshot, state: {...snapshot.state, calendar_covered: true, calendar_day_type: dayType}};
  const result = previewRuleImpact(view, 'holiday', holiday, true);
  equal(result.afterQuota, at(limit(quota), dayType));
  assert.equal(result.estimatedRemainingMinutes, quota - 35);
}

valid('weekly', weekly);
valid('weekly', {days: weekly.days.slice(1)}, 'error101');
valid('weekly', {days: [limit(0), ...weekly.days.slice(1)]}, 'invalidMinutes');
valid('weekly', {days: [limit(3.5), ...weekly.days.slice(1)]}, 'invalidMinutes');
assert.equal(buildRuleAction('weekly', {days: [{mode: 'unlimited'}, ...weekly.days.slice(1)]}).payload.days[0].minutes, 0);
valid('scheduled', {...scheduled, end_day_index: day + 365});
valid('scheduled', {...scheduled, end_day_index: day + 366}, 'invalidDates');
valid('scheduled', {...scheduled, end_day_index: day - 1}, 'invalidDates');
equal(buildRuleAction('scheduled', {...scheduled, enabled: false}).payload, {enabled: false});
valid('holiday', {...holiday, holiday_rule: limit(1441)}, 'invalidMinutes');
valid('autonomy', {daily_buffer_minutes: 1}, 'invalidBuffer');

const night = (start, end) => ({enabled: true, start_minute: start, end_minute: end});
const bedtime = {...all.bedtime, enabled: true, activation: 'immediate'};
const badNight = {...bedtime, days: [night(420, 1260), ...bedtime.days.slice(1)]};
valid('bedtime', bedtime);
valid('bedtime', badNight, 'invalidBedtime');
const joined = {...bedtime, days: Array.from({length: 7}, () => night(1260, 420))};
joined.days[0] = night(1200, 600);
joined.days[1] = night(600, 420);
valid('bedtime', joined);
joined.days[1] = night(599, 420);
valid('bedtime', joined, 'overlappingBedtime');
const wrap = {...bedtime, days: [...bedtime.days]};
wrap.days[0] = night(599, 420);
wrap.days[6] = night(1200, 600);
valid('bedtime', wrap, 'overlappingBedtime');
const special = (start, end) => ({mode: 'custom', ...night(start, end)});
valid('bedtime', {...bedtime, holiday: special(150, 60), makeup: special(1320, 480)}, 'overlappingBedtime');
valid('bedtime', {...bedtime, holiday: {...special(1200, 200), enabled: false}}, 'invalidBedtime');
valid('bedtime', {...bedtime, scheduled: {...bedtime.scheduled, present: true, start_day_index: day, end_day_index: day + 366}},
  'invalidDates');
valid('bedtime', {...bedtime, activation: 'now'}, 'error101');
const longSleep = {...bedtime, calendar_enabled: true, holiday: special(1300, 440), makeup: special(1330, 500)};
equal(resolveBedtimeForStartDay(longSleep, day, true, 'statutory_holiday'),
  {window: night(1300, 440), source: 'statutory_holiday', calendar_covered: true});
equal(resolveBedtimeForStartDay(longSleep, day, true, 'makeup_workday'),
  {window: night(1330, 500), source: 'makeup_workday', calendar_covered: true});
const bedOverride = {...longSleep, scheduled: {...longSleep.scheduled, present: true, start_day_index: day,
  end_day_index: day, mode: 'inherit'}};
equal(resolveBedtimeForStartDay(bedOverride, day, true, 'statutory_holiday'),
  {window: bedtime.days[0], source: 'weekly', calendar_covered: false});
const unconfirmed = {...snapshot, rules_summary: {...snapshot.rules_summary, bedtime_enabled: false,
  eye_care_enabled: false, force_docked: false, undocked_limit_enabled: false,
  school: {...snapshot.rules_summary.school, enabled: false}},
  state: {...snapshot.state, bedtime: {...snapshot.state.bedtime, official_setting_confirmed: false}}};
assert.equal(previewRuleImpact(unconfirmed, 'bedtime', bedtime, true).confirmationWarning, true);
assert.equal(previewRuleImpact(snapshot, 'bedtime', bedtime, true).confirmationWarning, false);
assert.equal(previewRuleImpact(unconfirmed, 'school', {...all.school, enabled: true}, true).confirmationWarning, true);
assert.equal(previewRuleImpact(unconfirmed, 'eye_care', {enabled: true, play_minutes: 30, rest_minutes: 8}, true).confirmationWarning, true);
assert.equal(previewRuleImpact(unconfirmed, 'dock', {force_docked: false, undocked_limit_enabled: true, undocked_daily_minutes: 30}, true).confirmationWarning, true);

const monday = [[480, 540], [540, 600], [1320, 1440]];
const school = {...all.school, pause_on_holidays: true, days: [[], monday, [], [], [], [], []]};
valid('school', school);
valid('school', {...school, days: [[], [...monday, [900, 920]], [], [], [], [], []]}, 'invalidSchool');
valid('school', {...school, days: [[], [[480, 540], [539, 600]], [], [], [], [], []]}, 'invalidSchool');
valid('school', {...school, date: {mode: 2, start: day, end: day, windows: []}}, 'emptySchoolOverride');
valid('school', {...school, date: {mode: 1, start: day, end: day + 366, windows: []}}, 'invalidDates');
equal(resolveSchoolForDay(school, day, true, 'makeup_workday'), {windows: monday, source: 'makeup_workday'});
equal(resolveSchoolForDay(school, day, true, 'statutory_holiday'), {windows: [], source: 'statutory_holiday'});
const customSchool = {...school, date: {mode: 2, start: day, end: day, windows: [[750, 840]]}};
equal(previewRuleImpact(snapshot, 'school', customSchool, true).school,
  {enabled: true, windows: [[750, 840]], source: 'scheduled_override'});

const eye = {enabled: true, play_minutes: 30, rest_minutes: 8};
valid('eye_care', {...eye, rest_minutes: 61}, 'invalidMinutes');
equal(previewRuleImpact(snapshot, 'eye_care', eye, true).eye_care, eye);
const autonomy = {daily_buffer_minutes: 15};
equal(previewRuleImpact(snapshot, 'autonomy', autonomy, true).autonomy, {minutes: 15, claimedToday: false});
const dock = {force_docked: false, undocked_limit_enabled: true, undocked_daily_minutes: 45};
valid('dock', {...dock, force_docked: true}, 'error330', {dockSupported: false});
valid('dock', {...dock, undocked_daily_minutes: 0});
const handheld = {...snapshot, state: {...snapshot.state,
  dock: {...snapshot.state.dock, used_minutes: 30, operation_mode: 'undocked'}}};
const dockImpact = (draft, fresh = true, view = handheld) => previewRuleImpact(view, 'dock', draft, fresh).dock;
assert.equal(dockImpact(dock).estimatedRemainingMinutes, 15);
assert.equal(dockImpact(dock, false).estimatedRemainingMinutes, null);
assert.equal(dockImpact({...dock, undocked_daily_minutes: 30}).willRestrictImmediately, true);
assert.equal(dockImpact({...dock, force_docked: true}).willRestrictImmediately, true);
const waived = {...handheld, state: {...handheld.state, dock: {...handheld.state.dock, waived_today: true}}};
assert.equal(dockImpact({...dock, force_docked: true}, true, waived).willRestrictImmediately, false);

const edits = {weekly, scheduled, holiday, autonomy, bedtime: {...longSleep, activation: 'immediate'},
  school: customSchool, eye_care: eye, dock};
const actions = Object.entries(edits).map(([kind, draft]) => {
  valid(kind, draft);
  return buildRuleAction(kind, draft);
});
console.log(JSON.stringify(actions));
"""
    with running_rules_preview("normal") as client:
        view = client.get(DASH)
        result = subprocess.run([node, "-e", js, str(SOURCE / "rules_preview.js")], input=encode(view),
                                capture_output=True, timeout=15)
        assert result.returncode == 0, result.stderr.decode()
        actions = json.loads(result.stdout)
        assert [action["type"] for action in actions] == list(RULE_ACTIVITY)
        day = view["state"]["day_index"]
        baseline = view["rules_summary"]
        expected = {
            "set_weekly_template": {"days": [{"mode": "limit", "minutes": 35}] * 7},
            "set_scheduled_override": {"enabled": True, "start_day_index": day, "end_day_index": day,
                                       "rule": {"mode": "limit", "minutes": 75}},
            "set_holiday_policy": {"enabled": True, "holiday_rule": {"mode": "limit", "minutes": 180},
                                   "makeup_workday_rule": {"mode": "limit", "minutes": 45}},
            "set_autonomy_policy": {"daily_buffer_minutes": 15},
            "set_bedtime_policy": {
                "bedtime_enabled": True, "bedtime_days": baseline["bedtime_week"], "bedtime_calendar_enabled": True,
                "bedtime_holiday_mode": "custom", "bedtime_holiday_enabled": True,
                "bedtime_holiday_start_minute": 1300, "bedtime_holiday_end_minute": 440,
                "bedtime_makeup_mode": "custom", "bedtime_makeup_enabled": True,
                "bedtime_makeup_start_minute": 1330, "bedtime_makeup_end_minute": 500,
                **{key: value for key, value in baseline.items() if key.startswith("bedtime_scheduled_")},
                "activation": "immediate",
            },
            "set_school_policy": {"school": {
                "enabled": True, "pause_on_holidays": True,
                "days": [[], [[480, 540], [540, 600], [1320, 1440]], [], [], [], [], []],
                "date": {"mode": 2, "start": day, "end": day, "windows": [[750, 840]]},
            }},
            "set_eye_care_policy": {"enabled": True, "play_minutes": 30, "rest_minutes": 8},
            "set_dock_policy": {"force_docked": False, "undocked_limit_enabled": True, "undocked_daily_minutes": 45},
        }
        for action in actions:
            kind, payload = action["type"], action["payload"]
            assert payload == expected[kind]
            request_id = f"node-{kind}"
            client.action(view, request_id, kind, payload)
            receipt = client.receipt(request_id, kind)
            assert receipt["status"] == "ok", receipt
            updated = client.get(DASH)
            assert updated["rules_sha256"] != view["rules_sha256"]
            assert updated["activity"][-1]["action"] == RULE_ACTIVITY[kind]
            view = updated


def test_preview_rules() -> None:
    weekly = {"mode": "limit", "minutes": 110}
    window = {"enabled": True, "start_minute": 1260, "end_minute": 420}
    day = (date(2026, 10, 4) - date(2020, 1, 1)).days
    for when, expected in (
        (date(2027, 10, 1), (True, "statutory_holiday")),
        (date(2027, 10, 9), (True, "makeup_workday")),
        (date(2027, 10, 10), (True, "ordinary")),
        (date(2028, 1, 1), (False, "ordinary")),
    ):
        assert calendar_day((when - date(2020, 1, 1)).days) == expected
    school = {"enabled": True, "pause_on_holidays": True, "days": [[[500, 550], [800, 850]]] * 7,
              "date": {"mode": 2, "start": day, "end": day, "windows": [[710, 735], [750, 770], [800, 830]]}}
    bedtime = {"bedtime_enabled": True, "bedtime_days": [window] * 7, "bedtime_calendar_enabled": True,
               "bedtime_holiday_mode": "custom", "bedtime_holiday_enabled": True,
               "bedtime_holiday_start_minute": 1320, "bedtime_holiday_end_minute": 480,
               "bedtime_makeup_mode": "disabled",
               "bedtime_scheduled_present": True, "bedtime_scheduled_start_day_index": day,
               "bedtime_scheduled_end_day_index": day, "bedtime_scheduled_mode": "custom",
               "bedtime_scheduled_enabled": True, "bedtime_scheduled_start_minute": 700,
               "bedtime_scheduled_end_minute": 420, "activation": "next_window"}
    edits = {
        "set_weekly_template": {"days": [weekly] * 6 + [{"mode": "unlimited", "minutes": 0}]},
        "set_scheduled_override": {"enabled": True, "start_day_index": day, "end_day_index": day,
                                   "rule": {"mode": "limit", "minutes": 75}},
        "set_holiday_policy": {"enabled": True, "holiday_rule": {"mode": "limit", "minutes": 180},
                               "makeup_workday_rule": {"mode": "limit", "minutes": 45}},
        "set_autonomy_policy": {"daily_buffer_minutes": 15},
        "set_bedtime_policy": bedtime,
        "set_school_policy": {"school": school},
        "set_eye_care_policy": {"enabled": True, "play_minutes": 30, "rest_minutes": 8},
        "set_dock_policy": {"force_docked": False, "undocked_limit_enabled": True, "undocked_daily_minutes": 45},
    }
    with running_rules_preview("normal") as client:
        initial = view = client.get(DASH)
        for kind, args in edits.items():
            previous = view
            request_id = f"save-{kind}"
            client.action(view, request_id, kind, args, inner_hash=view["rules_sha256"].upper())
            result = client.receipt(request_id, kind)
            assert result["status"] == "ok", result
            view = client.get(DASH)
            state, summary = view["state"], view["rules_summary"]
            assert result["state"] == state
            assert view["rules_sha256"] != previous["rules_sha256"]
            assert view["activity"][-1]["action"] == RULE_ACTIVITY[kind]
            if kind == "set_weekly_template":
                assert summary["week"] == args["days"]
                assert state["rule_source"] == "weekly" and state["remaining_minutes"] == 75
                assert list(entry["day_index"] for entry in state["forecast"]) == list(range(day, day + 7))
                assert state["forecast"][6]["mode"] == 2
            elif kind == "set_scheduled_override":
                assert summary["scheduled_override_enabled"] and summary["scheduled_override_minutes"] == 75
                assert state["rule_source"] == "scheduled_override" and state["remaining_minutes"] == 40
            elif kind == "set_holiday_policy":
                assert summary["holiday_enabled"] and summary["holiday_minutes"] == 180
                assert summary["makeup_workday_mode"] == "limit" and summary["makeup_workday_minutes"] == 45
                assert state["calendar_covered"] and state["calendar_day_type"] == "statutory_holiday"
                assert (state["calendar_option_id"], state["calendar_source"]) == ("builtin-cn", "builtin")
                assert state["rule_source"] == "scheduled_override"
                assert state["forecast"][1]["rule_source"] == "statutory_holiday"
                assert state["forecast"][6]["rule_source"] == "makeup_workday" and state["forecast"][6]["minutes"] == 45
            elif kind == "set_autonomy_policy":
                assert summary["daily_buffer_minutes"] == state["autonomy"]["daily_buffer_minutes"] == 15
            elif kind == "set_bedtime_policy":
                assert summary["bedtime_week"] == args["bedtime_days"]
                assert all(summary[key] == value for key, value in args.items() if key not in ("bedtime_days", "activation"))
                bed = state["bedtime"]
                assert bed["official_setting_confirmed"] and bed["overlay_verified"]
                assert bed["active"] and bed["skipped"] and bed["source"] == "scheduled_override"
            elif kind == "set_school_policy":
                assert summary["school"] == school and state["school"]["enabled"]
                assert (state["school"]["current"]["start"], state["school"]["next"]["end"]) == (710, 770)
                assert state["school"]["forecast"] == [3, 0, 0, 0, 2, 2, 2]
            elif kind == "set_eye_care_policy":
                assert summary["eye_care_enabled"] and state["eye_care"]["enabled"]
                assert summary["eye_care_play_minutes"] == state["eye_care"]["play_minutes"] == 30
                assert summary["eye_care_rest_minutes"] == state["eye_care"]["rest_minutes"] == 8
            elif kind == "set_dock_policy":
                dock = state["dock"]
                assert dock["dock_supported_available"] and dock["dock_supported"] and dock["used_minutes"] == 0
                for field, value in args.items():
                    assert summary[field] == dock[field] == value

        kind = "set_scheduled_override"
        assert client.action(initial, "stale-edit", kind, {"enabled": False}, 409)["error_code"] == 606
        assert client.get(DASH)["rules_sha256"] == view["rules_sha256"]
        client.action(view, "clear-date", kind, {"enabled": False})
        assert client.receipt("clear-date", kind)["status"] == "ok"
        view = client.get(DASH)
        assert not view["rules_summary"]["scheduled_override_enabled"]
        assert view["state"]["rule_source"] == "statutory_holiday" and view["state"]["remaining_minutes"] == 145
        client.action(view, "today-precedence", "set_today_limit", {"minutes": 50})
        assert client.receipt("today-precedence", "set_today_limit")["status"] == "ok"
        view = client.get(DASH)
        assert view["state"]["rule_source"] == "today_override" and view["state"]["remaining_minutes"] == 15
        kind = "set_bedtime_policy"
        client.action(view, "immediate", kind, {**bedtime, "activation": "immediate",
                                               "bedtime_scheduled_start_minute": 705})
        assert client.receipt("immediate", kind)["status"] == "ok"
        bed = client.get(DASH)["state"]["bedtime"]
        assert bed["active"] and not bed["skipped"] and bed["start_minute"] == 705

    with running_rules_preview("normal") as client:
        view = client.get(DASH)
        for kind, args in edits.items():
            for suffix, options in (("inner", {"omit_inner": True}), ("outer", {"omit_outer": True}),
                                    ("different", {"inner_hash": "0" * 64})):
                assert client.action(view, f"{kind}-{suffix}", kind, args, 400, **options)["error_code"] == 101
        for index, hash_value in enumerate(("", 42, "a" * 63, "g" * 64)):
            assert client.action(view, f"bad-inner-{index}", "set_autonomy_policy", edits["set_autonomy_policy"],
                                 400, inner_hash=hash_value)["error_code"] == 101
            assert client.action({**view, "rules_sha256": hash_value}, f"bad-outer-{index}",
                                 "set_autonomy_policy", edits["set_autonomy_policy"], 400)["error_code"] == 101
        assert client.action(view, "hash-mismatch", "status", {}, 400, inner_hash="0" * 64)["error_code"] == 101
        assert client.action(view, "nested-digest", "status",
                             {"expected_rules_sha256": view["rules_sha256"]}, 400)["error_code"] == 101
        invalid_edits = (
            ("set_weekly_template", {"days": [{"mode": "limit", "minutes": 0}] * 7}),
            ("set_weekly_template", {"days": [{"mode": "limit", "minutes": 1441}] * 7}),
            ("set_scheduled_override", {**edits["set_scheduled_override"], "end_day_index": day - 1}),
            ("set_scheduled_override", {**edits["set_scheduled_override"], "end_day_index": day + 366}),
            ("set_holiday_policy", {**edits["set_holiday_policy"], "enabled": 1}),
            ("set_autonomy_policy", {"daily_buffer_minutes": 6}),
            ("set_bedtime_policy", {**bedtime, "bedtime_days": [{**window, "start_minute": 300}] * 7}),
            ("set_bedtime_policy", {**bedtime, "bedtime_days": [{**window, "end_minute": 750},
                                                               {**window, "start_minute": 740}, *([window] * 5)]}),
            ("set_school_policy", {"school": {**school, "days": [[[1, 2], [2, 3], [3, 4], [4, 5]]] * 7}}),
            ("set_school_policy", {"school": {**school, "days": [[[1, 10], [9, 11]]] * 7}}),
            ("set_eye_care_policy", {"enabled": True, "play_minutes": 0, "rest_minutes": 8}),
            ("set_eye_care_policy", {"enabled": True, "play_minutes": 30, "rest_minutes": 61}),
            ("set_dock_policy", {**edits["set_dock_policy"], "undocked_daily_minutes": 1441}),
        )
        for index, (kind, args) in enumerate(invalid_edits):
            assert client.action(view, f"bad-rule-{index}", kind, args, 400)["error_code"] == 101
        after = client.get(DASH)
        assert after["rules_sha256"] == view["rules_sha256"] and after["activity"] == view["activity"]

    with running_rules_preview("disabled") as client:
        view = client.get(DASH)
        for kind, args in edits.items():
            client.action(view, kind, kind, args)
            result = client.receipt(kind, kind)
            assert result["status"] == "error" and result["error"] == {"code": 300, "reason": "disabled"}
        forbidden = {
            "complete_setup": {}, "restore_install_snapshot": {}, "create_config_backup": {},
            "restore_config_backup": {"groups": 1, "stage_id": "preview", "sha256": "a" * 64},
            "import_holiday_calendar": {"file_name": "calendar.json", "sha256": "a" * 64},
            "confirm_bedtime_requirements": {"official_setting_confirmed": True, "overlay_risk_accepted": True,
                                             "confirmation_version": 1, "environment_fingerprint": "a" * 64},
            "disable_bedtime": {}, "offline_code": {"code": "12345678"},
            "clear_activity_history": {}, "clear_redemption_history": {},
        }
        for kind, args in forbidden.items():
            assert client.action(view, kind, kind, args, 403)["error_code"] == 605
            assert client.get(API + "/results/" + kind, 404)["reason"] == "not_found"
        after = client.get(DASH)
        assert after["rules_sha256"] == view["rules_sha256"] and after["activity"] == view["activity"]


def test_pin_login() -> None:
    day = (date(2026, 10, 4) - date(2020, 1, 1)).days
    now = lan_preview.EPOCH + day * 86400
    elapsed = 1.0

    def advance(seconds: float) -> None:
        nonlocal elapsed
        elapsed += seconds

    clock = SimpleNamespace(monotonic=lambda: elapsed, time=lambda: now)
    with patch.object(lan_preview, "time", clock):
        preview = Preview("normal", b"")
        with PreviewServer(("127.0.0.1", 0), preview) as server:
            worker = Thread(target=server.serve_forever, kwargs={"poll_interval": .01})
            worker.start()
            try:
                client = Client(server.server_port, lan_preview.DEVICE, preview.secret, wait=advance)
                headers, _ = client.send("GET", API + "/pin-session", 405)
                assert headers["Allow"] == "POST"
                for bad in ({}, {"pin": "110"}, {"pin": "1234", "extra": 1}, {"pin": "12ab"}):
                    assert json.loads(client.send("POST", API + "/pin-session", 400, body=encode(bad))[1])["error_code"] == 101
                for attempt in range(3):
                    resp_headers, body = client.send("POST", API + "/pin-session", 429 if attempt == 2 else 401,
                                                     body=encode({"pin": "9999"}))
                    payload = json.loads(body)
                    assert payload["error_code"] == (604 if attempt == 2 else 601)
                assert int(resp_headers["Retry-After"]) == payload["retry_after"] == 60
                now += 60
                login = json.loads(client.send("POST", API + "/pin-session", 200, body=encode({"pin": "123456"}))[1])
                assert login["ok"] is True and login["device_id"] == lan_preview.DEVICE
                assert preview.secret not in json.dumps(login)
                client.session_id = login["session_id"]
                client.key = bytes.fromhex(login["session_key"])
                client.now = login["server_time"]
                view = client.get(DASH)
                client.action(view, "pin-add", "add_today_minutes", {"minutes": 15})
                assert client.receipt("pin-add", "add_today_minutes")["status"] == "ok"
            finally:
                server.shutdown()
                worker.join(timeout=5)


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
        timeline = client.get(API + "/usage-timeline")
        assert timeline["ok"] is True and timeline["slot_minutes"] == 30 and timeline["days"], timeline
        assert all(isinstance(row["slots"], list) for row in timeline["days"])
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
            if kind == "waive_dock_policy_today":
                assert client.get(DASH)["activity"][-1]["action"] == "dock_waive"
    test_pin_login()
    test_preview_rules()
    test_preview_passcodes()
    test_preview_extended()


def test_preview_passcodes() -> None:
    with running_preview("normal") as details:
        client = Client(*details)
        client.handshake()
        listed = client.get(API + "/passcodes")
        assert listed["ok"] is True and listed["max_count"] == 8 and len(listed["passcodes"]) == 2
        dash = client.get(DASH)
        # Create enhanced recurring passcode (weekly, max_uses=3, weekend)
        client.action(dash, "pc-add", "upsert_daily_passcode", {
            "id": 0, "label": "三宝", "code": "22334455", "minutes": 25,
            "enabled": True, "start_day_index": dash["state"]["day_index"], "end_day_index": 0,
            "period": "weekly", "interval_days": 1, "max_uses": 3, "day_filter": "weekend"
        })
        assert client.receipt("pc-add", "upsert_daily_passcode")["status"] == "ok"
        listed = client.get(API + "/passcodes")
        assert len(listed["passcodes"]) == 3
        created = listed["passcodes"][-1]
        assert created["period"] == "weekly" and created["max_uses"] == 3 and created["day_filter"] == "weekend"
        new_id = created["id"]
        # Duplicate rejected with 213
        client.action(dash, "pc-dup", "upsert_daily_passcode", {
            "id": 0, "label": "重复", "code": "22334455", "minutes": 15,
            "enabled": True, "start_day_index": dash["state"]["day_index"], "end_day_index": 0
        })
        assert client.receipt("pc-dup", "upsert_daily_passcode")["error"]["code"] == 213
        # Disable & re-enable
        client.action(dash, "pc-dis", "set_daily_passcode_enabled", {"id": new_id, "enabled": False})
        assert client.receipt("pc-dis", "set_daily_passcode_enabled")["status"] == "ok"
        listed = client.get(API + "/passcodes")
        assert next(p for p in listed["passcodes"] if p["id"] == new_id)["enabled"] is False
        # Delete
        client.action(dash, "pc-del", "delete_daily_passcode", {"id": new_id})
        assert client.receipt("pc-del", "delete_daily_passcode")["status"] == "ok"
        assert len(client.get(API + "/passcodes")["passcodes"]) == 2
        dash_after = client.get(DASH)
        acts = [(a["action"], a.get("label", "")) for a in dash_after["activity"]]
        assert ("passcode_create", "三宝") in acts
        assert ("passcode_disable", "三宝") in acts
        assert ("passcode_delete", "三宝") in acts
    with running_preview("disabled") as details:
        client = Client(*details)
        client.handshake()
        dash = client.get(DASH)
        # Emergency disable stays allowed under disable.flag
        client.action(dash, "pc-em-dis", "set_daily_passcode_enabled", {"id": 1, "enabled": False})
        assert client.receipt("pc-em-dis", "set_daily_passcode_enabled")["status"] == "ok"
        # Re-enabling or creating is blocked with 300
        client.action(dash, "pc-em-en", "set_daily_passcode_enabled", {"id": 1, "enabled": True})
        assert client.receipt("pc-em-en", "set_daily_passcode_enabled")["error"]["code"] == 300
    print("PASS: LAN preview passcodes")


def test_preview_extended() -> None:
    with running_preview("normal") as details:
        client = Client(*details)
        assert json.loads(client.send("GET", API + "/redemptions", 401)[1])["error_code"] == 600
        assert json.loads(client.send("GET", API + "/activity", 401)[1])["error_code"] == 600
        assert json.loads(client.send("GET", API + "/calendars", 401)[1])["error_code"] == 600
        client.handshake()
        dash = client.get(DASH)
        day = dash["state"]["day_index"]

        red = client.get(API + "/redemptions")
        assert red["ok"] is True and red["max_daily_nonces"] == 512 and red["max_add_minutes"] == 240
        assert len(red["redemptions"]) == 2 and red["issued_today_count"] == 0
        assert red["redemptions"][0]["redeemed_at"] >= red["redemptions"][1]["redeemed_at"]
        assert len(client.get(API + "/redemptions?limit=1")["redemptions"]) == 1
        for bad_q in ("/redemptions?", "/redemptions?limit=0", "/redemptions?limit=101", "/redemptions?foo=1"):
            assert client.get(API + bad_q, 400)["error_code"] == 101

        act0 = client.get(API + "/activity?limit=1&offset=0")
        assert act0["ok"] is True and act0["total_count"] >= 1 and len(act0["activity"]) == 1
        for bad_q in ("/activity?", "/activity?limit=0", "/activity?offset=501", "/activity?x=1"):
            assert client.get(API + bad_q, 400)["error_code"] == 101

        cals = client.get(API + "/calendars")
        assert cals["ok"] is True and cals["active_option_id"] == "builtin-cn"
        assert {opt["option_id"] for opt in cals["options"]} >= {"builtin-cn", "demo-jp"}
        assert len(cals["years"]) == 2 and len(cals["catalog_sha256"]) == 64
        assert len(client.get(API + "/calendars?year=2027")["years"]) == 1
        for bad_q in ("/calendars?", "/calendars?year=2019", "/calendars?year=abc"):
            assert client.get(API + bad_q, 400)["error_code"] == 101

        # Issue single code for today and batch of 3 for tomorrow
        client.action(dash, "ot-1", "issue_offline_code", {"day_index": day, "minutes": 30, "count": 1})
        r1 = client.receipt("ot-1", "issue_offline_code")
        assert r1["status"] == "ok" and len(r1["issued"]["codes"]) == 1
        c1 = r1["issued"]["codes"][0]
        assert len(c1) == 8 and c1.isdigit()
        assert r1["issued"]["issued_count"] == 1 and r1["issued"]["remaining_nonces"] == 511

        client.action(dash, "ot-3", "issue_offline_code", {"day_index": day + 1, "minutes": 15, "count": 3})
        r3 = client.receipt("ot-3", "issue_offline_code")
        assert r3["status"] == "ok" and len(r3["issued"]["codes"]) == 3
        assert len(set(r3["issued"]["codes"])) == 3
        assert r3["issued"]["issued_count"] == 3 and r3["issued"]["remaining_nonces"] == 509

        # Activity records grant_lan_issue without leaking plaintext 8-digit codes
        act_after = client.get(API + "/activity?limit=10&offset=0")
        assert act_after["has_more"] is False and act_after["total_count"] >= 3
        issue_rows = [row for row in act_after["activity"] if row["action"] == "grant_lan_issue"]
        assert len(issue_rows) == 2
        act_text = json.dumps(act_after)
        for code in [c1, *r3["issued"]["codes"]]:
            assert code not in act_text
        assert client.get(API + "/redemptions")["issued_today_count"] == 1

        # Validation & error paths
        assert client.action(dash, "ot-bad-min", "issue_offline_code",
                             {"day_index": day, "minutes": 7, "count": 1}, 400)["error_code"] == 101
        client.action(dash, "ot-past", "issue_offline_code", {"day_index": day - 1, "minutes": 15, "count": 1})
        assert client.receipt("ot-past", "issue_offline_code")["error"]["code"] == 205

        # Switch holiday calendar with optimistic catalog_sha256 lock
        sha = cals["catalog_sha256"]
        client.action(dash, "cal-stale", "activate_holiday_calendar",
                      {"option_id": "demo-jp", "catalog_sha256": "0" * 64})
        assert client.receipt("cal-stale", "activate_holiday_calendar")["error"]["code"] == 506
        client.action(dash, "cal-missing", "activate_holiday_calendar",
                      {"option_id": "no-such", "catalog_sha256": sha})
        assert client.receipt("cal-missing", "activate_holiday_calendar")["error"]["code"] == 505
        client.action(dash, "cal-jp", "activate_holiday_calendar",
                      {"option_id": "demo-jp", "catalog_sha256": sha})
        assert client.receipt("cal-jp", "activate_holiday_calendar")["status"] == "ok"
        assert client.get(API + "/calendars")["active_option_id"] == "demo-jp"

    # Max add limit (207) and quota exhaustion (217)
    preview = Preview("normal", b"")
    preview.max_add_minutes = 60
    preview.issued_nonces[preview.day] = set(range(510))
    with PreviewServer(("127.0.0.1", 0), preview) as server:
        worker = Thread(target=server.serve_forever, kwargs={"poll_interval": .01})
        worker.start()
        try:
            client = Client(server.server_port, lan_preview.DEVICE, preview.secret)
            client.handshake()
            dash = client.get(DASH)
            day = dash["state"]["day_index"]
            client.action(dash, "ot-cap", "issue_offline_code", {"day_index": day, "minutes": 90, "count": 1})
            assert client.receipt("ot-cap", "issue_offline_code")["error"]["code"] == 207
            client.action(dash, "ot-full", "issue_offline_code", {"day_index": day, "minutes": 15, "count": 3})
            assert client.receipt("ot-full", "issue_offline_code")["error"]["code"] == 217
        finally:
            server.shutdown()
            worker.join(timeout=5)

    with running_preview("disabled") as details:
        client = Client(*details)
        client.handshake()
        dash = client.get(DASH)
        client.action(dash, "ot-dis", "issue_offline_code",
                      {"day_index": dash["state"]["day_index"], "minutes": 15, "count": 1})
        assert client.receipt("ot-dis", "issue_offline_code")["error"]["code"] == 300
    print("PASS: LAN preview extended APIs and actions")


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Test LAN web assets and the HTTP preview.")
    parser.add_argument("--node-only", action="store_true", help="run the JavaScript vectors")
    args = parser.parse_args(argv)
    test_crypto()
    test_rules_preview()
    if not args.node_only:
        html, compressed = test_bundle()
        test_translations()
        test_preview(html, compressed)
        print(f"PASS: LAN bundle ({len(compressed)} bytes), translations and HTTP preview")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
