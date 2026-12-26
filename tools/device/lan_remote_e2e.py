#!/usr/bin/env python3
"""Reusable end-to-end verification tool for PlayWise LAN Remote Control (BD2301).

Performs read-only SD/FTP identity & 4-way release_id consistency checks,
HTTP security header and health checks, PIN session auth (401 negative + 200
positive), signed dashboard/usage-timeline/passcodes checks, optional write
check, and sequential stability smoke test.

Never logs, prints, or persists PINs, remote secrets, session IDs, or session keys.
All reports always record ``qualified: false``; offline ``verify`` is deterministic.
"""
from __future__ import annotations

import argparse
import ftplib
import hashlib
import hmac
import json
import os
import re
import secrets
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any


if hasattr(sys.stdout, "reconfigure"):
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
if hasattr(sys.stderr, "reconfigure"):
    try:
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass


REQUIRED_SECURITY_HEADERS = (
    "cache-control",
    "x-content-type-options",
    "x-frame-options",
    "referrer-policy",
    "content-security-policy",
)

SD_CORE_PATHS = {
    "build": "/switch/playwise/build.json",
    "artifacts": "/switch/playwise/package-artifacts.json",
    "runtime_ready": "/switch/playwise/handover/runtime-ready.json",
    "net_runtime": "/switch/playwise/handover/net-runtime.json",
    "remote_config": "/switch/playwise/remote.json",
    "boot2_main": "/atmosphere/contents/4200000000BD2300/flags/boot2.flag",
    "boot2_net": "/atmosphere/contents/4200000000BD2301/flags/boot2.flag",
}

REPORT_SCHEMA_VERSION = 1
REQUIRED_REPORT_KEYS = (
    "schema_version",
    "qualified",
    "host",
    "port",
    "checked_at_unix",
    "status",
    "checks",
    "release_ids",
    "redaction_clean",
)
SENSITIVE_KEY_NAMES = frozenset({
    "pin",
    "remote_secret",
    "grant_secret",
    "session_key",
    "session_id",
    "secret",
})


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def compute_http_signature(
    session_key_hex: str,
    method: str,
    path: str,
    timestamp: int,
    nonce: str,
    body: bytes,
) -> str:
    key = bytes.fromhex(session_key_hex)
    body_hash = sha256_hex(body)
    message = f"{method}\n{path}\n{timestamp}\n{nonce}\n{body_hash}".encode("utf-8")
    return hmac.new(key, message, hashlib.sha256).hexdigest()


def compute_envelope_signature(
    session_key_hex: str,
    *,
    device_id: str,
    request_id: str,
    timestamp: int,
    nonce: str,
    seq: int,
    expected_day_index: int,
    expected_rules_sha256: str,
    payload_raw: bytes,
) -> str:
    key = bytes.fromhex(session_key_hex)
    payload_hash = sha256_hex(payload_raw)
    message = (
        f"env:v1\n{device_id}\n{request_id}\n{timestamp}\n{nonce}\n"
        f"{seq}\n{expected_day_index}\n{expected_rules_sha256}\n{payload_hash}"
    ).encode("utf-8")
    return hmac.new(key, message, hashlib.sha256).hexdigest()


def _ftp_read_bytes(ftp: ftplib.FTP, remote_path: str) -> bytes:
    chunks: list[bytes] = []
    ftp.retrbinary("RETR " + remote_path, chunks.append)
    return b"".join(chunks)


