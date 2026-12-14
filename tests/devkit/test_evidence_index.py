#!/usr/bin/env python3
from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
from dataclasses import asdict
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools import verify
from tools.automation import eden_runner, evidence_index as index


def save(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")


def artifact(path: Path, root: Path) -> dict:
    return {"path": path.relative_to(root).as_posix(), "bytes": path.stat().st_size, "sha256": index.file_hash(path)}


def manifest() -> dict:
    return {"schema_version": 1, "commit": "a" * 40, "release_id": "playwise-3.4.7-test+123abc",
            "build": {"source_fingerprint": "b" * 64, "source_dirty": False}}


class EvidenceIndexTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.verification = self.root / "verification.json"
        self.output = self.root / "index.json"
        self.browser = self.root / "lan-browser.json"
        self.git = {"head": "a" * 40, "base": "a" * 40, "base_ref": None, "workspace_sha256": "b" * 64,
                    "dirty": False, "changes": []}

    def run_report(self, *, browser: bool = False, changed: bool = False) -> dict:
        args = verify.parse_args(["daily", "--path", "README.md"])
        plan = verify.build_plan(args, self.root, self.git, self.root / "out")
        if browser:
            plan["stages"].append(asdict(verify.Stage("lan-browser", "private reason", ["test", "--report", str(self.browser)],
                                                      details={"suites": ["rules"]})))

        def run(command: list[str], _root: Path) -> int:
            if "--report" in command:
                save(self.browser, {"schema_version": 1, "status": "passed", "duration_seconds": 1.2,
                                    "browser_check": {"status": "passed", "exit_code": None,
                                                      "duration_seconds": 0.3, "reason": None},
                                    "suites": [{"suite": "rules", "status": "passed", "duration_seconds": 0.9,
                                                "exit_code": 0, "reason": None}]})
            return 0

        end = {**self.git, "workspace_sha256": "c" * 64} if changed else self.git
        with patch.object(verify, "read_git_snapshot", side_effect=lambda *_: end), redirect_stderr(io.StringIO()):
            verify.execute_plan(plan, self.root, run=run)
        save(self.verification, plan)
        return plan

    def invoke(self, action: str = "create", *extra: str) -> tuple[int, str]:
        output = io.StringIO()
        with redirect_stdout(output), redirect_stderr(output):
            code = index.main([action, "--verification", str(self.verification), "--output", str(self.output), *extra])
        return code, output.getvalue()

    def load(self) -> dict:
        return json.loads(self.output.read_text(encoding="utf-8"))

    def test_cli_roundtrip_binds_report_and_redacts_provenance(self) -> None:
        plan = self.run_report(browser=True)
        plan["scope"]["paths"].append("platform/switch/dock_policy.c")
        plan["scope"]["domains"].extend(("device-pctl", "device-overlay"))
        plan["stages"][0]["reason"] = "remote_secret=private-fixture-secret"
        save(self.verification, plan)
        flags = ("--browser", str(self.browser), "--risk", "game", "--risk", "power", "--risk", "power")
        self.assertEqual(self.invoke("create", *flags)[0], 0)
        self.assertEqual(self.invoke("verify", *flags)[0], 0)
        value = self.load()
        self.assertTrue(value["verification"]["gate_complete"])
        self.assertEqual(value["browsers"][0]["binding"], "verification_run")
        manual = value["real_device"]["manual_observations"]
        self.assertEqual([row["id"] for row in manual["operations"]], ["game", "dock", "power", "visibility"])
        self.assertEqual(manual["status"], "not_executed")
        self.assertEqual(value["real_device"]["restoration"]["status"], "not_verified")
        self.assertFalse(value["real_device"]["qualification"]["qualified"])
        self.assertNotIn("private-fixture-secret", self.output.read_text(encoding="utf-8"))
        self.assertNotIn(str(self.browser), self.output.read_text(encoding="utf-8"))

    def test_changed_input_and_existing_index_are_rejected(self) -> None:
        self.run_report(browser=True)
        flags = ("--browser", str(self.browser))
        self.assertEqual(self.invoke("create", *flags)[0], 0)
        original = self.output.read_bytes()
        self.assertEqual(self.invoke("create", *flags)[0], 1)
        self.browser.write_bytes(self.browser.read_bytes() + b"\n")
        self.assertEqual(self.invoke("verify", *flags)[0], 1)
        self.assertEqual(self.output.read_bytes(), original)

    def test_independent_report_does_not_upgrade_verification(self) -> None:
        self.run_report(browser=True)
        self.browser.write_bytes(self.browser.read_bytes() + b"\n")
        self.assertEqual(self.invoke("create", "--browser", str(self.browser))[0], 0)
        self.assertEqual(self.load()["browsers"][0]["binding"], "independent")
        self.assertEqual(self.load()["browsers"][0]["status"], "passed")

    def test_schema_rejects_boolean_integer_substitution_and_duplicate_keys(self) -> None:
        plan = self.run_report()
        plan["gate_complete"] = 1
        save(self.verification, plan)
        self.assertEqual(self.invoke()[0], 1)
        text = self.verification.read_text(encoding="utf-8")
        self.verification.write_text(text.replace('"gate_complete": 1', '"gate_complete": true, "gate_complete": true'),
                                     encoding="utf-8")
        self.assertEqual(self.invoke()[0], 1)
        self.assertFalse(self.output.exists())

    def test_rejects_contradictory_execution_results(self) -> None:
        for field, value in (("status", "failed"), ("gate_complete", False)):
            plan = self.run_report()
            plan[field] = value
            save(self.verification, plan)
            self.assertEqual(self.invoke()[0], 1)
        for changes in ({"status": "planned", "seconds": None, "returncode": None},
                        {"returncode": 1}, {"returncode": False}):
            plan = self.run_report()
            plan["stages"][0].update(changes)
            save(self.verification, plan)
            self.assertEqual(self.invoke()[0], 1)
        plan = self.run_report(browser=True)
        plan["stages"][-1]["details"]["report"]["suites"][0]["exit_code"] = 1
        save(self.verification, plan)
        self.assertEqual(self.invoke()[0], 1)
        self.assertFalse(self.output.exists())

    def test_mixed_host_coverage_cannot_mask_failure(self) -> None:
        self.run_report()
        path = self.root / "host.json"
        partial = {"name": "partial", "status": "partial", "seconds": 0.2, "returncode": 0,
                   "skips": ["Windows only"], "deferred": [], "detail": None}
        host = {"schema_version": 1, "profile": "host", "status": "passed", "seconds": 1.0,
                "jobs": 1, "timeout_seconds": 60, "checks": [partial, {**partial, "name": "failed",
                "status": "failed", "returncode": 1, "skips": []}]}
        save(path, host)
        self.assertEqual(self.invoke("create", "--host", str(path))[0], 1)
        host["status"] = "failed"
        save(path, host)
        self.assertEqual(self.invoke("create", "--host", str(path))[0], 0)
        self.assertEqual(self.load()["host"][0]["status"], "failed")

    def test_frozen_partial_eden_and_cleanup_remain_separate(self) -> None:
        self.run_report()
        out = self.root / "eden"
        nro = out / "artifacts/pctc-eden.nro"
        version = out / "artifacts/manifest.json"
        identity_file = out / "identity.json"
        summary_file = out / "summary.json"
        ownership = out / "runtime-ownership.json"
        save(version, manifest())
        nro.write_bytes(b"example build bytes")
        summary = {"schema_version": 1, "suite": "smoke", "overall": "partial",
                   "scenarios": {name: {"status": "not_executed"} for name in eden_runner.scenario_names("smoke")}}
        save(summary_file, summary)
        save(identity_file, {"schema_version": 1, "runtime_mode": "shared", "manifest": manifest(),
                             "nro_sha256": index.file_hash(nro), "eden_sha256": "c" * 64, "run_id": "eden-run"})
        save(ownership, {"local_note": "private"})
        main_manifest = out / "evidence-manifest.json"
        save(main_manifest, {"schema_version": 1, "files": [artifact(path, out) for path in
                                                             (version, nro, summary_file, identity_file, ownership)]})
        cleanup = self.root / "eden-cleanup"
        result = {"schema_version": 1, "status": "retained_for_review", "run_id": "eden-run", "runtime": "private",
                  "storage": "private", "source_executable": "private", "firmware_cache_retained": "true"}
        save(cleanup / "result.json", result)
        save(cleanup / "verification.json", {**result, "ownership_sha256": index.file_hash(ownership),
                                             "evidence_manifest_sha256": index.file_hash(main_manifest)})
        save(cleanup / "evidence-manifest.json", {"schema_version": 1, "files": [artifact(cleanup / name, cleanup)
                                                                               for name in ("result.json", "verification.json")]})
        self.assertEqual(self.invoke("create", "--eden", str(out))[0], 0)
        self.assertEqual(self.load()["eden"][0]["status"], "partial")
        self.assertEqual(self.load()["eden"][0]["cleanup_status"], "retained_for_review")
        self.assertNotIn("private", self.output.read_text(encoding="utf-8"))
        nro.write_bytes(b"tampered")
        self.assertEqual(self.invoke("verify", "--eden", str(out))[0], 1)

    def test_unsealed_update_is_read_only_and_tampered_seal_fails(self) -> None:
        self.run_report()
        out = self.root / "update"
        out.mkdir()
        self.assertEqual(self.invoke("create", "--auto-update", str(out))[0], 1)
        self.assertEqual(list(out.iterdir()), [])
        run_id = "d" * 32
        package = out / "candidate.zip"
        package.write_bytes(b"candidate")
        save(out / "plan.json", {"version": 1, "run_id": run_id, "package_sha256": index.file_hash(package),
                                 "target_release_id": manifest()["release_id"], "files": {}})
        save(out / "run.json", {"phase": "stopped"})
        seal = {}
        for path in out.iterdir():
            row = artifact(path, out)
            seal[row["path"]] = {"size": row["bytes"], "sha256": row["sha256"]}
        save(out / "verification.json", {"run_id": run_id, "phase": "stopped", "files": seal,
                                         "ready_for_tests": False, "qualified": False, "manual_observations": None})
        with patch("tools.device.auto_update.package_files", return_value=(manifest(), {})):
            self.assertEqual(self.invoke("create", "--auto-update", str(out))[0], 0)
        self.assertEqual(self.load()["real_device"]["automated_machine_evidence"]["sealed_updates"][0]["phase"], "stopped")
        package.write_bytes(b"tampered")
        self.assertEqual(self.invoke("verify", "--auto-update", str(out))[0], 1)

    def test_standard_raw_snapshot_is_not_a_business_pass(self) -> None:
        self.run_report()
        plan, raw = self.root / "plan.json", self.root / "capture.jsonl"
        config = {"schema_version": 1, "run_id": "e" * 32, "commit": "a" * 40,
                  "release_id": manifest()["release_id"], "duration_s": 300}
        save(plan, {"schema_version": 1, "kind": "production_usage_evidence_plan", "qualified": False, "config": config})
        start = {key: config[key] for key in ("schema_version", "commit", "release_id", "run_id")}
        start.update(kind="usage_evidence_start", boot_id="f" * 16, duration_ns="300000000000",
                     interval_ns="5000000000", started_ns="1")
        raw.write_text(json.dumps(start) + "\n", encoding="utf-8")
        self.assertEqual(self.invoke("create", "--device-raw", str(plan), str(raw))[0], 0)
        result = self.load()["real_device"]["automated_machine_evidence"]["standard_captures"][0]
        self.assertEqual(result["raw_sha256"], hashlib.sha256(raw.read_bytes()).hexdigest())
        self.assertEqual(result["status"], "partial")
        self.assertFalse(result["stop_record_present"])


if __name__ == "__main__":
    unittest.main()
