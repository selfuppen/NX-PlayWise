from __future__ import annotations

from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools import test as runner
from tools.test import CommandError, run


def test_discovery(root: Path) -> None:
    folders = ("mvp", "frontend", "devkit")
    for folder in folders:
        path = root / "tests" / folder / "test_unit.py"
        path.parent.mkdir(parents=True)
        path.touch()
    assert runner.discover_python_tests(root) == [f"tests/{folder}/test_unit.py" for folder in folders]
    for directories, orphan, expected in (
        (folders + ("mvp",), None, "duplicate"),
        (folders + ("missing",), None, "missing or empty"),
        (folders, "tests/test_orphan.py", "unregistered"),
        (folders, "tests/unknown/test_orphan.py", "unregistered"),
        (folders, "tests/devkit/nested/test_orphan.py", "unregistered"),
    ):
        path = root / orphan if orphan else None
        if path is not None:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        try:
            runner.discover_python_tests(root, directories)
        except runner.CheckError as error:
            assert expected in str(error)
        else:
            raise AssertionError(f"Discovery accepted invalid suite: {directories}, {orphan}")
        finally:
            if path is not None:
                path.unlink()


def test_gate_reports(root: Path) -> None:
    failing = root / "tests/mvp/test_unit.py"
    failing.write_text("import sys; print('sample trace'); sys.exit(7)\n", encoding="utf-8")
    (root / "tests/frontend/test_unit.py").write_text(
        "print('SKIP: Node.js unavailable'); print('DEFERRED: separate gate')\n", encoding="utf-8")
    for options in (["--serial"], ["--jobs", "2"]):
        report = root / f"{options[0][2:]}.json"
        output = io.StringIO()
        with (patch.object(runner, "ROOT", root), patch.object(runner, "verify_protocol_smoke") as protocol,
              patch.object(runner, "verify_playwise_package") as package, redirect_stdout(output)):
            assert runner.main([*options, "--report", str(report)]) == 1
        protocol.assert_not_called()
        package.assert_not_called()
        data = json.loads(report.read_bytes())
        assert data["status"] == "failed" and data["jobs"] == (1 if options[0] == "--serial" else 2)
        checks = {item["name"]: item for item in data["checks"]}
        failure = checks["tests/mvp/test_unit.py"]
        assert failure["returncode"] == 7 and failure["seconds"] > 0
        assert "sample trace" in output.getvalue() and "sample trace" not in str(data)
        assert checks["protocol smoke"]["status"] == checks["playwise package"]["status"] == "not_run"
        frontend = checks["tests/frontend/test_unit.py"]
        assert frontend["status"] == "partial"
        assert frontend["skips"] == ["Node.js unavailable"] and frontend["deferred"] == ["separate gate"]
        try:
            runner.write_report(report, {"replacement": True})
        except FileExistsError:
            assert json.loads(report.read_bytes()) == data
        else:
            raise AssertionError("Existing reports must be preserved")
        runner.write_report(report, {"replacement": True}, replace=True)
        assert json.loads(report.read_bytes()) == {"replacement": True}

    report = root / "strict.json"
    with patch.object(runner, "ROOT", root), patch.object(runner.shutil, "which", return_value=None):
        with redirect_stdout(io.StringIO()):
            assert runner.main(["--require-node", "--report", str(report)]) == 1
    checks = json.loads(report.read_bytes())["checks"]
    assert checks[0]["name"] == "Python regression preflight" and "Node.js is required" in checks[0]["detail"]


def main() -> None:
    # A legacy caller environment must not make a successful UTF-8 report
    # unreadable, and this command-local override must not mutate the caller.
    with patch.dict(os.environ, {"PYTHONUTF8": "0", "PYTHONIOENCODING": "cp936"}):
        result = run([sys.executable, '-c', 'print("中文回归")'])
        assert result.stdout.strip() == '中文回归' and result.stderr == ''
        assert os.environ['PYTHONIOENCODING'] == 'cp936'
    for channel in ('stdout', 'stderr'):
        try:
            run([sys.executable, '-c', f'import sys; sys.{channel}.buffer.write(bytes([255]))'])
        except UnicodeDecodeError:
            pass
        else:
            raise AssertionError('Invalid subprocess output must fail in the calling thread')
    command = [sys.executable, '-c', 'import sys; print("失败信息", file=sys.stderr); sys.exit(3)']
    try:
        run(command)
    except CommandError as exc:
        assert exc.result.returncode == 3 and '失败信息' in exc.result.stderr
    else:
        raise AssertionError('Nonzero exit must fail the runner')
    assert run(command, check=False).returncode == 3
    normalized = run([sys.executable, '-c', 'import sys; sys.stdout.buffer.write(b"a\\r\\nb\\rc")'])
    assert normalized.stdout == 'a\nb\nc'
    try:
        run([sys.executable, "-c", "import time; time.sleep(60)"], timeout=.1)
    except subprocess.TimeoutExpired:
        pass
    else:
        raise AssertionError("A timed-out process must fail the runner")
    with tempfile.TemporaryDirectory(prefix="playwise-test-runner-") as directory:
        root = Path(directory)
        test_discovery(root)
        test_gate_reports(root)
    print("PASS: UTF-8, discovery, serial and parallel failure gates, timeout and report coverage")


if __name__ == '__main__':
    main()
