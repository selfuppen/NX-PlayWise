#!/usr/bin/env python3
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.device import lan_remote_e2e as e2e


class _MockLanHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    session_id = "0123456789abcdef0123456789abcdef"
    session_key = "11" * 32
    device_id = "mock-switch"
    server_time = 1800000050
    pin = "0831"

    def log_message(self, format: str, *args: object) -> None:
        return

    def _send_json(self, code: int, obj: dict[str, object], *, security: bool = True) -> None:
        body = json.dumps(obj).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        if security:
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'self'")
        self.end_headers()
        self.wfile.write(body)

    def _verify_sig(self, method: str, path: str, body: bytes) -> bool:
        sid = self.headers.get("X-PlayWise-Session", "")
        ts = self.headers.get("X-PlayWise-Timestamp", "")
        nonce = self.headers.get("X-PlayWise-Nonce", "")
        sig = self.headers.get("X-PlayWise-Signature", "")
        if sid != self.session_id or not ts or not nonce or not sig:
            return False
        expected = e2e.compute_http_signature(self.session_key, method, path, int(ts), nonce, body)
        return expected == sig

    def do_GET(self) -> None:
        if self.path == "/":
            body = b"fake-gzip-html"
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Encoding", "gzip")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'self'")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/api/v1/health":
            self._send_json(200, {"ok": True, "backend_ready": True})
            return
        if self.path == "/api/v1/dashboard":
            if not self._verify_sig("GET", self.path, b""):
                self._send_json(401, {"ok": False, "reason": "remote_auth_required"})
                return
            self._send_json(200, {"ok": True, "day_index": 2551, "rules_sha256": "aa" * 32})
            return
        if self.path == "/api/v1/usage-timeline":
            if not self._verify_sig("GET", self.path, b""):
                self._send_json(401, {"ok": False})
                return
            self._send_json(200, {"ok": True, "today_total_s": 1200, "slots": [[10, 1200]]})
            return
        if self.path == "/api/v1/passcodes":
            if not self._verify_sig("GET", self.path, b""):
                self._send_json(401, {"ok": False})
                return
            self._send_json(200, {"ok": True, "items": []})
            return
        self._send_json(404, {"ok": False})

    def do_POST(self) -> None:
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length) if length > 0 else b""
        if self.path == "/api/v1/pin-session":
            data = json.loads(body.decode("utf-8"))
            if data.get("pin") == self.pin:
                self._send_json(200, {
                    "ok": True,
                    "device_id": self.device_id,
                    "session_id": self.session_id,
                    "session_key": self.session_key,
                    "expires_at": self.server_time + 900,
                    "server_time": self.server_time,
                })
            else:
                self._send_json(401, {"ok": False, "reason": "remote_auth_invalid"})
            return
        if self.path == "/api/v1/actions":
            if not self._verify_sig("POST", self.path, body):
                self._send_json(401, {"ok": False})
                return
            env = json.loads(body.decode("utf-8"))
            payload_raw = json.dumps(env["payload"], separators=(",", ":")).encode("utf-8")
            expected = e2e.compute_envelope_signature(
                self.session_key,
                device_id=env["device_id"],
                request_id=env["request_id"],
                timestamp=env["timestamp"],
                nonce=env["nonce"],
                seq=env["seq"],
                expected_day_index=env["expected_day_index"],
                expected_rules_sha256=env["expected_rules_sha256"],
                payload_raw=payload_raw,
            )
            if env.get("signature") != expected:
                self._send_json(401, {"ok": False, "reason": "bad_sig"})
                return
            self._send_json(200, {"ok": True, "status": "ready", "request_id": env["request_id"]})
            return
        self._send_json(404, {"ok": False})


class _FakeFTP:
    def __init__(self, files: dict[str, bytes]) -> None:
        self.files = files

    def connect(self, host: str, port: int, timeout: float = 10.0) -> None:
        return

    def login(self) -> None:
        return

    def retrbinary(self, cmd: str, cb: object) -> None:
        path = cmd.removeprefix("RETR ").strip()
        if path not in self.files:
            raise FileNotFoundError(path)
        cb(self.files[path])  # type: ignore[operator]

    def quit(self) -> None:
        return


