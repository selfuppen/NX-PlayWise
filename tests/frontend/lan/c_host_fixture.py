"""Serve a temporary C Host fixture and check the browser's requests on disk."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import select
import signal
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "tests" / "net_companion"))

from run_e2e import (
    ACTIVE_EYE_BREAK_ID, Client, DAY, DEVICE, NOW, REMOTE_SECRET, receipt, running_server, seed,
    seed_active_eye_care_rest,
)
from tools.build.build_lan_web import build_bundle


HOST_SERVER = ROOT / "build" / "host" / "net_companion_host_server"
LEASE_SECONDS = 150
PASS = "PASS C Host browser pairing, rejected add, successful add and disk receipts"


def read_command(deadline: float) -> bytes | None:
    # A closed launcher pipe cancels the fixture, and a dead connection cannot hold it forever.
    data = bytearray()
    while b"\n" not in data and len(data) < 512:
        readable, _, _ = select.select([sys.stdin], [], [], max(0, deadline - time.monotonic()))
        if not readable:
            raise TimeoutError("C Host browser fixture lease expired")
        chunk = os.read(sys.stdin.fileno(), 512 - len(data))
        if not chunk:
            return None
        data.extend(chunk)
    assert data.endswith(b"\n"), "Incomplete C Host fixture command"
    return bytes(data).rstrip(b"\r\n")


def browser_ids(data: bytes) -> list[str]:
    ids = json.loads(data)
    assert isinstance(ids, list) and len(ids) == 3, "Expected three browser request IDs"
    assert all(isinstance(item, str) and re.fullmatch(r"lan-[0-9a-f]{32}", item) for item in ids), (
        "Invalid browser request ID"
    )
    assert len(set(ids)) == 3, "Browser reused a request ID"
    return ids


def check_disk(root: Path, ids: list[str], original_history: bytes) -> None:
    for request_id, (kind, payload, status) in zip(ids, (
        ("add_today_minutes", {"minutes": 15}, "error"),
        ("skip_eye_care_break", {"break_id": ACTIVE_EYE_BREAK_ID}, "ok"),
        ("add_today_minutes", {"minutes": 15}, "ok"),
    )):
        name = f"{request_id}.json"
        request = json.loads((root / "inbox" / "done" / name).read_bytes())
        result = json.loads((root / "results" / name).read_bytes())
        assert (request["request_id"], request["type"], request["payload"]) == (request_id, kind, payload)
        assert (result["request_id"], result["type"], result["status"]) == (request_id, kind, status)
        assert not any((root / "inbox" / queue / name).exists() for queue in ("pending", "processing"))
        if status == "error":
            assert (result["error"]["code"], result["error"]["reason"]) == (324, "eye_care_active")
        elif kind == "add_today_minutes":
            assert result["state"]["remaining_minutes"] == 75

    history = (root / "activity" / "history.jsonl").read_bytes()
    assert history.startswith(original_history), "Existing activity changed"
    additions = [json.loads(line) for line in history[len(original_history):].splitlines()]
    adds = [event for event in additions if event["action"] == "today_add"]
    assert len(adds) == 1, "Expected exactly one new add in the activity history"
    added = adds[0]
    assert (added["day_index"], added["occurred_at"], added["minutes"], added["effective_minutes"]) == (
        DAY, NOW, 15, 15,
    )


def interrupted(signum: int, _frame: object) -> None:
    raise SystemExit(128 + signum)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()
    if not __debug__:
        raise RuntimeError("The C Host browser fixture requires Python assertions")
    if os.name != "posix":
        parser.error("The C Host fixture must run on POSIX")
    if not HOST_SERVER.is_file():
        parser.error(f"Existing Host binary required at {HOST_SERVER}")
    for signum in (signal.SIGHUP, signal.SIGTERM):
        signal.signal(signum, interrupted)
    with tempfile.TemporaryDirectory(prefix="playwise-lan-browser-") as directory:
        root = Path(directory)
        seed(root)
        seed_active_eye_care_rest(root)
        _, gzip_page = build_bundle()
        (root / "web" / "index.html.gz").write_bytes(gzip_page)
        original_history = (root / "activity" / "history.jsonl").read_bytes()
        with running_server(HOST_SERVER, root) as port:
            client = Client(port, root)
            client.handshake()
            receipt(client.action("browser-fixture-status", "status"), "browser-fixture-status", "status")
            print(f"READY {port}", flush=True)
            deadline = time.monotonic() + LEASE_SECONDS
            command = read_command(deadline)
            if command is None:
                return 0
            assert command == b"ARM", "Expected browser readiness before delaying a request"
            # The first dashboard also submits a status request. Arm only after it completes.
            (root / ".test-defer-once").touch(exist_ok=False)
            print("ARMED", flush=True)
            report = read_command(deadline)
            if report is None:
                return 0
            check_disk(root, browser_ids(report), original_history)
    print(PASS, flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
