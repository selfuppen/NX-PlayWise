#!/usr/bin/env python3
"""Offline fixtures for the verification planner and dependency execution."""
from __future__ import annotations

from contextlib import contextmanager
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import Iterator
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools import verify


def write(path: Path, content: str | bytes | dict) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(content, dict):
        content = json.dumps(content)
    path.write_bytes(content if isinstance(content, bytes) else content.encode("utf-8"))
    return path


@contextmanager
def repo() -> Iterator[Path]:
    with tempfile.TemporaryDirectory(prefix="playwise-verify-test-") as directory:
        root = Path(directory)
        verify.git(root, "init", "-q")
        verify.git(root, "config", "user.email", "verify-test@example.invalid")
        verify.git(root, "config", "user.name", "Verify Fixture")
        write(root / ".gitignore", "/build/\n")
        write(root / "docs/旧名.md", "说明\n")
        write(root / "common/obsolete.c", "void old(void) {}\n")
        write(root / "tools/logic.py", "value = 1\n")
        verify.git(root, "add", ".")
        verify.git(root, "commit", "-qm", "initial")
        yield root


def stages(plan: dict) -> dict:
    rows = {stage["id"]: stage for stage in plan["stages"]}
    assert len(rows) == len(plan["stages"])
    return rows


def make_plan(root: Path, *argv: str) -> dict:
    args = verify.parse_args(list(argv))
    return verify.build_plan(args, root, verify.read_git_snapshot(root, args.base), root / "build/verify/test")


def host_report(profile: str, *skips: str) -> dict:
    return {"schema_version": 1, "profile": profile, "status": "passed",
            "checks": [{"name": "Python fixture", "skips": list(skips), "deferred": [], "returncode": 0,
                        "status": "partial" if skips else "passed"}]}


def package_report(root: Path, argv: list[str], *skips: str) -> None:
    write(root / verify.HOST_CACHE, host_report("host", *skips))
    manifest = {"schema_version": 1, "commit": verify.read_git_snapshot(root)["head"],
                "playwise_version": "1.2.3", "release_id": "playwise-1.2.3+fixture"}
    write(root / verify.STANDARD_MANIFEST, manifest)
    write(root / verify.EDEN_MANIFEST, {**manifest, "release_id": "playwise-eden-1.2.3+fixture"})
    write(root / verify.EDEN_NRO, b"fixture NRO")
    names = ["playwise"]
    if "--release" in argv:
        names += ["playwise-complete", "playwise-device-lab"]
    for name in names:
        write(root / "build/packages" / f"{name}-1.2.3.zip", b"fixture Zip")


def test_git_scope() -> None:
    with repo() as root:
        base = verify.read_git_snapshot(root)["head"]
        verify.git(root, "mv", "docs/旧名.md", "docs/新名.md")
        verify.git(root, "commit", "-qm", "rename")
        write(root / "tools/logic.py", "value = 2\n")
        verify.git(root, "add", "tools/logic.py")
        (root / "common/obsolete.c").unlink()
        write(root / "tools/logic.py", "value = 1\n")  # cancel the staged edit only in the checkout
        added = write(root / "docs/新增.md", "one\n")
        write(root / "build/ignored.txt", "one\n")
        snapshot = verify.read_git_snapshot(root, base)
        rows = {(row["source"], row["status"], tuple(row["paths"])) for row in snapshot["changes"]}
        assert ("committed", "R100", ("docs/旧名.md", "docs/新名.md")) in rows
        assert ("staged", "M", ("tools/logic.py",)) in rows
        assert ("working-tree", "M", ("tools/logic.py",)) in rows
        assert ("working-tree", "D", ("common/obsolete.c",)) in rows
        assert ("untracked", "??", ("docs/新增.md",)) in rows
        assert verify.read_git_snapshot(root, base)["workspace_sha256"] == snapshot["workspace_sha256"]
        write(root / "build/ignored.txt", "another\n")
        assert verify.read_git_snapshot(root)["workspace_sha256"] == snapshot["workspace_sha256"]
        write(added, "two\n")
        assert verify.read_git_snapshot(root)["workspace_sha256"] != snapshot["workspace_sha256"]
        preview = make_plan(root, "plan", "--path", "docs/README.md").get("scope")
        assert preview["paths"] == ["docs/README.md"]
        run = make_plan(root, "daily", "--base", base, "--path", "docs/README.md")
        assert "common/obsolete.c" in run["scope"]["paths"] and "docs/旧名.md" in run["scope"]["paths"]
        assert "package" in stages(run)


