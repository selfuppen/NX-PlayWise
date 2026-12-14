"""Serve a temporary C Host fixture and check the browser's requests on disk."""
from __future__ import annotations

import argparse
from hashlib import sha256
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
    ACTIVE_EYE_BREAK_ID, Client, DAY, DEVICE, NOW, REMOTE_SECRET, WEEK, receipt, running_server, seed,
    seed_active_eye_care_rest,
)
from tools.build.build_lan_web import build_bundle


HOST_SERVER = ROOT / "build" / "host" / "net_companion_host_server"
LEASE_SECONDS = 150
PASS = "PASS C Host browser pairing, rejected add, successful add, weekly form save and disk receipts"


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


def read_evidence(data: bytes) -> tuple[list[str], str, str]:
    report = json.loads(data)
    assert isinstance(report, dict) and set(report) == {"request_ids", "rules_before", "rules_after"}
    ids = report["request_ids"]
    assert isinstance(ids, list) and len(ids) == 4, "Expected four browser request IDs"
    assert all(isinstance(item, str) and re.fullmatch(r"lan-[0-9a-f]{32}", item) for item in ids), (
        "Invalid browser request ID"
    )
    assert len(set(ids)) == len(ids), "Browser reused a request ID"
    before, after = report["rules_before"], report["rules_after"]
    assert all(isinstance(item, str) and re.fullmatch(r"[0-9a-f]{64}", item) for item in (before, after))
    assert before != after, "The reloaded browser reported an unchanged rules digest"
    return ids, before, after


def check_disk(root: Path, evidence: bytes, original_history: bytes, prior_rules: bytes) -> None:
    ids, browser_before, browser_after = read_evidence(evidence)
    week = [*WEEK[:2], {"mode": "limit", "minutes": 105}, *WEEK[3:]]
    for request_id, (kind, payload, status) in zip(ids, (
        ("add_today_minutes", {"minutes": 15}, "error"),
        ("skip_eye_care_break", {"break_id": ACTIVE_EYE_BREAK_ID}, "ok"),
        ("add_today_minutes", {"minutes": 15}, "ok"),
        ("set_weekly_template", {"days": week}, "ok"),
    ), strict=True):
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
        elif kind == "set_weekly_template":
            assert request["expected_rules_sha256"] == browser_before == sha256(prior_rules).hexdigest()

    saved = (root / "rules.json").read_bytes()
    assert json.loads(prior_rules)["week"] == WEEK
    assert json.loads(saved)["week"] == week
    assert sha256(saved).hexdigest() == browser_after

    history = (root / "activity" / "history.jsonl").read_bytes()
    assert history.startswith(original_history), "Existing activity changed"
    additions = [json.loads(line) for line in history[len(original_history):].splitlines()]
    adds = [event for event in additions if event["action"] == "today_add"]
    assert len(adds) == 1, "Expected exactly one new add in the activity history"
    added = adds[0]
    assert (added["day_index"], added["occurred_at"], added["minutes"], added["effective_minutes"]) == (
        DAY, NOW, 15, 15,
    )
    assert sum(event["action"] == "weekly_update" for event in additions) == 1


def interrupted(signum: int, _frame: object) -> None:
    raise SystemExit(128 + signum)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()
    if not __debug__:
        raise RuntimeError("The C Host browser fixture requires Python assertions")
    if os.name != "posix":
        parser.error("The C Host fixture must run on POSIX")
    if not HOST_SERVER.is_file() or not os.access(HOST_SERVER, os.X_OK):
        print("MISSING_HOST", flush=True)
        parser.error("An existing executable C Host binary is required")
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
            for _ in range(2):
                command = read_command(deadline)
                if command is None:
                    return 0
                assert command == b"ARM", "Expected browser readiness before delaying a request"
                # Each initial dashboard submits status. Wait for it before deferring the browser action.
                prior_rules = (root / "rules.json").read_bytes()
                (root / ".test-defer-once").touch(exist_ok=False)
                print("ARMED", flush=True)
            report = read_command(deadline)
            if report is None:
                return 0
            check_disk(root, report, original_history, prior_rules)
    print(PASS, flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