def _ftp_read_json(ftp: ftplib.FTP, remote_path: str) -> dict[str, Any]:
    raw = _ftp_read_bytes(ftp, remote_path)
    data = json.loads(raw.decode("utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"Expected JSON object at {remote_path}")
    return data


def _http_request(
    base_url: str,
    method: str,
    path: str,
    *,
    body: bytes = b"",
    headers: dict[str, str] | None = None,
    timeout: float = 8.0,
) -> tuple[int, dict[str, str], bytes]:
    req_headers = dict(headers or {})
    if body and "Content-Type" not in req_headers:
        req_headers["Content-Type"] = "application/json"
    req = urllib.request.Request(
        base_url + path,
        data=body if method != "GET" else None,
        headers=req_headers,
        method=method,
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            hdrs = {k.lower(): v for k, v in resp.headers.items()}
            return resp.status, hdrs, resp.read()
    except urllib.error.HTTPError as exc:
        hdrs = {k.lower(): v for k, v in exc.headers.items()} if exc.headers else {}
        return exc.code, hdrs, exc.read()


def _signed_headers(
    session_id: str,
    session_key_hex: str,
    method: str,
    path: str,
    server_time: int,
    body: bytes = b"",
) -> dict[str, str]:
    nonce = secrets.token_hex(8)
    sig = compute_http_signature(session_key_hex, method, path, server_time, nonce, body)
    return {
        "X-PlayWise-Session": session_id,
        "X-PlayWise-Timestamp": str(server_time),
        "X-PlayWise-Nonce": nonce,
        "X-PlayWise-Signature": sig,
    }


def scan_for_secrets(obj: Any, forbidden_values: list[str]) -> list[str]:
    issues: list[str] = []

    def _walk(node: Any, prefix: str) -> None:
        if isinstance(node, dict):
            for k, v in node.items():
                key_lower = str(k).lower()
                if key_lower in SENSITIVE_KEY_NAMES:
                    issues.append(f"sensitive_key:{prefix}{k}")
                _walk(v, f"{prefix}{k}.")
        elif isinstance(node, list):
            for idx, item in enumerate(node):
                _walk(item, f"{prefix}[{idx}].")
        elif isinstance(node, str):
            for secret in forbidden_values:
                if secret and secret in node:
                    issues.append(f"secret_value_leak:{prefix}")

    _walk(obj, "")
    return issues


def check_ftp_consistency(
    host: str,
    ftp_port: int,
    *,
    timeout: float = 10.0,
    verify_artifact_hashes: bool = True,
) -> tuple[list[dict[str, Any]], dict[str, str], dict[str, Any]]:
    checks: list[dict[str, Any]] = []
    release_ids: dict[str, str] = {}
    meta: dict[str, Any] = {}
    ftp = ftplib.FTP()
    ftp.connect(host, ftp_port, timeout=timeout)
    ftp.login()
    try:
        build = _ftp_read_json(ftp, SD_CORE_PATHS["build"])
        artifacts = _ftp_read_json(ftp, SD_CORE_PATHS["artifacts"])
        runtime_ready = _ftp_read_json(ftp, SD_CORE_PATHS["runtime_ready"])
        net_runtime = _ftp_read_json(ftp, SD_CORE_PATHS["net_runtime"])
        remote_cfg = _ftp_read_json(ftp, SD_CORE_PATHS["remote_config"])

        release_ids = {
            "build_json": str(build.get("release_id", "")),
            "package_artifacts": str(artifacts.get("release_id", "")),
            "runtime_ready": str(runtime_ready.get("release_id", "")),
            "net_runtime": str(net_runtime.get("release_id", "")),
        }
        unique_ids = set(release_ids.values())
        four_way_ok = len(unique_ids) == 1 and "" not in unique_ids
        checks.append({
            "name": "four_way_release_id_match",
            "ok": four_way_ok,
            "detail": release_ids,
        })

        boot_main_ok = True
        try:
            _ftp_read_bytes(ftp, SD_CORE_PATHS["boot2_main"])
        except Exception:
            boot_main_ok = False
        boot_net_ok = True
        try:
            _ftp_read_bytes(ftp, SD_CORE_PATHS["boot2_net"])
        except Exception:
            boot_net_ok = False
        checks.append({
            "name": "boot2_flags_present",
            "ok": boot_main_ok and boot_net_ok,
            "detail": {"main_boot2": boot_main_ok, "net_boot2": boot_net_ok},
        })

        lan_enabled = bool(remote_cfg.get("lan_enabled", False))
        lan_port = int(remote_cfg.get("lan_port", 0))
        net_state = str(net_runtime.get("state", ""))
        net_running = bool(net_runtime.get("running", False))
        net_updated_at = int(net_runtime.get("updated_at", 0))
        meta.update({
            "lan_port": lan_port,
            "net_state": net_state,
            "net_running": net_running,
            "net_updated_at": net_updated_at,
            "net_pid": int(net_runtime.get("pid", 0)),
            "main_pid": int(runtime_ready.get("pid", 0)),
            "main_boot_id": str(runtime_ready.get("boot_id", "")),
            "key_epoch": int(remote_cfg.get("key_epoch", 0)),
        })
        checks.append({
            "name": "lan_runtime_listening",
            "ok": lan_enabled and net_running and net_state == "listening" and lan_port > 0,
            "detail": {
                "lan_enabled": lan_enabled,
                "running": net_running,
                "state": net_state,
                "port": lan_port,
            },
        })

        if verify_artifact_hashes:
            art_map = artifacts.get("artifacts", {})
            mismatches: dict[str, dict[str, Any]] = {}
            if not isinstance(art_map, dict) or not art_map:
                mismatches["__manifest__"] = {"error": "empty_artifacts"}
            else:
                for rel_path, spec in art_map.items():
                    if not isinstance(spec, dict):
                        mismatches[rel_path] = {"error": "invalid_spec"}
                        continue
                    remote_path = "/" + str(rel_path).lstrip("/")
                    expected_size = int(spec.get("size", -1))
                    expected_sha = str(spec.get("sha256", "")).lower()
                    try:
                        data = _ftp_read_bytes(ftp, remote_path)
                    except Exception as exc:
                        mismatches[rel_path] = {"error": str(exc)}
                        continue
                    actual_sha = sha256_hex(data)
                    if len(data) != expected_size or actual_sha != expected_sha:
                        mismatches[rel_path] = {
                            "expected_size": expected_size,
                            "actual_size": len(data),
                            "expected_sha256": expected_sha,
                            "actual_sha256": actual_sha,
                        }
            checks.append({
                "name": "sd_artifact_hashes_match",
                "ok": not mismatches,
                "detail": {"checked": len(art_map) if isinstance(art_map, dict) else 0, "mismatches": mismatches},
            })
    finally:
        try:
            ftp.quit()
        except Exception:
            pass
    return checks, release_ids, meta


def run_e2e(
    *,
    host: str,
    http_port: int | None = None,
    ftp_port: int = 21,
    pin: str = "",
    skip_ftp: bool = False,
    skip_bad_pin: bool = False,
    write_check: bool = False,
    min_stale_s: int = 0,
    seq_count: int = 20,
    timeout: float = 8.0,
) -> dict[str, Any]:
    checks: list[dict[str, Any]] = []
    release_ids: dict[str, str] = {}
    meta: dict[str, Any] = {}
    forbidden: list[str] = [pin] if pin else []

    if not skip_ftp:
        ftp_checks, release_ids, meta = check_ftp_consistency(
            host, ftp_port, timeout=max(timeout, 10.0), verify_artifact_hashes=True,
        )
        checks.extend(ftp_checks)
    port = http_port if http_port is not None else int(meta.get("lan_port") or 8787)
    base_url = f"http://{host}:{port}"

    # 1. GET / page + security headers
    status, headers, page_body = _http_request(base_url, "GET", "/", timeout=timeout)
    missing_hdrs = [h for h in REQUIRED_SECURITY_HEADERS if h not in headers]
    checks.append({
        "name": "http_root_page",
        "ok": status == 200 and len(page_body) > 0 and not missing_hdrs,
        "detail": {
            "status": status,
            "bytes": len(page_body),
            "content_encoding": headers.get("content-encoding", ""),
            "missing_headers": missing_hdrs,
        },
    })

    # 2. GET /api/v1/health
    status, _, health_body = _http_request(base_url, "GET", "/api/v1/health", timeout=timeout)
    health_json: dict[str, Any] = {}
    try:
        health_json = json.loads(health_body.decode("utf-8"))
    except Exception:
        pass
    checks.append({
        "name": "http_health",
        "ok": status == 200 and bool(health_json.get("ok")) and bool(health_json.get("backend_ready")),
        "detail": {
            "status": status,
            "ok_field": health_json.get("ok"),
            "backend_ready": health_json.get("backend_ready"),
        },
    })

    # 3. Unauthenticated protected route must return 401
    status, _, _ = _http_request(base_url, "GET", "/api/v1/dashboard", timeout=timeout)
    checks.append({
        "name": "unauthenticated_dashboard_401",
        "ok": status == 401,
        "detail": {"status": status},
    })

    # 4. PIN login negative + positive checks (if PIN provided)
    session_id = ""
    session_key = ""
    device_id = ""
    server_time = int(time.time())
    if pin:
        if not skip_bad_pin:
            bad_pin = "0000" if pin != "0000" else "9999"
            bad_body = json.dumps({"pin": bad_pin}).encode("utf-8")
            status, _, _ = _http_request(base_url, "POST", "/api/v1/pin-session", body=bad_body, timeout=timeout)
            checks.append({
                "name": "pin_session_wrong_pin_401",
                "ok": status == 401,
                "detail": {"status": status},
            })

        good_body = json.dumps({"pin": pin}).encode("utf-8")
        status, _, good_resp = _http_request(base_url, "POST", "/api/v1/pin-session", body=good_body, timeout=timeout)
        good_json: dict[str, Any] = {}
        try:
            good_json = json.loads(good_resp.decode("utf-8"))
        except Exception:
            pass
        session_id = str(good_json.get("session_id", ""))
        session_key = str(good_json.get("session_key", ""))
        device_id = str(good_json.get("device_id", ""))
        server_time = int(good_json.get("server_time") or server_time)
        if session_id:
            forbidden.append(session_id)
        if session_key:
            forbidden.append(session_key)
        login_ok = status == 200 and bool(good_json.get("ok")) and bool(session_id) and bool(session_key)
        checks.append({
            "name": "pin_session_login_200",
            "ok": login_ok,
            "detail": {
                "status": status,
                "has_device_id": bool(device_id),
                "server_time": server_time,
            },
        })

        if min_stale_s > 0 and not skip_ftp:
            updated_at = int(meta.get("net_updated_at") or 0)
            age_s = server_time - updated_at if updated_at > 0 else -1
            checks.append({
                "name": "ipc_heartbeat_alive_past_file_ttl",
                "ok": updated_at > 0 and age_s >= min_stale_s,
                "detail": {
                    "net_updated_at": updated_at,
                    "server_time": server_time,
                    "file_age_s": age_s,
                    "min_stale_s": min_stale_s,
                },
            })

        if login_ok:
            # 5. Signed GET /api/v1/dashboard
            hdrs = _signed_headers(session_id, session_key, "GET", "/api/v1/dashboard", server_time)
            status, _, dash_body = _http_request(base_url, "GET", "/api/v1/dashboard", headers=hdrs, timeout=timeout)
            dash_json: dict[str, Any] = {}
            try:
                dash_json = json.loads(dash_body.decode("utf-8"))
            except Exception:
                pass
            checks.append({
                "name": "signed_dashboard_200",
                "ok": status == 200 and bool(dash_json.get("ok")),
                "detail": {
                    "status": status,
                    "day_index": dash_json.get("day_index"),
                    "has_rules_sha256": bool(dash_json.get("rules_sha256")),
                },
            })

            # 6. Signed GET /api/v1/usage-timeline
            hdrs = _signed_headers(session_id, session_key, "GET", "/api/v1/usage-timeline", server_time)
            status, _, tl_body = _http_request(base_url, "GET", "/api/v1/usage-timeline", headers=hdrs, timeout=timeout)
            tl_json: dict[str, Any] = {}
            try:
                tl_json = json.loads(tl_body.decode("utf-8"))
            except Exception:
                pass
            checks.append({
                "name": "signed_usage_timeline_200",
                "ok": status == 200 and bool(tl_json.get("ok")),
                "detail": {
                    "status": status,
                    "today_total_s": tl_json.get("today_total_s"),
                    "slot_count": len(tl_json.get("slots", [])) if isinstance(tl_json.get("slots"), list) else 0,
                },
            })

            # 7. Signed GET /api/v1/passcodes
            hdrs = _signed_headers(session_id, session_key, "GET", "/api/v1/passcodes", server_time)
            status, _, pc_body = _http_request(base_url, "GET", "/api/v1/passcodes", headers=hdrs, timeout=timeout)
            pc_json: dict[str, Any] = {}
            try:
                pc_json = json.loads(pc_body.decode("utf-8"))
            except Exception:
                pass
            checks.append({
                "name": "signed_passcodes_200",
                "ok": status == 200 and bool(pc_json.get("ok")),
                "detail": {
                    "status": status,
                    "item_count": len(pc_json.get("items", [])) if isinstance(pc_json.get("items"), list) else 0,
                },
            })

            # 8. Optional signed write check: set_today_limit
            if write_check and dash_json.get("ok"):
                day_index = int(dash_json.get("day_index") or 0)
                rules_sha = str(dash_json.get("rules_sha256") or "")
                req_id = f"lan-e2e-{secrets.token_hex(8)}"
                action_payload = {
                    "version": 1,
                    "request_id": req_id,
                    "type": "set_today_limit",
                    "created_at": server_time,
                    "payload": {"minutes": 180},
                }
                payload_raw = json.dumps(action_payload, separators=(",", ":")).encode("utf-8")
                nonce = secrets.token_hex(8)
                env_sig = compute_envelope_signature(
                    session_key,
                    device_id=device_id,
                    request_id=req_id,
                    timestamp=server_time,
                    nonce=nonce,
                    seq=1,
                    expected_day_index=day_index,
                    expected_rules_sha256=rules_sha,
                    payload_raw=payload_raw,
                )
                envelope = {
                    "envelope_version": 1,
                    "device_id": device_id,
                    "request_id": req_id,
                    "timestamp": server_time,
                    "nonce": nonce,
                    "seq": 1,
                    "expected_day_index": day_index,
                    "expected_rules_sha256": rules_sha,
                    "payload": action_payload,
                    "signature": env_sig,
                }
                env_bytes = json.dumps(envelope, separators=(",", ":")).encode("utf-8")
                hdrs = _signed_headers(session_id, session_key, "POST", "/api/v1/actions", server_time, env_bytes)
                status, _, act_body = _http_request(
                    base_url, "POST", "/api/v1/actions", body=env_bytes, headers=hdrs, timeout=timeout,
                )
                act_json: dict[str, Any] = {}
                try:
                    act_json = json.loads(act_body.decode("utf-8"))
                except Exception:
                    pass
                checks.append({
                    "name": "signed_action_set_today_limit",
                    "ok": status in (200, 202) and bool(act_json.get("ok")),
                    "detail": {
                        "status": status,
                        "action_status": act_json.get("status"),
                        "request_id": req_id,
                    },
                })

    # 9. Sequential health smoke test
    if seq_count > 0:
        t0 = time.monotonic()
        ok_count = 0
        statuses: list[int] = []
        for _ in range(seq_count):
            code, _, _ = _http_request(base_url, "GET", "/api/v1/health", timeout=timeout)
            statuses.append(code)
            if code == 200:
                ok_count += 1
        elapsed = round(time.monotonic() - t0, 3)
        checks.append({
            "name": "sequential_health_smoke",
            "ok": ok_count == seq_count,
            "detail": {
                "total": seq_count,
                "ok": ok_count,
                "elapsed_s": elapsed,
            },
        })

    all_ok = all(bool(item.get("ok")) for item in checks)
    report: dict[str, Any] = {
        "schema_version": REPORT_SCHEMA_VERSION,
        "qualified": False,
        "host": host,
        "port": port,
        "checked_at_unix": int(time.time()),
        "status": "PASS" if all_ok else "FAIL",
        "release_ids": release_ids,
        "runtime_meta": meta,
        "checks": checks,
        "redaction_clean": True,
    }
    leaks = scan_for_secrets(report, forbidden)
    if leaks:
        report["redaction_clean"] = False
        report["status"] = "FAIL"
        report["redaction_issues"] = leaks
    return report


def verify_report(report_path: Path) -> dict[str, Any]:
    raw = report_path.read_bytes()
    data = json.loads(raw.decode("utf-8"))
    errors: list[str] = []
    if not isinstance(data, dict):
        errors.append("report_not_object")
    else:
        for key in REQUIRED_REPORT_KEYS:
            if key not in data:
                errors.append(f"missing_key:{key}")
        if data.get("schema_version") != REPORT_SCHEMA_VERSION:
            errors.append("bad_schema_version")
        if data.get("qualified") is not False:
            errors.append("qualified_must_be_false")
        if data.get("redaction_clean") is not True:
            errors.append("redaction_not_clean")
        checks = data.get("checks")
        if not isinstance(checks, list) or not checks:
            errors.append("empty_checks")
        else:
            for item in checks:
                if not isinstance(item, dict) or "name" not in item or type(item.get("ok")) is not bool:
                    errors.append("invalid_check_item")
                elif not item["ok"]:
                    errors.append(f"check_failed:{item['name']}")
        if scan_for_secrets(data, []):
            errors.append("sensitive_key_detected")
    result = {
        "report_path": str(report_path),
        "report_sha256": sha256_hex(raw),
        "check_count": len(data.get("checks", [])) if isinstance(data, dict) and isinstance(data.get("checks"), list) else 0,
        "qualified": False,
        "status": "PASS" if not errors and data.get("status") == "PASS" else "FAIL",
        "errors": errors,
    }
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="PlayWise LAN Remote Control (BD2301) E2E tool")
    sub = parser.add_subparsers(dest="cmd", required=True)

    run_p = sub.add_parser("run", help="run E2E checks against a Switch or mock server")
    run_p.add_argument("--host", required=True)
    run_p.add_argument("--port", type=int, default=None)
    run_p.add_argument("--ftp-port", type=int, default=21)
    run_p.add_argument("--pin-env", default="", help="environment variable holding authorized parent PIN")
    run_p.add_argument("--skip-ftp", action="store_true")
    run_p.add_argument("--skip-bad-pin", action="store_true")
    run_p.add_argument("--write-check", action="store_true")
    run_p.add_argument("--min-stale-s", type=int, default=0)
    run_p.add_argument("--seq-count", type=int, default=20)
    run_p.add_argument("--timeout", type=float, default=8.0)
    run_p.add_argument("--out", type=Path, required=True)

    ver_p = sub.add_parser("verify", help="offline verify a generated lan-e2e-report.json")
    ver_p.add_argument("--report", type=Path, required=True)

    args = parser.parse_args(argv)
    if args.cmd == "run":
        pin = ""
        if args.pin_env:
            if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", args.pin_env):
                print("Invalid --pin-env variable name", file=sys.stderr)
                return 2
            pin = os.environ.get(args.pin_env, "")
            if not pin:
                print(f"Environment variable {args.pin_env} is empty", file=sys.stderr)
                return 2
        out_dir: Path = args.out
        out_dir.mkdir(parents=True, exist_ok=True)
        report = run_e2e(
            host=args.host,
            http_port=args.port,
            ftp_port=args.ftp_port,
            pin=pin,
            skip_ftp=args.skip_ftp,
            skip_bad_pin=args.skip_bad_pin,
            write_check=args.write_check,
            min_stale_s=args.min_stale_s,
            seq_count=args.seq_count,
            timeout=args.timeout,
        )
        report_path = out_dir / "lan-e2e-report.json"
        report_path.write_text(
            json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
        print(json.dumps({
            "report": str(report_path),
            "status": report["status"],
            "checks": len(report["checks"]),
            "failed": [c["name"] for c in report["checks"] if not c["ok"]],
            "qualified": False,
        }, ensure_ascii=False))
        return 0 if report["status"] == "PASS" else 1

    res = verify_report(args.report)
    print(json.dumps(res, ensure_ascii=False, sort_keys=True))
    return 0 if res["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