def _make_sd_files(build_rel: str, net_rel: str, updated_at: int) -> dict[str, bytes]:
    art_payload = b"artifact-bytes"
    art_spec = {"size": len(art_payload), "sha256": hashlib.sha256(art_payload).hexdigest()}
    return {
        "/switch/playwise/build.json": json.dumps({"release_id": build_rel}).encode("utf-8"),
        "/switch/playwise/package-artifacts.json": json.dumps({
            "release_id": build_rel,
            "artifacts": {"switch/playwise/pctc.nro": art_spec},
        }).encode("utf-8"),
        "/switch/playwise/handover/runtime-ready.json": json.dumps({
            "release_id": build_rel,
            "pid": 131,
            "boot_id": "boot1234",
        }).encode("utf-8"),
        "/switch/playwise/handover/net-runtime.json": json.dumps({
            "release_id": net_rel,
            "pid": 132,
            "running": True,
            "state": "listening",
            "port": 8787,
            "updated_at": updated_at,
        }).encode("utf-8"),
        "/switch/playwise/remote.json": json.dumps({
            "version": 1,
            "lan_enabled": True,
            "lan_port": 8787,
            "key_epoch": 1,
        }).encode("utf-8"),
        "/atmosphere/contents/4200000000BD2300/flags/boot2.flag": b"",
        "/atmosphere/contents/4200000000BD2301/flags/boot2.flag": b"1\n",
        "/switch/playwise/pctc.nro": art_payload,
    }


class LanRemoteE2ETest(unittest.TestCase):
    def setUp(self) -> None:
        self.server = HTTPServer(("127.0.0.1", 0), _MockLanHandler)
        self.port = self.server.server_port
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)

    def test_e2e_pass_redacted_and_deterministic_verify(self) -> None:
        files = _make_sd_files("playwise-4.3.3+abc", "playwise-4.3.3+abc", 1800000000)
        with mock.patch.object(e2e.ftplib, "FTP", return_value=_FakeFTP(files)):
            report = e2e.run_e2e(
                host="127.0.0.1",
                http_port=self.port,
                pin="0831",
                write_check=True,
                min_stale_s=16,
                seq_count=3,
            )
        self.assertEqual(report["status"], "PASS")
        self.assertFalse(report["qualified"])
        self.assertTrue(report["redaction_clean"])
        raw_text = json.dumps(report)
        self.assertNotIn("0831", raw_text)
        self.assertNotIn(_MockLanHandler.session_key, raw_text)
        self.assertNotIn(_MockLanHandler.session_id, raw_text)

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "lan-e2e-report.json"
            path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
            v1 = e2e.verify_report(path)
            v2 = e2e.verify_report(path)
            self.assertEqual(v1, v2)
            self.assertEqual(v1["status"], "PASS")
            self.assertFalse(v1["qualified"])

    def test_e2e_detects_release_mismatch(self) -> None:
        files = _make_sd_files("playwise-4.3.2+new", "playwise-4.3.0+old", 1800000000)
        with mock.patch.object(e2e.ftplib, "FTP", return_value=_FakeFTP(files)):
            report = e2e.run_e2e(
                host="127.0.0.1",
                http_port=self.port,
                pin="0831",
                seq_count=1,
            )
        self.assertEqual(report["status"], "FAIL")
        failed = {c["name"] for c in report["checks"] if not c["ok"]}
        self.assertIn("four_way_release_id_match", failed)

    def test_cli_pin_env_and_verify(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            env = dict(os.environ)
            env["PLAYWISE_TEST_PIN_UNIT"] = "0831"
            out = Path(tmp) / "run"
            run_proc = subprocess.run(
                [
                    sys.executable, "-X", "utf8",
                    str(ROOT / "tools" / "device" / "lan_remote_e2e.py"),
                    "run", "--host", "127.0.0.1", "--port", str(self.port),
                    "--skip-ftp", "--pin-env", "PLAYWISE_TEST_PIN_UNIT",
                    "--seq-count", "2", "--out", str(out),
                ],
                env=env, check=True, capture_output=True, text=True, encoding="utf-8",
            )
            self.assertIn('"status": "PASS"', run_proc.stdout)
            report_path = out / "lan-e2e-report.json"
            v1 = subprocess.run(
                [
                    sys.executable, "-X", "utf8",
                    str(ROOT / "tools" / "device" / "lan_remote_e2e.py"),
                    "verify", "--report", str(report_path),
                ],
                check=True, capture_output=True, text=True, encoding="utf-8",
            )
            v2 = subprocess.run(
                [
                    sys.executable, "-X", "utf8",
                    str(ROOT / "tools" / "device" / "lan_remote_e2e.py"),
                    "verify", "--report", str(report_path),
                ],
                check=True, capture_output=True, text=True, encoding="utf-8",
            )
            self.assertEqual(v1.stdout, v2.stdout)


if __name__ == "__main__":
    unittest.main()