def test_risk_selection() -> None:
    with repo() as root:
        preview = lambda *args: stages(make_plan(root, "plan", *args))
        docs = preview("--path", "docs/使用/指南.md")
        assert docs["docs-integrity"]["argv"] and "package" not in docs and "host-python" not in docs
        python = preview("--path", "tools/logic.py")
        assert "host-python" in python and "package" not in python
        visual = preview("--path", "tests/frontend/lan/visual.mjs")
        assert visual["lan-browser"]["details"]["suites"] == ["smoke", "visual"] and "package" not in visual
        rules = preview("--path", "tools/ptc_frontend/lan/rules_preview.js")
        assert rules["lan-browser"]["details"]["suites"] == ["smoke", "rules", "visual", "c-host"]
        assert "--with-net-companion" not in rules["package"]["argv"]
        assert "host-python" not in rules and "host-python" in rules["package"]["covers"]
        assert rules["eden-scenarios"]["status"] == "not_executed"
        c_host = preview("--path", "tests/frontend/lan/c_host.mjs")
        assert c_host["lan-browser"]["details"]["suites"] == ["smoke", "c-host"]
        assert "package" in c_host
        assert "--with-net-companion" not in c_host["package"]["argv"]
        backend = preview("--path", "common/rules/rules.c")
        assert backend["lan-browser"]["details"]["suites"] == ["smoke", "rules", "c-host"]
        addon = preview("--path", "companion/nro/nro_lan_remote.c")
        assert "lan-addon" in addon["package"]["covers"]
        assert "--with-net-companion" not in addon["package"]["argv"]
        overlay = preview("--path", "companion/overlay/source/main.cpp")
        assert "device-overlay" in overlay["real-device"]["details"]["risks"]
        pin_stick = preview("--path", "companion/pin_stick_input.h")
        assert "device-overlay" in pin_stick["real-device"]["details"]["risks"]
        usage = preview("--path", "common/usage/usage_timeline.c")
        assert usage["lan-browser"]["details"]["suites"] == ["smoke", "visual", "c-host"]
        quick = preview("--profile", "quick", "--path", "net_companion/http_parser.c")
        assert quick["host-python"]["argv"] and quick["package"]["status"] == "not_executed"
        assert not quick["lan-browser"]["argv"]
        feature = stages(make_plan(root, "feature", "lan", "--identity", "private-key-file"))
        assert feature["lan-browser"]["details"]["suites"] == list(verify.LAN_SUITES)
        assert "lan-addon" in feature["package"]["covers"]
        assert "--with-net-companion" not in feature["package"]["argv"]
        assert "private-key-file" not in json.dumps(feature) and "<provided>" in feature["package"]["argv"]
        release = preview("--profile", "release", "--path", "companion/nro/ro_support.c")
        assert release["package"]["argv"][-2:] == ["--release", "--clean"]
        assert "eden:main" in release and "eden:support" in release and "eden:smoke" not in release
        assert release["eden:main"]["status"] == "not_executed"
        clean = preview("--profile", "release")
        assert set(clean["lan-browser"]["details"]["suites"]) == set(verify.LAN_SUITES)
        assert "--with-net-companion" not in clean["package"]["argv"]
        assert clean["lan-addon"]["status"] == "covered"
        assert "eden:input" in clean
        unknown = preview("--path", "future/component.config")
        assert unknown["real-device"]["status"] == "not_executed"
        assert "package" in unknown and "--with-net-companion" not in unknown["package"]["argv"]


def test_execution() -> None:
    with repo() as root:
        calls = []
        key = (root / "build/private-identity").resolve()

        def successful(argv: list[str], worktree: Path) -> int:
            assert worktree == root
            script = argv[3]
            calls.append(script)
            if script == "tools/package_remote.py":
                assert argv[argv.index("--identity") + 1] == str(key)
                package_report(root, argv, "Node.js required for fixture")
            elif script == "tools/test.py":
                assert "--node-only" in argv
                write(Path(argv[argv.index("--report") + 1]), host_report("node"))
            else:
                assert script == "tests/frontend/run_lan_browser.py"
                assert argv[argv.index("--identity") + 1] == str(key)
                suites = [argv[i + 1] for i, token in enumerate(argv) if token == "--suite"]
                write(Path(argv[argv.index("--report") + 1]),
                      {"schema_version": 1, "status": "passed", "browser_check": {"status": "passed"},
                       "suites": [{"suite": suite, "status": "passed", "exit_code": 0} for suite in suites]})
            return 0

        plan = make_plan(root, "feature", "lan", "--identity", str(key))
        assert verify.execute_plan(plan, root, identity=key, run=successful)["gate_complete"]
        assert calls == ["tools/package_remote.py", "tools/test.py", "tests/frontend/run_lan_browser.py"]
        rows = stages(plan)
        assert rows["eden-nro"]["status"] == "passed" and rows["real-device"]["status"] == "not_executed"
        assert rows["eden-nro"]["details"]["nro_sha256"] == hashlib.sha256(b"fixture NRO").hexdigest()
        assert rows["lan-addon"]["status"] == "passed" and rows["host-node"]["status"] == "passed"
        assert str(key) not in json.dumps(plan)
        out = root / "build/verify/result.json"
        verify.write_report(out, plan)
        assert json.loads(out.read_text(encoding="utf-8")) == plan
        try:
            verify.write_report(out, plan)
        except FileExistsError:
            pass
        else:
            raise AssertionError("existing evidence was overwritten")


