#!/usr/bin/env python3
"""禁玩时段标准版真机批次。使用专用测试机与独立报告目录。"""
from __future__ import annotations

import argparse
from configparser import ConfigParser
from datetime import datetime, timezone
import html
import json
from pathlib import Path
import shutil
import sys
import time
import uuid

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.device import auto_update as update
from tools.device import pctl_standard_evidence as evidence
from tools.device.bounded_input_batch import BoundedInputBatch
from tools.device.input_connection import prepare_controller_connection
from tools.device.ui_receipt_observer import observe_ui_receipts
from tools.legacy.usage_probe import Device, dump
from tools.lab.lab_wire_client import bedtime_payload


APP = update.APP
PROTECTED = [APP + "/flags/disable.flag", APP + "/recovery/active/meta.json"]
REASONS = ("bedtime", "school", "eye_care", "dock", "daily_allowance")


def require(ok: object, message: str) -> None:
    if not ok:
        raise RuntimeError(message)


def write_new(path: Path, raw: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as stream:
        stream.write(raw)


class Session:
    def __init__(self, device: Device, out: Path, duration: int, current: dict | None = None,
                 health: dict | None = None) -> None:
        self.device = device
        self.out = out
        self.out.mkdir(parents=True, exist_ok=False)
        self.deadline = time.monotonic() + duration
        self.current = current or device.json(update.RUNTIME)
        self.unresolved = False
        update.identity(self.current)
        self.health = health or self.health_now()
        dump(out / "subject.json", {"runtime": self.current, "health": self.health, "duration_s": duration})

    def health_now(self) -> dict:
        return {name: update.names(self.device, "/atmosphere/" + name + "_reports", missing=True)
                for name in ("fatal", "crash")}

    def guard(self, *, active: bool = True, same_runtime: bool = True) -> None:
        require(time.monotonic() < self.deadline, "host deadline reached")
        require(self.health_now() == self.health, "fatal/crash listing changed")
        if same_runtime:
            require(self.device.json(update.RUNTIME) == self.current, "runtime changed")
        if active:
            require(self.device.json(APP + "/setup.json").get("phase") == "active", "setup is not active")
            require(all(update.optional(self.device, path) is None for path in PROTECTED), "protection or recovery active")

    def idle(self) -> None:
        require(all(not update.names(self.device, APP + "/inbox/" + name)
                    for name in ("pending", "processing")), "queue has unresolved requests")
        require(update.names(self.device, update.CONTENT + "/flags") == ["boot2.flag"] and
                self.device.read(update.FLAG) == b"", "unexpected boot flag state")
        require(set(update.names(self.device, APP + "/handover")) <= {"runtime-ready.json", "events"},
                "a handover is still in progress")

    def request(self, kind: str = "status", payload: dict | None = None, *, code: int = 0) -> dict:
        self.guard()
        request_id = uuid.uuid4().hex
        packet = {"version": 1, "request_id": request_id, "type": kind,
                  "created_at": int(time.time()), "payload": payload or {}}
        data = json.dumps(packet, separators=(",", ":")).encode()
        write_new(self.out / "requests" / (request_id + ".json"), data)
        print(f"submit {kind} {request_id}", flush=True)
        self.unresolved = True
        self.device.write(APP + "/inbox/pending/" + request_id + ".json", data)
        return self.receipt(request_id, kind, code=code, expected=data)

    def receipt(self, request_id: str, kind: str, *, code: int = 0, expected: bytes | None = None) -> dict:
        start = time.monotonic()
        while time.monotonic() - start < 18:
            self.guard(active=False)
            result = update.optional(self.device, APP + "/results/" + request_id + ".json")
            accepted = update.optional(self.device, APP + "/inbox/done/" + request_id + ".json") if result else None
            if accepted is not None:
                write_new(self.out / "receipts" / (request_id + "-request.json"), accepted)
                write_new(self.out / "receipts" / (request_id + "-result.json"), result)
                q, r = json.loads(accepted), json.loads(result)
                require(all((item.get("request_id"), item.get("type")) == (request_id, kind) for item in (q, r)),
                        "request/receipt identity mismatch")
                require(expected is None or q == json.loads(expected), "accepted payload mismatch")
                self.unresolved = False
                if code:
                    require(r["status"] == "error" and r["error"]["code"] == code, "unexpected rejection")
                else:
                    require(r["status"] == "ok", f"original request rejected: {kind} {r.get('error')}")
                return r
            time.sleep(.75)
        raise RuntimeError(f"original outcome unknown, do not replay: {request_id}")

    def picture(self, label: str) -> None:
        self.guard()
        path = self.out / "screens" / (label + ".jpg")
        try:
            self.device.screenshot(path)
        except (OSError, EOFError, RuntimeError) as exc:
            dump(path.with_suffix(".json"), {"label": label, "error": str(exc)})
        else:
            dump(path.with_suffix(".json"), {"label": label, "sha256": update.digest(path.read_bytes()),
                 "utc": datetime.now(timezone.utc).isoformat(), "boot_id": self.current["boot_id"]})


def usable(result: dict, *, old_candidate: bool = False) -> None:
    state = result["state"]
    reasons = state["restriction_reasons"]
    expected = set(REASONS) - ({"school"} if old_candidate and "school" not in reasons else set())
    require(expected <= reasons.keys() and all(reasons[name] is False for name in expected), "restriction still active")
    require(state["unrestricted_today"] == 1 and state["restricted_now"] == 0 and
            state["temporary_unlocked_available"] is True and state["temporary_unlocked"] is False,
            "unrestricted window with official lock intact is required")


def prepare_window(session: Session) -> None:
    session.guard()
    session.idle()
    write_new(session.out / "rules-before.json", session.device.read(APP + "/rules.json"))
    before = session.request()
    state = before["state"]
    require(state["restricted_now"] == 0 and state["temporary_unlocked_available"] is True and
            state["temporary_unlocked"] is False and not any(state["restriction_reasons"].values()),
            "console must initially be usable with official protection intact")
    require(state["clock"]["second_of_day"] < 86400 - 7200, "insufficient time until the device day changes")
    require(not state["bedtime"]["enabled"] and not state.get("school", {}).get("enabled") and
            not state["dock"]["force_docked"] and not state["dock"]["undocked_limit_enabled"],
            "bedtime, school, or dock policy requires an explicit preparation decision")
    if state["eye_care"]["enabled"]:
        rules = json.loads((session.out / "rules-before.json").read_bytes())
        session.request("set_eye_care_policy", {"enabled": False, "play_minutes": rules["eye_care_play_minutes"],
                        "rest_minutes": rules["eye_care_rest_minutes"]})
    if not state["unrestricted_today"]:
        session.request("disable_today_limit")
    after = session.request()
    usable(after, old_candidate=True)
    require(not after["state"]["eye_care"]["enabled"], "eye-care still enabled")
    dump(session.out / "ready.json", after)


def install(session: Session, package: Path, capture_plan: Path, home_review: Path | None = None) -> None:
    """Install in the verified manual hot-update profile, leaving confirmation to the operator."""
    session.guard()
    session.idle()
    device = session.device
    with device.bot() as bot:
        title = bot.get_title_id().upper()
        if title and home_review is not None:
            review = json.loads(home_review.read_bytes())
            picture = home_review.with_name(review["picture"])
            require(review["visible_page"] == "home_with_suspended_game" and
                    review["reported_game_id"] == title and review["runtime"] == session.current and
                    0 <= time.time() - picture.stat().st_mtime < 90 and
                    update.digest(picture.read_bytes()) == review["picture_sha256"],
                    "need a fresh reviewed HOME image for the suspended game and current backend")
            write_new(session.out / "home-review.json", home_review.read_bytes())
        else:
            require(title == "", "expected HOME before live install")
        require(bot.raw("isProgramRunning 0x4200000000BD2300", True) == "1", "source backend absent")
    manifest, files = update.package_files(package)
    capture = json.loads((capture_plan / "plan.json").read_bytes())
    config = (capture_plan / "usage-evidence.json").read_bytes()
    package_hash = update.digest(package.read_bytes())
    update.validate_capture_material(manifest, files, capture, config, package_hash, 600)
    require(manifest["build"]["source_dirty"] is False and
            manifest["release_id"] != session.current["release_id"], "expected different clean candidate")
    original = device.json(APP + "/package-artifacts.json")
    require(original["release_id"] == device.json(APP + "/build.json")["release_id"] ==
            session.current["release_id"], "source installation/runtime mismatch")
    for path in (*("/" + name for name in files), update.CAPTURE_CONFIG, update.CAPTURE_RESTART):
        require(all(update.optional(device, path + suffix) is None for suffix in (".tmp", ".previous")),
                f"unresolved temporary path: {path}")
    require(all(update.optional(device, path) is None for path in (update.CAPTURE_CONFIG, update.CAPTURE_RESTART)),
            "unowned capture configuration or restart intent")
    before = {}
    for name in files:
        raw = update.optional(device, "/" + name)
        if raw is not None:
            write_new(session.out / "before" / name, raw)
            before[name] = {"sha256": update.digest(raw), "size": len(raw)}
        else:
            before[name] = None
    require(all(before[name] == original["artifacts"][name] for name in update.COMPONENTS), "original components differ")
    usable(session.request(), old_candidate=True)
    write_new(session.out / "before-rules.json", device.read(APP + "/rules.json"))
    shutil.copyfile(package, session.out / "candidate.zip")
    require(update.digest((session.out / "candidate.zip").read_bytes()) == package_hash, "frozen package changed")
    dump(session.out / "install-plan.json", {"release_id": manifest["release_id"], "package_sha256": package_hash,
         "capture": capture["config"], "before_sha256": before,
         "prior_events": update.names(device, update.EVENTS, missing=True)})
    write_new(session.out / "capture-config.json", config)
    order = [name for name in sorted(files) if name != "switch/playwise/build.json"]
    changes = [("/" + name, files[name]) for name in order]
    changes += [(update.CAPTURE_CONFIG, config), (APP + "/build.json", files["switch/playwise/build.json"])]
    for index, (path, data) in enumerate(changes):
        session.guard()
        write_new(session.out / "install" / f"{index:02d}-intent.json",
                  json.dumps({"path": path, "sha256": update.digest(data)}).encode())
        device.write(path, data)
        require(device.read(path) == data, f"install readback differs: {path}")
        print(f"readback {path}", flush=True)
    dump(session.out / "ready-for-confirmation.json", {"release_id": manifest["release_id"], "count": len(changes)})


def activate_check(session: Session, install_dir: Path, capture_dir: Path) -> None:
    device = session.device
    before = json.loads((install_dir / "subject.json").read_bytes())
    plan = json.loads((install_dir / "install-plan.json").read_bytes())
    session.guard()
    session.idle()
    require(session.health == before["health"], "new crash/fatal since activation started")
    require(session.current["release_id"] == plan["release_id"] and
            session.current["boot_id"] != before["runtime"]["boot_id"], "candidate not running in a fresh boot")
    require(device.read(update.CAPTURE_CONFIG) == (install_dir / "capture-config.json").read_bytes(), "capture config changed")
    installed = install_dir / "candidate.zip"
    require(update.digest(installed.read_bytes()) == plan["package_sha256"], "frozen package changed")
    _, files = update.package_files(installed)
    require(all(device.read("/" + name) == raw for name, raw in files.items()), "installed bytes differ")
    fresh = set(update.names(device, update.EVENTS)) - set(plan["prior_events"])
    require(len(fresh) == 1, "expected a unique new handover event chain")
    name = fresh.pop()
    raw = device.read(update.EVENTS + "/" + name)
    write_new(session.out / name, raw)
    rows = [json.loads(row) for row in raw.splitlines()]
    require(raw.endswith(b"\n") and rows[-1]["event"] == "status_submitted", "handover chain incomplete")
    request_id = rows[-1]["request_id"]
    handover_status = session.receipt(request_id, "status")
    accepted = json.loads((session.out / "receipts" / (request_id + "-request.json")).read_bytes())
    update.update_recovery_target(source=before["runtime"], target_release_id=plan["release_id"], current=session.current,
                                  event_snapshots={name: raw}, accepted=accepted, result=handover_status)
    require(device.read(APP + "/rules.json") == (install_dir / "before-rules.json").read_bytes(), "rules changed across update")
    capture_plan = json.loads((capture_dir / "plan.json").read_bytes())
    snapshots = evidence.collect(device, capture_dir, capture_plan)
    require(len(snapshots) == 1, "capture stream missing or not unique")
    raw_audit = evidence.audit(snapshots[0].read_bytes(), capture_plan["config"])
    require(raw_audit["start"]["boot_id"] == session.current["boot_id"] and raw_audit["samples"] and
            not raw_audit["invalid_sample_lines"] and not raw_audit["stop_record_present"],
            "fresh capture samples for the new boot are required")
    ready = session.request()
    usable(ready)
    dump(session.out / "ready.json", ready)


def overlay(session: Session, game: str, action: str) -> None:
    """Open from the game, or refresh a visually confirmed open PlayWise panel."""
    session.guard()
    device = session.device
    done = APP + "/inbox/done"
    with device.bot() as bot:
        require(len(game) == 16 and bot.get_title_id().upper() == game.upper(), "unexpected game foreground")
        buttons = []
        if action == "open":
            config = ConfigParser(interpolation=None, strict=False)
            config.read_string(device.read("/config/ultrahand/overlays.ini").decode())
            buttons = [token.strip().upper() for token in config.get("playwise.ovl", "key_combo").split("+")]
            require(len(buttons) >= 2, "invalid PlayWise shortcut")
        dump(session.out / "navigation.json", {"action": action, "foreground": game, "shortcut": buttons})
        before_names = set(update.names(device, done)) if action in ("refresh", "refresh-close") else set()
        with BoundedInputBatch(bot, session.out / "input", health=session.guard, duration_s=40,
                               max_actions=2 if action == "refresh-close" else 1) as batch:
            batch.capture("before-" + action)
            prepare_controller_connection(batch)
            if action == "open":
                batch.hold(buttons, hold_ms=270, settle_s=1.6)
                batch.capture("after-open")
                return
            batch.hold(["Y"], settle_s=2.0)
            after_y = batch.capture("playwise-after-y")
            if action == "refresh-close":
                batch.hold(["B"], hold_ms=70, settle_s=.7)
                batch.capture("after-refresh-close")
    observed = observe_ui_receipts(session.out / "refresh-receipts", before_names=before_names,
        list_done=lambda: update.names(device, done), read_request=lambda name: device.read(done + "/" + name),
        read_result=lambda rid: update.optional(device, APP + "/results/" + rid + ".json"),
        health=session.guard, duration_s=6)
    confirmed = (len(observed["records"]) == observed["matching_ok_count"] == 1 and
                 not observed["pending_request_ids"] and not observed["rejected_count"] and
                 not observed["unexpected_type_count"])
    ok_records = [item["request_id"] for item in observed["records"] if item["status"] == "ok"]
    dump(session.out / "refresh-summary.json", {
        "confirmed": confirmed,
        "frame_stage": "playwise-after-status-receipt" if confirmed else "playwise-refresh-unconfirmed",
        "frame_path": after_y.name,
        "request_id": ok_records[0] if confirmed else None,
        "observed": observed,
    })


def offline_report(root: Path) -> dict:
    """Join saved reports and samples, with no console connection."""
    capture = json.loads((root / "capture" / "plan.json").read_bytes())["config"]
    stop = root / "closeout"
    subject = json.loads((stop / "subject.json").read_bytes())["runtime"]
    pulls = [(item["host_monotonic_ns"], (stop / item["path"]).read_bytes())
             for item in json.loads((stop / "final-pulls.json").read_bytes())]
    proof = update.capture_stop_proof(config=capture, target=subject, pulls=pulls)
    require(proof == json.loads((stop / "stop-proof.json").read_bytes()), "closeout proof differs after readback")
    final = evidence.audit(pulls[-1][1], capture)
    final_samples = {item["line"]: item["raw"] for item in final["samples"]}
    marks = {}
    for phase in ("scenarios", "primary-close", "concurrent", "eye-care", "eye-care-repeat", "eye-care-verified"):
        base = root / phase
        if not (base / "checkpoints.json").exists():
            continue
        for item in json.loads((base / "checkpoints.json").read_bytes()):
            name = item["name"]
            if phase in ("eye-care-repeat", "eye-care-verified"):
                name += "-" + phase.removeprefix("eye-care-")
            require(name not in marks, "duplicate named checkpoint")
            packet = base / "receipts" / item["receipt_id"]
            request = json.loads(packet.with_name(packet.name + "-request.json").read_bytes())
            receipt = json.loads(packet.with_name(packet.name + "-result.json").read_bytes())
            require(all((r["request_id"], r["type"]) == (item["receipt_id"], "status") for r in (request, receipt)) and
                    receipt["status"] == "ok", "status receipt identity differs")
            state = receipt["state"]
            require(sorted(name for name in REASONS if state["restriction_reasons"][name] is True) == item["reasons"] and
                    bool(state["restricted_now"]) is item["restricted"], "checkpoint policy differs")
            snapshot = (base / "raw" / (item["raw_sha256"] + ".jsonl")).read_bytes()
            require(update.digest(snapshot) == item["raw_sha256"], "checkpoint raw hash differs")
            sample = json.loads(snapshot.splitlines()[item["raw_line"] - 1])
            require(sample == final_samples[item["raw_line"]] and sample["restricted"] is item["restricted"] and
                    sample["day_before"] == state["clock"]["day_index"] and evidence.raw_sample(sample),
                    "checkpoint sample differs from validated final raw")
            if item["school_window"] is not None:
                current = state["school"]["current"]
                require([current["start"], current["end"]] == item["school_window"], "different school instance")
            minutes = item["configured_minutes"]
            if minutes is not None:
                settings = bytes.fromhex(sample["settings_hex"])
                offset = 12 + 8 * ((sample["day_before"] + 3) % 7)
                require(settings[offset + 5] == 1 and int.from_bytes(settings[offset + 6:offset + 8], "little") == minutes and
                        state["forecast"][0]["minutes"] == minutes and int(sample["signed_remaining_ns"]) > 0 and
                        abs(int(sample["signed_remaining_ns"]) + int(sample["total_ns"]) - minutes * 60_000_000_000) <= 2_000_000_000,
                        "restored allowance differs in complete 0x44 or signed counters")
            marks[name] = {**item, "name": name}
    spans = {}
    for label, start, end in (
        ("adjacent_school", "04-clear-skip", "05-adjacent-school-window"),
        ("overlapping_bedtime_school", "07-bedtime-and-school", "09-bedtime-expiry-keeps-school"),
        ("last_natural_release", "09-bedtime-expiry-keeps-school", "10-school-expiry-latest-allowance"),
    ):
        if start not in marks or end not in marks:
            continue
        rows = [final_samples[line] for line in range(marks[start]["raw_line"], marks[end]["raw_line"] + 1)]
        require(len(rows) >= 2, "insufficient wire samples in natural transition")
        spans[label] = {"samples": len(rows), "first_sample_index": rows[0]["sample_index"],
                        "last_sample_index": rows[-1]["sample_index"],
                        "max_gap_ns": max(int(b["begin_ns"]) - int(a["begin_ns"]) for a, b in zip(rows, rows[1:])),
                        "restricted_all_samples": all(row["restricted"] for row in rows),
                        "distinct_settings": len({row["settings_hex"] for row in rows}),
                        "start_timer_calls_delta": int(rows[-1]["start_timer_calls"]) - int(rows[0]["start_timer_calls"])}
    for label, span in spans.items():
        observed = (not span["restricted_all_samples"] if label == "last_natural_release" else
                    span["restricted_all_samples"] and span["distinct_settings"] == 1)
        span["passed"] = observed and span["start_timer_calls_delta"] == 0 and span["max_gap_ns"] <= 12_000_000_000
    return {"schema_version": 1, "qualified": False, "runtime": subject, "capture": capture,
            "raw_sha256": final["raw_sha256"], "samples": len(final_samples), "points": list(marks.values()), "spans": spans}


def gallery(root: Path) -> str:
    frames = []
    for meta in sorted(root.glob("*/screens/*.json")):
        value = json.loads(meta.read_bytes())
        if "sha256" in value:
            frames.append((meta.with_suffix(".jpg"), value["label"], value["utc"], value["sha256"]))
    for summary in sorted(root.glob("overlay-*/input/summary.json")):
        for frame in json.loads(summary.read_bytes())["frames"]:
            frames.append((summary.parent / frame["path"], summary.parent.parent.name + " " + frame["stage"],
                           frame["host_utc"], frame["sha256"]))
    body = ["<!doctype html><meta charset=utf-8><title>禁玩时段真机画廊</title>",
            "<style>body{font:16px system-ui;max-width:1000px;margin:24px auto;padding:0 16px}"
            "img{display:block;width:100%;height:auto}figure{margin:24px 0}p{overflow-wrap:anywhere}</style>",
            "<h1>禁玩时段真机画廊</h1><p>请集中核对官方遮罩、PlayWise 原因和解除后的游戏画面。</p>"]
    for path, title, instant, digest in sorted(frames, key=lambda frame: frame[2]):
        require(update.digest(path.read_bytes()) == digest, "picture hash differs")
        href = html.escape(path.relative_to(root).as_posix())
        body.append(f'<figure><figcaption>{html.escape(title)} · {html.escape(instant)}</figcaption>'
                    f'<a href="{href}"><img src="{href}" loading="lazy"></a><p>SHA-256 {digest}</p></figure>')
    return "\n".join(body) + "\n"


def write_or_verify(path: Path, data: bytes) -> None:
    if not path.exists():
        write_new(path, data)
    require(path.read_bytes() == data, f"sealed report differs: {path.name}")


def seal(root: Path) -> None:
    report = offline_report(root)
    write_or_verify(root / "gallery.html", gallery(root).encode())
    index = {}
    for path in sorted(root.rglob("*")):
        if path.is_file() and path != root / "verification.json":
            index[path.relative_to(root).as_posix()] = {"size": path.stat().st_size, "sha256": update.digest(path.read_bytes())}
    report["attachments"] = index
    output = root / "verification.json"
    write_or_verify(output, (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode())
    readback = json.loads(output.read_bytes())
    require(readback == report and {k: v for k, v in readback.items() if k != "attachments"} == offline_report(root),
            "offline report changed on readback")
    print(json.dumps({"raw_sha256": report["raw_sha256"], "samples": report["samples"],
                      "checkpoints": len(report["points"]), "spans": report["spans"], "attachments": len(index)}, ensure_ascii=False))


def school_policy(day: int, mode: int, windows: list[list[int]], *, weekly: bool = False,
                  enabled: bool = True) -> dict:
    return {"school": {"enabled": enabled, "pause_on_holidays": True,
            "days": [windows if weekly and index == (day + 3) % 7 else [] for index in range(7)],
            "date": {"start": day, "end": day, "mode": mode, "windows": [] if weekly else windows}}}


def bedtime_today(day: int, until: int) -> dict:
    policy = bedtime_payload(1439, until)
    for window in policy["bedtime_days"]:
        window["enabled"] = False
    policy.update(bedtime_scheduled_present=True, bedtime_scheduled_start_day_index=day - 1,
                  bedtime_scheduled_end_day_index=day - 1, bedtime_scheduled_mode="custom",
                  bedtime_scheduled_enabled=True, bedtime_scheduled_start_minute=1439,
                  bedtime_scheduled_end_minute=until)
    return policy


class Scenarios:
    def __init__(self, session: Session, capture: Path, game: str) -> None:
        self.session, self.capture, self.game = session, capture, game.upper()
        self.device = session.device
        self.plan = json.loads((capture / "plan.json").read_bytes())
        self.config = self.plan["config"]
        self.path = APP + f'/support/usage-evidence-{self.config["run_id"]}-{session.current["boot_id"]}.jsonl'
        self.results = []
        self.day = None

    def raw(self) -> tuple[bytes, dict]:
        raw = self.device.read(self.path)
        fingerprint = update.digest(raw)
        path = self.session.out / "raw" / (fingerprint + ".jsonl")
        if not path.exists():
            write_new(path, raw)
        audit = evidence.audit(raw, self.config)
        require(audit["start"]["boot_id"] == self.session.current["boot_id"] and not audit["invalid_sample_lines"]
                and not audit["gaps"] and not audit["partial_tail_lines"], "invalid raw sample or identity")
        return raw, audit

    def status(self) -> dict:
        result = self.session.request()
        c = result["state"]["clock"]
        require(self.day in (None, c["day_index"]) and result["state"]["temporary_unlocked_available"] is True and
                result["state"]["temporary_unlocked"] is False, "device day or official unlock changed")
        self.day = c["day_index"]
        return result

    def checkpoint(self, name: str, reasons: set[str], *, wire: bool, minutes: int | None = None,
                   window: list[int] | None = None, photo: bool = False, until_minute: int | None = None,
                   timeout_s: int = 65) -> dict:
        until = time.monotonic() + timeout_s
        while time.monotonic() < until:
            result = self.status()
            state = result["state"]
            observed = {name for name in REASONS if state["restriction_reasons"][name] is True}
            clock = state["clock"]
            if until_minute is not None:
                require(clock["second_of_day"] < until_minute * 60, f"missed scheduled window: {name}")
            _, audit = self.raw()
            require(not audit["stop_record_present"], "capture stopped before checkpoint")
            anchor = clock["captured_at"]
            candidates = [row for row in audit["samples"] if row["raw"]["unix_before"] >= anchor - 2 and
                          row["raw"]["day_before"] == self.day and
                          row["raw"]["restricted"] is wire and row["raw"]["temporarily_unlocked"] is False]
            if observed == reasons and bool(state["restricted_now"]) is wire and candidates:
                sample = candidates[-1]
                if window is not None:
                    actual = state["school"]["current"]
                    require(actual is not None and [actual["start"], actual["end"]] == window, "wrong effective school window")
                if minutes is not None:
                    require(state["limited_today"] == 1 and state["forecast"][0]["minutes"] == minutes and
                            state["signed_remaining_ns_available"] is True and
                            int(sample["raw"]["signed_remaining_ns"]) > 0, "latest allowance was not restored")
                    require(abs(int(sample["raw"]["total_ns"]) + int(sample["raw"]["signed_remaining_ns"]) -
                                minutes * 60_000_000_000) <= 2_000_000_000, "1952/1454 do not match restored allowance")
                mark = {"name": name, "receipt_id": result["request_id"], "raw_sha256": audit["raw_sha256"],
                        "raw_line": sample["line"], "reasons": sorted(reasons), "restricted": wire,
                        "configured_minutes": minutes, "school_window": window}
                self.results.append(mark)
                dump(self.session.out / "checkpoints.json", self.results)
                print(f"PASS {name} {mark['receipt_id']}", flush=True)
                if photo:
                    self.session.picture(name)
                return result
            time.sleep(3)
        raise RuntimeError(f"condition not observed within {timeout_s} seconds: {name}")

    def wait_minute(self, minute: int) -> None:
        while True:
            self.session.guard()
            _, audit = self.raw()
            require(audit["samples"] and not audit["stop_record_present"], "capture unavailable during boundary")
            sample = audit["samples"][-1]["raw"]
            require(sample["day_before"] == self.day, "device date changed")
            second = (sample["unix_before"] + self.clock_offset) % 86400
            if second >= minute * 60:
                return
            time.sleep(min(5, max(1, minute * 60 - second)))

    def run(self) -> None:
        s = self.session
        s.guard()
        s.idle()
        with self.device.bot() as bot:
            require(len(self.game) == 16 and bot.get_title_id().upper() == self.game, "expected test game must be foreground")
        require(self.config["release_id"] == s.current["release_id"] and
                self.device.read(update.CAPTURE_CONFIG) == (self.capture / "usage-evidence.json").read_bytes(),
                "owned configuration and candidate required")
        rules_before = self.device.read(APP + "/rules.json")
        write_new(s.out / "rules-before.json", rules_before)
        baseline = self.status()
        usable(baseline)
        state = baseline["state"]
        require(state["bedtime"]["official_setting_confirmed"] and not state["bedtime"]["enabled"] and
                not state["school"]["enabled"] and not state["eye_care"]["enabled"] and
                not state["dock"]["force_docked"] and not state["dock"]["undocked_limit_enabled"],
                "start from confirmed official settings and inactive policies")
        _, initial_audit = self.raw()
        require(initial_audit["samples"] and not initial_audit["stop_record_present"], "baseline capture required")
        latest = initial_audit["samples"][-1]["raw"]
        require(int(latest["begin_ns"]) - int(initial_audit["start"]["started_ns"]) <
                (self.config["duration_s"] - 800) * 10**9, "less than 800 seconds of capture remain")
        clock = state["clock"]
        self.clock_offset = (clock["second_of_day"] - clock["captured_at"]) % 86400
        minute = clock["second_of_day"] // 60
        day = self.day
        require(30 < minute < 1420 and state["played_minutes_available"] and state["played_minutes"] <= 1320,
                "time room or reliable 1952 total missing")
        first_amount = max(60, state["played_minutes"] + 30)
        last_amount = first_amount + 15
        overlap_end, adjacent_end, both_end, school_end = minute + 3, minute + 5, minute + 8, minute + 9
        overlap = [minute, overlap_end]
        adjacent = [overlap_end, adjacent_end]
        second_overlap = [adjacent_end + 1, school_end]
        dump(s.out / "scenario-plan.json", {"day_index": day, "foreground": self.game,
             "weekly_window": overlap, "adjacent": adjacent, "second_overlap": second_overlap,
             "bedtime_end_minute": both_end, "start_minutes": first_amount, "restore_minutes": last_amount,
             "device_tod_offset_s": self.clock_offset})
        s.request("set_today_limit", {"minutes": first_amount})
        self.checkpoint("00-playable", set(), wire=False, minutes=first_amount, photo=True)
        policy = school_policy(day, 1, [overlap], weekly=True)
        s.request("set_school_policy", policy)
        self.checkpoint("01-date-pause", set(), wire=False)
        policy = school_policy(day, 2, [overlap, adjacent, second_overlap])
        s.request("set_school_policy", policy)
        current = self.checkpoint("02-date-replacement-restricts", {"school"}, wire=True, window=overlap,
                                  until_minute=overlap_end, photo=True)
        instance = {"window_instance_id": current["state"]["school"]["current"]["id"]}
        s.request("preview_offline_code", {"code": "00000000"}, code=331)
        s.request("skip_school", instance)
        self.checkpoint("03-skip-current", set(), wire=False, minutes=first_amount, until_minute=overlap_end)
        s.request("clear_school_skip", instance)
        self.checkpoint("04-clear-skip", {"school"}, wire=True, window=overlap, until_minute=overlap_end)
        self.wait_minute(overlap_end)
        self.checkpoint("05-adjacent-school-window", {"school"}, wire=True, window=adjacent,
                        until_minute=adjacent_end, photo=True)
        s.request("skip_school", instance, code=332)
        self.wait_minute(adjacent_end)
        self.checkpoint("06-adjacent-sequence-releases", set(), wire=False, minutes=first_amount, photo=True,
                        until_minute=second_overlap[0])
        s.request("set_bedtime_policy", bedtime_today(day, both_end))
        self.wait_minute(second_overlap[0])
        both = self.checkpoint("07-bedtime-and-school", {"school", "bedtime"}, wire=True, window=second_overlap,
                               photo=True, until_minute=both_end)
        next_instance = {"window_instance_id": both["state"]["school"]["current"]["id"]}
        s.request("skip_school", next_instance)
        self.checkpoint("08-skip-preserves-bedtime", {"bedtime"}, wire=True, photo=True, until_minute=both_end)
        s.request("clear_school_skip", next_instance)
        s.request("set_today_limit", {"minutes": last_amount})
        self.wait_minute(both_end)
        self.checkpoint("09-bedtime-expiry-keeps-school", {"school"}, wire=True, window=second_overlap,
                        until_minute=school_end, photo=True)
        self.wait_minute(school_end)
        self.checkpoint("10-school-expiry-latest-allowance", set(), wire=False, minutes=last_amount, photo=True)
        s.request("set_school_policy", school_policy(day, 0, [], enabled=False))
        s.request("disable_bedtime")
        self.checkpoint("11-finish-playable", set(), wire=False, minutes=last_amount)
        write_new(s.out / "rules-after.json", self.device.read(APP + "/rules.json"))
        s.idle()

    def stop(self) -> None:
        s = self.session
        s.guard()
        self.raw()
        source = update.CAPTURE_CONFIG
        target = APP + '/support/usage-evidence-' + self.config["run_id"] + '.closed.json'
        config_bytes = (self.capture / "usage-evidence.json").read_bytes()
        require(self.device.read(source) == config_bytes and update.optional(self.device, target) is None,
                "capture config is not the one owned by this run")
        dump(s.out / "closeout-intent.json", {"config_sha256": update.digest(config_bytes), "archived_path": target})
        with self.device.ftp() as ftp:
            ftp.rename(source, target)
        require(update.optional(self.device, source) is None and self.device.read(target) == config_bytes,
                "configuration archival unproved")
        deadline = time.monotonic() + 25
        while time.monotonic() < deadline:
            s.guard()
            _, audit = self.raw()
            if audit["stop_record_present"]:
                break
            time.sleep(2)
        else:
            raise RuntimeError("no standard terminal after config archival")
        pulls = []
        for index in range(3):
            s.guard()
            raw = self.device.read(self.path)
            tick = time.monotonic_ns()
            write_new(s.out / f"final-{index}.jsonl", raw)
            pulls.append((tick, raw))
            if index < 2:
                time.sleep(7.5)
        dump(s.out / "final-pulls.json", [{"host_monotonic_ns": tick, "path": f"final-{index}.jsonl"}
             for index, (tick, _) in enumerate(pulls)])
        dump(s.out / "stop-proof.json", update.capture_stop_proof(config=self.config, target=s.current, pulls=pulls))

    def finish_primary(self) -> None:
        """After an acknowledged cleanup rejection, disable the expired test policy."""
        s = self.session
        s.guard()
        s.idle()
        require(self.device.read(update.CAPTURE_CONFIG) == (self.capture / "usage-evidence.json").read_bytes(),
                "owned capture configuration required")
        before = self.status()["state"]
        require(before["bedtime"]["enabled"] and not before["bedtime"]["active"] and
                not before["school"]["enabled"] and not any(before["restriction_reasons"].values()) and
                before["restricted_now"] == 0 and before["limited_today"] == 1,
                "expected expired and inactive test bedtime policy")
        s.request("disable_bedtime")
        self.checkpoint("11-finish-playable", set(), wire=False, minutes=before["forecast"][0]["minutes"])
        write_new(s.out / "rules-after.json", self.device.read(APP + "/rules.json"))
        s.idle()

    def concurrent(self) -> None:
        s = self.session
        s.guard()
        s.idle()
        with self.device.bot() as bot:
            require(len(self.game) == 16 and bot.get_title_id().upper() == self.game, "test game must be foreground")
        require(self.device.read(update.CAPTURE_CONFIG) == (self.capture / "usage-evidence.json").read_bytes(),
                "owned capture configuration required")
        before = self.status()["state"]
        require(not any(before["restriction_reasons"].values()) and before["restricted_now"] == 0 and
                not before["school"]["enabled"] and not before["eye_care"]["enabled"] and not before["bedtime"]["enabled"] and
                before["dock"]["operation_mode"] == "undocked" and before["dock"]["force_docked"] is False and
                before["dock"]["undocked_limit_enabled"] is False and before["dock"]["dock_supported"] is True and
                before["played_minutes_available"] and before["played_minutes"] >= 2 and before["limited_today"] == 1,
                "concurrent test requires a playable handheld and reliable positive usage")
        _, audit = self.raw()
        require(audit["samples"] and not audit["stop_record_present"] and
                int(audit["samples"][-1]["raw"]["begin_ns"]) - int(audit["start"]["started_ns"]) <
                (self.config["duration_s"] - 420) * 10**9, "not enough capture time for concurrent test")
        minute = before["clock"]["second_of_day"] // 60
        require(minute < 1430, "not enough local-day room")
        allowance = before["forecast"][0]["minutes"]
        window = [minute, minute + 5]
        dock = {"force_docked": False, "undocked_limit_enabled": False,
                "undocked_daily_minutes": before["dock"]["undocked_daily_minutes"]}
        day = self.day
        dump(s.out / "scenario-plan.json", {"day_index": day, "school_window": window,
             "retained_allowance": allowance, "test_daily_minutes": 1, "dock": dock})
        restore = {}
        try:
            s.request("set_school_policy", school_policy(day, 2, [window]))
            restore["set_school_policy"] = school_policy(day, 0, [], enabled=False)
            current = self.checkpoint("20-school", {"school"}, wire=True, window=window, until_minute=window[1])
            instance = {"window_instance_id": current["state"]["school"]["current"]["id"]}
            s.request("set_today_limit", {"minutes": 1})
            restore["set_today_limit"] = {"minutes": allowance}
            self.checkpoint("21-school-and-daily", {"school", "daily_allowance"}, wire=True, until_minute=window[1])
            s.request("set_dock_policy", {**dock, "force_docked": True})
            restore["set_dock_policy"] = dock
            self.checkpoint("22-school-daily-tv-only", {"school", "daily_allowance", "dock"}, wire=True,
                            until_minute=window[1], photo=True)
            time.sleep(25)
            s.request("skip_school", instance)
            self.checkpoint("23-skip-school-keeps-daily-and-tv", {"daily_allowance", "dock"}, wire=True, photo=True)
            s.request("set_today_limit", restore["set_today_limit"])
            del restore["set_today_limit"]
            self.checkpoint("24-restore-quota-keeps-tv", {"dock"}, wire=True, photo=True)
            s.request("set_dock_policy", restore["set_dock_policy"])
            del restore["set_dock_policy"]
            self.checkpoint("25-disable-tv-clears-last-reason", set(), wire=False, minutes=allowance, photo=True)
            s.request("clear_school_skip", instance)
            self.checkpoint("26-clear-skip-restores-school", {"school"}, wire=True, until_minute=window[1])
        finally:
            if not s.unresolved:
                for kind in ("set_today_limit", "set_dock_policy", "set_school_policy"):
                    if kind in restore:
                        s.request(kind, restore[kind])
        self.checkpoint("27-finish-playable", set(), wire=False, minutes=allowance, photo=True)
        write_new(s.out / "rules-after.json", self.device.read(APP + "/rules.json"))
        s.idle()

    def eye_care(self) -> None:
        s = self.session
        s.guard()
        s.idle()
        with self.device.bot() as bot:
            require(len(self.game) == 16 and bot.get_title_id().upper() == self.game, "test game must be foreground")
        require(self.device.read(update.CAPTURE_CONFIG) == (self.capture / "usage-evidence.json").read_bytes(),
                "owned capture configuration required")
        before = self.status()["state"]
        require(not any(before["restriction_reasons"].values()) and before["restricted_now"] == 0 and
                not before["school"]["enabled"] and not before["eye_care"]["enabled"] and not before["bedtime"]["enabled"] and
                not before["dock"]["force_docked"] and not before["dock"]["undocked_limit_enabled"] and
                before["limited_today"] == 1, "eye-care test requires a playable game and inactive schedules")
        _, audit = self.raw()
        require(audit["samples"] and not audit["stop_record_present"] and
                int(audit["samples"][-1]["raw"]["begin_ns"]) - int(audit["start"]["started_ns"]) <
                (self.config["duration_s"] - 360) * 10**9, "not enough capture time for eye-care test")
        allowance = before["forecast"][0]["minutes"]
        original = {"enabled": False, "play_minutes": before["eye_care"]["play_minutes"],
                    "rest_minutes": before["eye_care"]["rest_minutes"]}
        eye_enabled = {"enabled": True, "play_minutes": 1, "rest_minutes": 3}
        school_set = eye_set = False
        try:
            s.request("set_eye_care_policy", eye_enabled)
            eye_set = True
            playing = self.checkpoint("30-eye-care-playing", set(), wire=False, minutes=allowance)
            require(playing["state"]["eye_care"]["phase"] == "playing", "eye-care playing phase missing")
            resting = self.checkpoint("31-eye-care-resting", {"eye_care"}, wire=True, photo=True, timeout_s=145)
            rest_state = resting["state"]["eye_care"]
            require(rest_state["phase"] == "resting" and rest_state["rest_remaining_seconds"] >= 60,
                    "no reliable live rest window")
            minute = resting["state"]["clock"]["second_of_day"] // 60
            require(minute < 1430, "not enough local-day room")
            window = [minute, minute + 4]
            dump(s.out / "scenario-plan.json", {"day_index": self.day, "school_window": window,
                 "eye_care": eye_enabled, "retained_allowance": allowance, "rest_receipt": resting["request_id"]})
            s.request("set_school_policy", school_policy(self.day, 2, [window]))
            school_set = True
            school = self.checkpoint("32-school-takes-over-eye-care", {"school"}, wire=True, window=window, photo=True)
            reset_eye = school["state"]["eye_care"]
            require(reset_eye["enabled"] and reset_eye["phase"] == "paused" and reset_eye["break_id"] == 0 and
                    reset_eye["rest_remaining_seconds"] == 0 and reset_eye["used_ns"] == "0" and
                    school["state"]["clock"]["captured_at"] - resting["state"]["clock"]["captured_at"] <
                    rest_state["rest_remaining_seconds"], "school did not reset a live eye-care rest")
            s.request("skip_school", {"window_instance_id": school["state"]["school"]["current"]["id"]})
            resumed = self.checkpoint("33-skip-school-after-eye-reset", set(), wire=False, minutes=allowance, photo=True)
            require(resumed["state"]["eye_care"]["phase"] == "playing" and resumed["state"]["eye_care"]["break_id"] == 0,
                    "eye-care did not resume a new playing cycle")
        finally:
            if not s.unresolved:
                if eye_set:
                    s.request("set_eye_care_policy", original)
                if school_set:
                    s.request("set_school_policy", school_policy(self.day, 0, [], enabled=False))
        self.checkpoint("34-finish-playable", set(), wire=False, minutes=allowance)
        write_new(s.out / "rules-after.json", self.device.read(APP + "/rules.json"))
        s.idle()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("status", "prepare-window", "install", "activate-check", "scenarios",
                                          "finish-primary", "concurrent", "eye-care", "stop", "overlay", "seal"))
    parser.add_argument("--host")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--package", type=Path)
    parser.add_argument("--capture", type=Path)
    parser.add_argument("--install-dir", type=Path)
    parser.add_argument("--home-review", type=Path, help="Recent visually confirmed HOME with a suspended game")
    parser.add_argument("--game", default="")
    parser.add_argument("--overlay-action", choices=("open", "refresh", "refresh-close"), default="open")
    args = parser.parse_args()
    if args.action == "seal":
        seal(args.out)
        return
    require(args.host, "live commands require --host")
    session = Session(Device(args.host), args.out, 720 if args.action == "scenarios" else 600)
    if args.action == "status":
        result = session.request()
        dump(args.out / "status.json", result)
        state = result["state"]
        print({k: state.get(k) for k in ("clock", "restriction_reasons", "restricted_now", "eye_care", "played_minutes")})
    elif args.action == "prepare-window":
        prepare_window(session)
    elif args.action == "install":
        require(args.package and args.capture, "install needs --package and --capture")
        install(session, args.package, args.capture, args.home_review)
    elif args.action == "activate-check":
        require(args.install_dir and args.capture, "activation check needs --install-dir and --capture")
        activate_check(session, args.install_dir, args.capture)
    elif args.action == "overlay":
        overlay(session, args.game, args.overlay_action)
    else:
        require(args.capture, "capture plan required")
        runner = Scenarios(session, args.capture, args.game)
        if args.action == "scenarios":
            runner.run()
        elif args.action == "finish-primary":
            runner.finish_primary()
        elif args.action == "concurrent":
            runner.concurrent()
        elif args.action == "eye-care":
            runner.eye_care()
        else:
            runner.stop()


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError) as exc:
        raise SystemExit(f"STOP: {exc}") from exc
