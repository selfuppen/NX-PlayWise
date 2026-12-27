#!/usr/bin/env python3
"""Optional browser regressions against isolated loopback LAN servers."""
from __future__ import annotations

import argparse
from contextlib import ExitStack
from dataclasses import asdict, dataclass
from datetime import datetime, timezone
import json
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
from threading import Thread
import time
from types import SimpleNamespace
from unittest.mock import patch
from urllib.parse import urlencode


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

SUITE_SCENARIOS = {
    "smoke": None,  # All preview scenarios.
    "faults": ("normal", "rotated"),
    "concurrency": ("normal",),
    "visual": ("normal",),
    "rules": ("normal",),
}
SUITES = (*SUITE_SCENARIOS, "c-host")
ERRORS = {
    "node_missing": "Node.js is required on PATH",
    "playwright_unavailable": "Playwright is required; pass its node_modules directory if needed",
    "chrome_unavailable": "Headless Google Chrome is required and must be launchable by Playwright",
    "browser_check_failed": "The browser prerequisite check failed",
    "c_host_unavailable": "C Host requires an existing executable Host binary, plus loopback batch SSH when selected",
    "runner_error": "The suite runner could not complete",
    "timeout": "The suite timed out",
    "suite_failed": "The suite reported a failure",
    "browser_prerequisite_failed": "A browser prerequisite failed",
    "previous_suite_failed": "An earlier selected suite failed",
}


@dataclass(frozen=True)
class Result:
    status: str
    duration_seconds: float
    exit_code: int | None = None
    reason: str | None = None


def selected_suites(choices: list[str] | None) -> list[str]:
    return list(dict.fromkeys(name for choice in choices or ["smoke"]
                              for name in (SUITES if choice == "all" else (choice,))))


def check_browser(command: list[str]) -> str | None:
    if shutil.which(command[0]) is None:
        return "node_missing"
    try:
        check = subprocess.run([*command, "--check-browser"], stdin=subprocess.DEVNULL,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return "browser_check_failed"
    return {0: None, 2: "playwright_unavailable", 3: "chrome_unavailable"}.get(
        check.returncode, "browser_check_failed")


def run_preview(command: list[str], suite: str) -> int:
    from tools.build.build_lan_web import build_bundle
    from tools.build.lan_preview import DEVICE, SCENARIOS, Preview, PreviewServer

    _, page = build_bundle()
    scenarios = SUITE_SCENARIOS[suite]
    links: dict[str, str] = {}
    # Fix the preview's calendar and instance IDs while allowing receipt polling to advance.
    now = datetime(2026, 10, 20, 12, tzinfo=timezone.utc).timestamp()
    clock = SimpleNamespace(time=lambda: now, monotonic=time.monotonic)
    with ExitStack() as stack:
        stack.enter_context(patch("tools.build.lan_preview.time", clock))
        names = (*SCENARIOS, "extended") if suite == "smoke" else (("normal", "normal_1280") if suite == "visual" else scenarios)
        for scenario in names:
            preview = Preview("normal" if scenario in ("rotated", "extended", "normal_1280") else scenario, page)
            server = stack.enter_context(PreviewServer(("127.0.0.1", 0), preview))
            worker = Thread(target=server.serve_forever, args=(0.05,))
            worker.start()
            stack.callback(worker.join)
            stack.callback(server.shutdown)
            fragment = urlencode({"device_id": DEVICE, "remote_secret": preview.secret})
            links[scenario] = f"http://127.0.0.1:{server.server_port}/#{fragment}"

        # Keep ephemeral pairing links out of command lines and test output.
        payload = {"suite": suite, "links": links, "device": DEVICE}
        browser = [*command, "--visual"] if suite == "visual" else command
        return subprocess.run(browser, input=json.dumps(payload).encode("utf-8"), timeout=120).returncode


def run_c_host(command: list[str], args: argparse.Namespace) -> int:
    from lan import c_host

    return c_host.run(command, args)


def run_suite(command: list[str], suite: str, args: argparse.Namespace) -> Result:
    start = time.monotonic()
    exit_code = None
    reason = None
    try:
        exit_code = run_c_host(command, args) if suite == "c-host" else run_preview(command, suite)
        if exit_code != 0:
            reason = "suite_failed"
    except FileNotFoundError:
        reason = "c_host_unavailable" if suite == "c-host" else "runner_error"
    except (subprocess.TimeoutExpired, TimeoutError):
        reason = "timeout"
    except (OSError, RuntimeError, ValueError):
        reason = "runner_error"
    return Result("failed" if reason else "passed", round(time.monotonic() - start, 3), exit_code, reason)


def run_selected(command: list[str], suites: list[str], args: argparse.Namespace) -> dict:
    start = time.monotonic()
    prerequisite = check_browser(command)
    browser_check = Result("failed" if prerequisite else "passed", round(time.monotonic() - start, 3),
                           reason=prerequisite)
    if prerequisite:
        print(ERRORS[prerequisite], file=sys.stderr, flush=True)

    results = []
    blocked = "browser_prerequisite_failed" if prerequisite else None
    for suite in suites:
        if blocked:
            result = Result("blocked", 0.0, reason=blocked)
        else:
            print(f"Running {suite}", flush=True)
            result = run_suite(command, suite, args)
            if result.status == "failed":
                blocked = "previous_suite_failed"
        results.append({"suite": suite, **asdict(result)})
        detail = f" - {ERRORS[result.reason]}" if result.reason else ""
        print(f"{suite}: {result.status} ({result.duration_seconds:.3f}s){detail}", flush=True)

    return {
        "schema_version": 1,
        "status": "failed" if blocked else "passed",
        "duration_seconds": round(time.monotonic() - start, 3),
        "browser_check": asdict(browser_check),
        "suites": results,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("node_modules", nargs="?", type=Path, help="directory containing Playwright")
    parser.add_argument("--suite", choices=(*SUITES, "all"), action="append",
                        help="select a suite (repeatable; default: smoke), or all six with all")
    parser.add_argument("--report", type=Path, help="create a redacted JSON result at this path")
    ssh = parser.add_argument_group("c-host loopback SSH (default on Windows)")
    ssh.add_argument("--ssh", action="store_true", help="use devkitPro SSH on POSIX too")
    ssh.add_argument("--port", type=int, default=1888, help="loopback devkitPro SSH port")
    ssh.add_argument("--user", default="root", help="devkitPro SSH user")
    ssh.add_argument("--container-path", type=PurePosixPath, default=PurePosixPath("/ws/playwise"),
                     help="absolute path to the repository in devkitPro")
    ssh.add_argument("--identity", type=Path, help="existing private key for batch SSH authentication")
    args = parser.parse_intermixed_args(argv)
    suites = selected_suites(args.suite)
    if "c-host" in suites and (not 0 < args.port <= 65535 or not args.container_path.is_absolute()):
        parser.error("c-host SSH requires a valid port and an absolute container path")
    command = ["node", str(Path(__file__).with_name("lan_browser.mjs"))]
    if args.node_modules:
        command.append(str(args.node_modules.resolve()))

    if args.report is None:
        report = run_selected(command, suites, args)
    else:
        try:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            with args.report.open("x", encoding="utf-8") as stream:
                report = run_selected(command, suites, args)
                stream.write(json.dumps(report, indent=2) + "\n")
        except FileExistsError:
            print("The browser JSON report must be a new file", file=sys.stderr)
            return 1
        except OSError:
            print("Could not write the browser JSON report", file=sys.stderr)
            return 1
    return 0 if report["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