def test_stops_and_incomplete() -> None:
    with repo() as root:
        unused = lambda *_args: (_ for _ in ()).throw(AssertionError("unexpected dependent command"))
        first = make_plan(root, "feature", "lan")
        calls = []

        def fail(argv: list[str], _root: Path) -> int:
            calls.append(argv[3])
            return 2

        verify.execute_plan(first, root, run=fail)
        assert calls == ["tools/package_remote.py"]
        assert first["status"] == "failed" and not first["gate_complete"]
        assert stages(first)["lan-browser"]["status"] == "blocked"

        newest = make_plan(root, "daily", "--path", "common/obsolete.c")
        package_report(root, stages(newest)["package"]["argv"])
        verify.execute_plan(newest, root, run=lambda *_args: 0)
        assert "未刷新" in stages(newest)["package"]["details"]["evidence_error"]

        release = make_plan(root, "release", "--path", "docs/README.md")
        calls.clear()

        def package_only(argv: list[str], _root: Path) -> int:
            if argv[3] != "tools/package_remote.py":
                return unused()
            calls.append(argv[3])
            package_report(root, argv)
            return 0

        verify.execute_plan(release, root, run=package_only)
        assert calls == ["tools/package_remote.py"]
        assert release["status"] == "partial" and not release["gate_complete"]
        assert stages(release)["host-node"]["status"] == "covered"
        assert stages(release)["eden:main"]["status"] == "not_executed"

        drift = make_plan(root, "daily", "--path", "docs/README.md")
        write(root / "docs/旧名.md", "another change\n")
        verify.execute_plan(drift, root, run=unused)
        assert drift["workspace_changed"] and not drift["gate_complete"]
        assert stages(drift)["docs-integrity"]["status"] == "blocked"


def test_partial_host_cannot_hide_failure() -> None:
    with repo() as root:
        for status, code in (("failed", 1), ("not_run", None), ("passed", 1), ("passed", False)):
            plan = make_plan(root, "feature", "lan")
            report = host_report("host", "Node.js required for fixture")
            report["checks"].append({"name": "second", "status": status, "returncode": code,
                                     "skips": [], "deferred": []})

            def misleading(argv: list[str], _root: Path) -> int:
                assert argv[3] == "tools/package_remote.py"
                package_report(root, argv)
                write(root / verify.HOST_CACHE, report)
                return 0

            verify.execute_plan(plan, root, run=misleading)
            assert plan["status"] == "failed" and not plan["gate_complete"]
            assert stages(plan)["lan-browser"]["status"] == "blocked"
            assert "Host" in stages(plan)["package"]["details"]["evidence_error"]


def test_eden_preconditions_and_explicit_rerun() -> None:
    with repo() as root:
        managed = root / "build/eden-test-config"
        previous = managed / "previous"
        (previous / "main").mkdir(parents=True)
        settings = {key: managed / key for key in verify.EDEN_ENV_KEYS}
        args = ("release", "--path", "companion/nro/ro_support.c", "--eden-config", str(managed / "config.json"),
                "--eden-previous-root", str(previous), "--eden-min-commit-mib", "10000")
        with patch.object(verify, "eden_settings", return_value=(settings, None)):
            plan = make_plan(root, *args)
            requested = stages(make_plan(root, *args, "--eden-rerun"))
        eden = stages(plan)["eden:main"]
        assert "--min-commit-mib" in eden["argv"] and "10000" in eden["argv"]
        assert "--previous-run" in eden["argv"] and "--rerun" not in eden["argv"]
        assert "--rerun" in requested["eden:main"]["argv"]
        assert "--previous-run" not in requested["eden:support"]["argv"]
        assert "--rerun" not in requested["eden:support"]["argv"]

        def fake(argv: list[str], _root: Path) -> int:
            if argv[3] == "tools/package_remote.py":
                package_report(root, argv)
                return 0
            assert argv[3] == "tools/automation/eden_runner.py" and argv[4] == "run"
            out = Path(argv[argv.index("--out") + 1])
            write(out / "preparation.json", {"schema_version": 1, "status": "precondition_not_met",
                                             "duplicate": {"status": "already_verified"}})
            return 1

        verify.execute_plan(plan, root, run=fake)
        assert eden["status"] == "precondition_not_met"
        assert eden["details"]["preparation"]["duplicate"]["status"] == "already_verified"
        assert plan["status"] == "partial" and not plan["gate_complete"]


def main() -> int:
    test_git_scope()
    test_risk_selection()
    test_execution()
    test_stops_and_incomplete()
    test_partial_host_cannot_hide_failure()
    test_eden_preconditions_and_explicit_rerun()
    print("PASS: verification plans, source identity, deduplication and dependent stage gates")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
