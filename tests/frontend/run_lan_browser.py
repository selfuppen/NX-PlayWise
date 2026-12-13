#!/usr/bin/env python3
"""Optional browser regressions against isolated loopback LAN servers."""
from __future__ import annotations

import argparse
from contextlib import ExitStack
from datetime import datetime, timezone
import json
from pathlib import Path, PurePosixPath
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
        for scenario in SCENARIOS if scenarios is None else scenarios:
            preview = Preview("normal" if scenario == "rotated" else scenario, page)
            server = stack.enter_context(PreviewServer(("127.0.0.1", 0), preview))
            worker = Thread(target=server.serve_forever, args=(0.05,))
            worker.start()
            stack.callback(worker.join)
            stack.callback(server.shutdown)
            fragment = urlencode({"device_id": DEVICE, "remote_secret": preview.secret})
            links[scenario] = f"http://127.0.0.1:{server.server_port}/#{fragment}"

        # Keep ephemeral pairing links out of command lines and test output.
        payload = {"suite": suite, "links": links, "device": DEVICE}
        return subprocess.run(command, input=json.dumps(payload).encode("utf-8"), timeout=120).returncode


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("node_modules", nargs="?", type=Path, help="directory containing Playwright")
    parser.add_argument("--suite", choices=(*SUITE_SCENARIOS, "c-host"), default="smoke")
    ssh = parser.add_argument_group("c-host loopback SSH (default on Windows)")
    ssh.add_argument("--ssh", action="store_true", help="use devkitPro SSH on POSIX too")
    ssh.add_argument("--port", type=int, default=1888, help="loopback devkitPro SSH port")
    ssh.add_argument("--user", default="root", help="devkitPro SSH user")
    ssh.add_argument("--container-path", type=PurePosixPath, default=PurePosixPath("/ws/playwise"),
                     help="absolute path to the repository in devkitPro")
    ssh.add_argument("--identity", type=Path, help="existing private key for batch SSH authentication")
    args = parser.parse_args()
    command = ["node", str(Path(__file__).with_name("lan_browser.mjs"))]
    if args.node_modules:
        command.append(str(args.node_modules.resolve()))
    if args.suite == "c-host":
        from lan import c_host

        if not 0 < args.port <= 65535 or not args.container_path.is_absolute():
            parser.error("c-host SSH requires a valid port and an absolute container path")
        try:
            return c_host.run(command, args)
        except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
            print(error, file=sys.stderr)
            return 1
    return run_preview(command, args.suite)


if __name__ == "__main__":
    raise SystemExit(main())
