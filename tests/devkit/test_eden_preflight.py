"""Deterministic Host tests, with no real emulator or runtime preparation."""
from __future__ import annotations

from argparse import Namespace
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.automation import eden_preflight as preflight, eden_runner as runner


def test_memory_gate(root: Path) -> None:
    assert preflight.memory_preflight(8192, lambda: 8192 * preflight.MIB)["status"] == "ready"
    assert preflight.memory_preflight(8192, lambda: 8192 * preflight.MIB - 1)["status"] == "insufficient"
    assert preflight.memory_preflight(8192, lambda: True)["status"] == "unavailable"
    for index, query in enumerate((
        lambda: 1,
        Mock(side_effect=OSError("query failed")),
    )):
        output = root / f"low-memory-{index}"
        args = Namespace(out=output, suite="smoke", min_commit_mib=4096)
        with (patch.object(runner, "os", SimpleNamespace(name="nt")),
              patch.object(runner, "prepare") as prepare, patch.object(runner, "McpClient") as mcp,
              redirect_stdout(io.StringIO())):
            assert runner.run(args, commit_query=query) == 1
        prepare.assert_not_called()
        mcp.assert_not_called()
        result = runner.read(output / "preparation.json")
        memory = runner.read(output / "resource-preflight.json")
        assert memory["minimum_bytes"] == 4096 * preflight.MIB
        assert memory["available_bytes"] == (1 if index == 0 else None)
        assert result["status"] == "precondition_not_met" and result["memory"] == memory
        assert all(row["status"] == "not_executed" for row in result["scenarios"].values())


def test_duplicate_gate(root: Path) -> None:
    previous = root / "previous"
    cleanup = root / "previous-cleanup"
    cleanup.mkdir()
    current = {"schema_version": 1, "suite": "main", "runtime_mode": "shared",
               "nro_sha256": "nro", "firmware_sha256": "firmware", "profile_sha256": "profile",
               "mcp_python_sha256": "python", "mcp_package_sha256": "mcp",
               "scripts_sha256": {"eden_runner.py": "runner"},
               "scenario_options": {"time_zone_index": 34},
               "data_preconditions": {"date": "2026-12-14"}}
    runner.save(previous / "run-inputs.json", current)
    runner.save(previous / "identity.json", {"run_id": "run1"})
    runner.save(previous / "evidence-manifest.json", {"files": [{"path": "run-inputs.json"}]})
    runner.save(cleanup / "evidence-manifest.json", {"files": []})
    summary = {"overall": "pass", "suite": "main"}
    cleanup_report = {"status": "removed", "run_id": "run1",
                      "evidence_manifest_sha256": runner.digest(previous / "evidence-manifest.json")}

    def check(expected: dict, verify: Mock, verify_cleanup: Mock) -> dict:
        return preflight.duplicate_status(previous, lambda: expected, read=runner.read,
                                          verify=verify, verify_cleanup=verify_cleanup)

    verify = Mock(return_value=summary)
    verify_cleanup = Mock(return_value=cleanup_report)
    match = check(current, verify, verify_cleanup)
    assert match["status"] == "already_verified" and len(match["evidence_manifest_sha256"]) == 64
    assert verify.call_count == verify_cleanup.call_count == 2
    for field in ("nro_sha256", "firmware_sha256", "profile_sha256", "scripts_sha256",
                  "scenario_options", "data_preconditions"):
        compare = check({**current, field: "changed"}, Mock(), Mock())
        assert compare["status"] == "different_inputs" and compare["changed"] == [field]
    for case, cleanup_result in (
        ({**summary, "overall": "partial"}, cleanup_report),
        (summary, {**cleanup_report, "status": "retained_for_review"}),
        (summary, {**cleanup_report, "run_id": "other"}),
    ):
        assert check(current, Mock(return_value=case), Mock(return_value=cleanup_result))["status"] == "unverified"
    unstable = Mock(side_effect=[summary, {**summary, "overall": "partial"}])
    assert check(current, unstable, Mock(return_value=cleanup_report))["status"] == "unverified"
    assert check(current, Mock(side_effect=ValueError("changed bytes")), Mock())["status"] == "unverified"

    for explicit_rerun in (False, True):
        output = root / f"duplicate-{explicit_rerun}"
        args = Namespace(out=output, suite="main", previous_run=previous, rerun=explicit_rerun,
                         eden=root / "eden.exe", profile=root / "profile")
        with (patch.object(runner, "os", SimpleNamespace(name="nt")),
              patch.object(preflight.eden_runtime, "protected", return_value={}),
              patch.object(preflight, "inputs", return_value=current),
              patch.object(runner, "verify", return_value=summary),
              patch.object(preflight.eden_runtime, "verify_cleanup", return_value=cleanup_report),
              patch.object(runner, "prepare", side_effect=runner.GateError("mock preparation")) as prepare,
              patch.object(runner, "McpClient") as mcp, redirect_stdout(io.StringIO())):
            assert runner.run(args, commit_query=lambda: 16 * 1024 ** 3) == 1
        assert prepare.called is explicit_rerun
        mcp.assert_not_called()
        result = runner.read(output / "preparation.json")
        assert result["duplicate"]["status"] == "already_verified"
        assert result["duplicate"]["explicit_rerun"] is explicit_rerun
        assert all(row["status"] == "not_executed" for row in result["scenarios"].values())


def test_input_evidence(root: Path) -> None:
    output = root / "archived"
    artifacts = output / "artifacts"
    artifacts.mkdir(parents=True)
    sources = preflight.execution_sources("smoke", "shared")
    for name, path in sources.items():
        (artifacts / name).write_bytes(path.read_bytes())
    for name in ("pctc-eden.nro", "manifest.json"):
        (artifacts / name).write_text(name, encoding="utf-8")
    source = {"exe_sha256": "eden", "profile": {"config": [], "keys": [], "nand": []}, "languages": []}
    runner.save(output / "identity.json", {"runtime_mode": "shared", "nro_sha256": runner.digest(artifacts / "pctc-eden.nro")})
    runner.save(output / "runtime-ownership.json", {"protected_before": source})
    args = Namespace(suite="smoke", runtime_mode="shared", mcp_python=Path(sys.executable), mcp_site=None,
                     renderer_backend=None, time_zone_index=None, timeout=300, trace_progress=False)
    inputs = preflight.inputs(args, source, artifacts=artifacts)
    runner.save(output / "run-inputs.json", inputs)
    summary = {"schema_version": 1, "suite": "smoke", "overall": "partial",
               "scenarios": {name: {"status": "not_executed"} for name in runner.SCENARIOS}}
    runner.seal(output, summary)
    assert runner.verify(output) == runner.verify(output) == summary

    path = output / "run-inputs.json"
    path.write_text(json.dumps({**inputs, "nro_sha256": "altered"}), encoding="utf-8")
    manifest = runner.read(output / "evidence-manifest.json")
    row = next(row for row in manifest["files"] if row["path"] == "run-inputs.json")
    row.update(sha256=runner.digest(path), bytes=path.stat().st_size)
    (output / "evidence-manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    try:
        runner.verify(output)
    except runner.GateError as error:
        assert "input fingerprints" in str(error)
    else:
        raise AssertionError("verified JSON hashes cannot replace bound input evidence")


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="playwise-eden-preflight-") as directory:
        root = Path(directory).resolve()
        test_memory_gate(root)
        test_duplicate_gate(root)
        test_input_evidence(root)
    print("PASS: Eden system commit preflight, exact input binding, repeat verification and duplicate gate")


if __name__ == "__main__":
    main()
