#!/usr/bin/env python3
from __future__ import annotations

import json
from functools import partial
from pathlib import Path
import sys
import tempfile
from contextlib import contextmanager
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.device import auto_update as update
from tools.device import school_device_run as runner


class _FakeBot:
    def __init__(self, title_id: str) -> None:
        self.title_id = title_id

    def __enter__(self) -> _FakeBot:
        return self

    def __exit__(self, *_exc: object) -> None:
        pass

    def get_title_id(self) -> str:
        return self.title_id


class _FakeDevice:
    def __init__(self, *, title_id: str, files: dict[str, bytes], events: list[str]) -> None:
        self.title_id = title_id
        self.files = files
        self.events = events
        self.in_batch = False
        self.done_scans: list[tuple[bool, int]] = []
        self.done_names: list[str] = ["old-0.json"]

    def bot(self) -> _FakeBot:
        return _FakeBot(self.title_id)

    def read(self, path: str) -> bytes:
        return self.files[path]


class _FakeBatch:
    def __init__(self, _bot: object, out: Path, *, device: _FakeDevice, on_y: object, **_kwargs: object) -> None:
        self.out = out
        self.out.mkdir(parents=True, exist_ok=True)
        self.device = device
        self.on_y = on_y
        self.frames: list[str] = []

    def __enter__(self) -> _FakeBatch:
        self.device.in_batch = True
        self.device.events.append("batch_enter")
        return self

    def __exit__(self, *_exc: object) -> None:
        self.device.in_batch = False
        self.device.events.append("batch_exit")

    def capture(self, stage: str) -> Path:
        name = f"{len(self.frames):03d}-{stage}.jpg"
        self.frames.append(name)
        path = self.out / name
        path.write_bytes(b"fake-jpg")
        return path

    def hold(self, buttons: list[str], **_kwargs: object) -> None:
        self.device.events.append("hold:" + "+".join(buttons))
        if buttons == ["Y"]:
            self.on_y()


class _FakeSession:
    def __init__(self, device: _FakeDevice, out: Path) -> None:
        self.device = device
        self.out = out
        self.out.mkdir(parents=True, exist_ok=True)

    def guard(self) -> None:
        pass


def _run_overlay_case(*, receipt_status: str | None) -> tuple[dict, list[str], list[tuple[bool, int]]]:
    events: list[str] = []
    files: dict[str, bytes] = {}
    device = _FakeDevice(title_id="01001B90277BE000", files=files, events=events)

    def on_y() -> None:
        if receipt_status is None:
            return
        rid = "1000-0001"
        device.done_names.append(rid + ".json")
        files[runner.APP + "/inbox/done/" + rid + ".json"] = json.dumps(
            {"version": 1, "request_id": rid, "type": "status", "created_at": 100, "payload": {}}
        ).encode()
        files[runner.APP + "/results/" + rid + ".json"] = json.dumps(
            {"version": 1, "request_id": rid, "type": "status", "status": receipt_status}
        ).encode()

    def fake_names(dev: _FakeDevice, path: str, **_kwargs: object) -> list[str]:
        if path == runner.APP + "/inbox/done":
            events.append("scan_done:" + ("in_batch" if dev.in_batch else "outside_batch"))
            dev.done_scans.append((dev.in_batch, len(dev.done_names)))
            return list(dev.done_names)
        return []

    def fake_optional(dev: _FakeDevice, path: str) -> bytes | None:
        return dev.files.get(path)

    @contextmanager
    def fake_batch_factory(bot: object, out: Path, **kwargs: object):
        with _FakeBatch(bot, out, device=device, on_y=on_y, **kwargs) as batch:
            yield batch

    elapsed = 0.0

    def advance(seconds: float) -> None:
        nonlocal elapsed
        elapsed += seconds

    observe = partial(runner.observe_ui_receipts, clock=lambda: elapsed, sleep=advance)
    with tempfile.TemporaryDirectory() as tmp_dir:
        out = Path(tmp_dir) / "overlay-refresh"
        session = _FakeSession(device, out)
        with (
            patch.object(runner, "BoundedInputBatch", fake_batch_factory),
            patch.object(runner, "prepare_controller_connection", lambda _b: None),
            patch.object(runner, "observe_ui_receipts", observe),
            patch.object(update, "names", fake_names),
            patch.object(update, "optional", fake_optional),
        ):
            runner.overlay(session, "01001B90277BE000", "refresh")
        assert elapsed == 6 and len(device.done_scans) == 8, "the full receipt window must be observed"
        summary = json.loads((out / "refresh-summary.json").read_bytes())
        return summary, events, device.done_scans


def main() -> None:
    ok_summary, ok_events, ok_scans = _run_overlay_case(receipt_status="ok")
    assert ok_scans, "expected inbox/done scan"
    assert all(not in_batch for in_batch, _ in ok_scans), f"inbox/done scanned inside batch: {ok_scans}"
    assert ok_events[0] == "scan_done:outside_batch"
    assert ok_events.index("batch_exit") < ok_events.index("scan_done:outside_batch", 1)
    assert ok_summary["confirmed"] is True
    assert ok_summary["frame_stage"] == "playwise-after-status-receipt"
    assert ok_summary["frame_path"] == "001-playwise-after-y.jpg"
    assert ok_summary["request_id"] == "1000-0001"

    err_summary, _, err_scans = _run_overlay_case(receipt_status="error")
    assert all(not in_batch for in_batch, _ in err_scans)
    assert err_summary["confirmed"] is False
    assert err_summary["frame_stage"] == "playwise-refresh-unconfirmed"
    assert err_summary["request_id"] is None

    none_summary, _, none_scans = _run_overlay_case(receipt_status=None)
    assert all(not in_batch for in_batch, _ in none_scans)
    assert none_summary["confirmed"] is False
    assert none_summary["frame_stage"] == "playwise-refresh-unconfirmed"
    assert none_summary["request_id"] is None

    print("school_device_run overlay refresh regressions passed")


if __name__ == "__main__":
    main()
