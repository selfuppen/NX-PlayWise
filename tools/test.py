#!/usr/bin/env python3
from __future__ import annotations

import sys
from pathlib import Path

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import argparse
from collections.abc import Callable, Sequence
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import asdict, dataclass, field
from functools import partial
import gzip
import hashlib
import json
import math
import os
import shutil
import signal
import subprocess
import tempfile
import time
import zipfile

from tools.build.playwise_version import read_playwise_version


ROOT = Path(__file__).resolve().parents[1]
APP_DIR = Path("switch") / "playwise"
CONTENT_DIR = Path("atmosphere") / "contents" / "4200000000BD2300"
NET_CONTENT_DIR = Path("atmosphere") / "contents" / "4200000000BD2301"
PYTHON = sys.executable
PLAYWISE_VERSION = read_playwise_version(ROOT)
PYTHON_TEST_DIRS = ("mvp", "frontend", "devkit")
NODE_TESTS = ("tests/frontend/test_ptc_frontend_server.py", "tests/frontend/test_lan_web.py")
DEFAULT_JOBS = min(4, os.cpu_count() or 1)
MAX_JOBS = 16
DEFAULT_TIMEOUT = 300.0


class CheckError(AssertionError):
    pass


class CommandError(RuntimeError):
    def __init__(self, command: list[str], result: subprocess.CompletedProcess[str]):
        self.command = command
        self.result = result
        super().__init__(f"command failed with exit code {result.returncode}: {' '.join(command)}")


def stop_process(process: subprocess.Popen[bytes]) -> None:
    if os.name == "posix":
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    elif os.name == "nt":
        # Terminate descendants before the parent disappears from the process tree.
        try:
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)],
                           timeout=5, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except (OSError, subprocess.TimeoutExpired):
            pass
    if process.poll() is None:
        process.kill()
    process.wait(timeout=5)


def run(command: list[str], *, check: bool = True,
        timeout: float = DEFAULT_TIMEOUT) -> subprocess.CompletedProcess[str]:
    env = os.environ.copy()
    env["PYTHONUTF8"] = "1"
    env["PYTHONIOENCODING"] = "utf-8"
    # File-backed capture keeps inherited output handles from delaying timeout
    # cleanup and decodes strictly on the runner's thread.
    with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr:
        process = subprocess.Popen(command, cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                                   stdout=stdout, stderr=stderr, start_new_session=os.name == "posix")
        try:
            returncode = process.wait(timeout=timeout)
        except BaseException:
            stop_process(process)
            raise
        stdout.seek(0)
        stderr.seek(0)
        result = subprocess.CompletedProcess(command, returncode,
            stdout.read().decode("utf-8").replace("\r\n", "\n").replace("\r", "\n"),
            stderr.read().decode("utf-8").replace("\r\n", "\n").replace("\r", "\n"))
    if check and result.returncode != 0:
        raise CommandError(command, result)
    return result


def read_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def require(condition: bool, message: str) -> None:
    if not condition:
        raise CheckError(message)


def app_root(sdmc_root: Path) -> Path:
    return sdmc_root / APP_DIR


def discover_python_tests(root: Path, directories: Sequence[str] = PYTHON_TEST_DIRS) -> list[str]:
    tests = root / "tests"
    registered: list[Path] = []
    for directory in directories:
        members = sorted((tests / directory).glob("test_*.py"))
        require(bool(members), f"Python regression directory is missing or empty: tests/{directory}")
        registered.extend(members)
    require(len(registered) == len({path.resolve() for path in registered}),
            "duplicate Python regression registration")
    unknown = set(tests.rglob("test_*.py")) - set(registered)
    require(not unknown, "unregistered Python regressions: " +
            ", ".join(sorted(path.relative_to(root).as_posix() for path in unknown)))
    for path in registered:
        require(path.is_file(), f"invalid Python regression file: {path.relative_to(root).as_posix()}")
    return [path.relative_to(root).as_posix() for path in registered]


@dataclass
class CheckResult:
    name: str
    status: str
    seconds: float
    returncode: int | None = None
    skips: list[str] = field(default_factory=list)
    deferred: list[str] = field(default_factory=list)
    detail: str | None = None
    diagnostics: str | None = field(default=None, repr=False)


def report_check(result: CheckResult) -> None:
    label = {"passed": "PASS", "partial": "PARTIAL", "failed": "FAIL", "not_run": "NOT RUN"}
    print(f"{label[result.status]}: {result.name} ({result.seconds:.2f}s)", flush=True)
    for skip in result.skips:
        print(f"  SKIP: {skip}")
    for deferred in result.deferred:
        print(f"  DEFERRED: {deferred}")
    if result.diagnostics or result.detail:
        print(result.diagnostics or result.detail)


def script_coverage(result: CheckResult, output: str) -> None:
    for line in output.splitlines():
        for message in line.strip().split("; "):
            if message.startswith("SKIP: "):
                result.skips.append(message.removeprefix("SKIP: "))
            elif message.startswith("DEFERRED: "):
                result.deferred.append(message.removeprefix("DEFERRED: "))
            elif ": deferred to " in message and "devkitPro regression" in message:
                result.deferred.append(message)
    if result.skips or result.deferred:
        result.status = "partial"


def measure_check(name: str, check: Callable[[], subprocess.CompletedProcess[str] | None],
                  *, require_node: bool = False) -> tuple[CheckResult, Exception | None]:
    started = time.monotonic()
    result = CheckResult(name, "passed", 0, returncode=0)
    failure = None
    try:
        completed = check()
        if completed is not None:
            script_coverage(result, completed.stdout)
            if require_node and any(skip.startswith("Node.js") for skip in result.skips):
                raise CheckError("a required Node.js regression was skipped")
    except CommandError as error:
        result.returncode = error.result.returncode
        script_coverage(result, error.result.stdout)
        result.detail = f"command exited with code {result.returncode}"
        result.diagnostics = "\n".join(line for line in (
            str(error), error.result.stdout.rstrip(), error.result.stderr.rstrip()) if line)
        failure = error
    except Exception as error:
        result.returncode = None
        result.detail = str(error) if isinstance(error, CheckError) else type(error).__name__
        result.diagnostics = str(error)
        failure = error
    if failure is not None:
        result.status = "failed"
    result.seconds = round(time.monotonic() - started, 6)
    return result, failure


def run_python_regressions(*, jobs: int = DEFAULT_JOBS, timeout: float = DEFAULT_TIMEOUT,
                           require_node: bool = False, node_only: bool = False,
                           results: list[CheckResult] | None = None) -> None:
    tests = discover_python_tests(ROOT)
    require(1 <= jobs <= MAX_JOBS, f"Python regression worker count must be between 1 and {MAX_JOBS}")
    require(math.isfinite(timeout) and timeout > 0, "Python regression timeout must be finite and positive")
    if require_node:
        require(shutil.which("node") is not None, "Node.js is required for JavaScript frontend regressions")
    if node_only:
        require(set(NODE_TESTS) <= set(tests), "a registered Node.js regression is missing")
        tests = list(NODE_TESTS)

    outcomes: dict[str, tuple[CheckResult, Exception | None]] = {}
    with ThreadPoolExecutor(max_workers=jobs) as executor:
        test_args = ["--node-only"] if node_only else []
        futures = [
            executor.submit(measure_check, test, partial(run, [PYTHON, test, *test_args], timeout=timeout),
                            require_node=require_node)
            for test in tests
        ]
        try:
            for future in as_completed(futures):
                result, failure = future.result()
                outcomes[result.name] = result, failure
                report_check(result)
        except BaseException:
            for future in futures:
                future.cancel()
            raise
    if results is not None:
        results.extend(outcomes[test][0] for test in tests)
    for test in tests:
        failure = outcomes[test][1]
        if failure is not None:
            raise failure


def deadline_runner(timeout: float) -> Callable[..., subprocess.CompletedProcess[str]]:
    deadline = time.monotonic() + timeout

    def run_next(command: list[str], *, check: bool = True) -> subprocess.CompletedProcess[str]:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise subprocess.TimeoutExpired(command, timeout)
        return run(command, check=check, timeout=remaining)

    return run_next


def verify_protocol_smoke(*, timeout: float = DEFAULT_TIMEOUT) -> None:
    run_next = deadline_runner(timeout)
    with tempfile.TemporaryDirectory(prefix="ptc-test-sdmc-") as tmp_dir:
        sdmc_root = Path(tmp_dir)
        run_next(
            [
                PYTHON,
                "tools/protocol_probe.py",
                "init",
                "--root",
                str(sdmc_root),
                "--device",
                "test-device",
                "--secret",
                "test-secret",
            ]
        )
        config = read_json(app_root(sdmc_root) / "config.json")
        require("grant_secret" not in config and "control_mode" not in config, "release config must be non-secret and mode-free")
        credentials = read_json(app_root(sdmc_root) / "credentials.json")
        require(credentials["grant_secret"] == "test-secret", "protocol probe must isolate credentials")
        compatibility = read_json(app_root(sdmc_root) / "compatibility.json")
        require(compatibility["status"] == "pending", "new environment must await compatibility confirmation")
        setup = read_json(app_root(sdmc_root) / "setup.json")
        require(setup["phase"] == "unconfigured", "protocol init must not take control")
        request_id = run_next(
            [
                PYTHON,
                "tools/protocol_probe.py",
                "request",
                "--root",
                str(sdmc_root),
                "--type",
                "status",
            ]
        ).stdout.strip()
        pending = read_json(app_root(sdmc_root) / "inbox" / "pending" / f"{request_id}.json")
        require(pending["type"] == "status", "probe must write a release status request atomically")


def verify_playwise_package(*, timeout: float = DEFAULT_TIMEOUT) -> None:
    run_next = deadline_runner(timeout)
    with tempfile.TemporaryDirectory(prefix="ptc-test-package-") as tmp_dir:
        root = Path(tmp_dir)
        out = root / "playwise"
        zip_path = root / "playwise.zip"
        nro = root / "pctc.nro"
        overlay = root / "playwise.ovl"
        exefs = root / "exefs.nsp"
        net_exefs = root / "net-exefs.nsp"
        lan_web = root / "index.html.gz"
        font = root / "emoji.ttf"
        manifest = root / "release-manifest.json"
        lan_web_bytes = gzip.compress(b"<html><title>PlayWise LAN</title></html>", mtime=0)
        nro.write_bytes(b"nro")
        overlay.write_bytes(b"ovl")
        exefs.write_bytes(b"nsp")
        net_exefs.write_bytes(b"net-nsp")
        lan_web.write_bytes(lan_web_bytes)
        font.write_bytes(b"emoji_font")
        manifest.write_text(json.dumps({"schema_version": 1, "playwise_version": PLAYWISE_VERSION, "commit": "a" * 40,
            "release_id": f"playwise-{PLAYWISE_VERSION}+aaaaaaaaaaaa", "profile": "release", "protocol_version": 1,
            "recovery_version": 1, "pctl_layout_version": 1, "build": {}, "verified_environment": {}}), encoding="utf-8")
        expected_manifest = read_json(manifest)
        run_next(
            [
                PYTHON,
                "tools/build/package_sdmc.py",
                "--out",
                str(out),
                "--zip",
                str(zip_path),
                "--nro",
                str(nro),
                "--overlay",
                str(overlay),
                "--sysmodule-exefs",
                str(exefs),
                "--net-exefs",
                str(net_exefs),
                "--lan-web",
                str(lan_web),
                "--manifest",
                str(manifest),
                "--emoji-font",
                str(font),
                "--boot2",
            ]
        )
        package_app = out / APP_DIR
        require((package_app / "fonts" / "emoji.ttf").read_bytes() == b"emoji_font", "playwise package missing emoji font")
        for relative in [
            "defaults/config.json",
            "defaults/auth.json",
            "defaults/rules.json",
            "defaults/state.json",
            "defaults/compatibility.json",
            "defaults/setup.json",
            "inbox/pending",
            "inbox/processing",
            "inbox/done",
            "results",
            "logs",
            "ledger",
            "backups",
            "flags",
            "support",
        ]:
            require((package_app / relative).exists(), f"playwise package missing {relative}")
        config = read_json(package_app / "defaults" / "config.json")
        rules = read_json(package_app / "defaults" / "rules.json")
        require("grant_secret" not in config and "control_mode" not in config, "release config must contain neither secrets nor legacy modes")
        require(config.get("update_check_on_startup") is True, "release default config must enable update_check_on_startup")
        require(
            rules.get("version") == 2
            and rules.get("bedtime_holiday_mode") == "custom"
            and rules.get("bedtime_makeup_mode") == "custom"
            and "bedtime_makeup_enabled" in rules
            and "bedtime_makeup_start_minute" in rules
            and "bedtime_makeup_end_minute" in rules,
            "release defaults must use the complete bedtime v2 field names",
        )
        require(not (package_app / "credentials.json").exists(), "package must generate credentials on the device")
        require(read_json(package_app / "defaults" / "setup.json")["phase"] == "unconfigured", "package must not take control before setup")
        require(read_json(package_app / "build.json") == expected_manifest, "package build manifest must match the generated manifest")
        artifacts = read_json(package_app / "package-artifacts.json")
        require(artifacts["schema_version"] == 1 and artifacts["release_id"] == expected_manifest["release_id"],
                "package artifact manifest must match the release identity")
        expected_artifacts = {
            "switch/playwise/pctc.nro": b"nro",
            "switch/.overlays/playwise.ovl": b"ovl",
            f"{CONTENT_DIR.as_posix()}/exefs.nsp": b"nsp",
            f"{NET_CONTENT_DIR.as_posix()}/exefs.nsp": b"net-nsp",
            "switch/playwise/web/index.html.gz": lan_web_bytes,
        }
        require(set(artifacts["artifacts"]) == set(expected_artifacts), "package artifact list must cover all runtime components")
        for artifact_name, artifact_data in expected_artifacts.items():
            entry = artifacts["artifacts"][artifact_name]
            require(entry["size"] == len(artifact_data) and entry["sha256"] == hashlib.sha256(artifact_data).hexdigest(),
                    f"package artifact digest mismatch: {artifact_name}")
        require((out / CONTENT_DIR / "flags" / "boot2.flag").exists(), "package must contain boot2.flag")
        require(not (out / NET_CONTENT_DIR / "flags" / "boot2.flag").exists(), "package must not enable LAN companion boot2.flag")
        require(not (package_app / "remote.json").exists(), "package must not seed remote.json")
        require((package_app / "handover").is_dir(), "package must materialize the hot reload handover directory")
        with zipfile.ZipFile(zip_path) as package:
            names = package.namelist()
        require("switch/playwise/handover/" in names, "playwise zip missing hot reload handover directory")
        require("switch/playwise/defaults/config.json" in names, "playwise zip missing config defaults")
        require(not any(name in names for name in (
            "switch/playwise/config.json",
            "switch/playwise/auth.json",
            "switch/playwise/rules.json",
            "switch/playwise/state.json",
            "switch/playwise/compatibility.json",
            "switch/playwise/setup.json",
        )), "playwise zip must not overwrite live runtime data")
        require(not any(name.startswith("playwise-install/") for name in names), "playwise zip must not contain installer-only files")
        require("switch/.overlays/playwise.ovl" in names, "playwise package must contain the overlay")
        require("switch/playwise/fonts/emoji.ttf" in names, "playwise zip missing emoji font")

        installed = root / "installed"
        (installed / APP_DIR).mkdir(parents=True)
        preserved = {
            "config.json": b'{"device_id":"existing"}',
            "auth.json": b'{"pin_hash":"existing"}',
            "rules.json": b'{"week":["existing"]}',
            "state.json": b'{"updated_at":123}',
            "compatibility.json": b'{"release_id":"old"}',
            "setup.json": b'{"phase":"active"}',
            "credentials.json": b'{"grant_secret":"private"}',
            "ledger/used_nonces.jsonl": b"existing-ledger\n",
            "ledger/redemption-history.jsonl": b"existing-history\n",
            "logs/old.log": b"existing-log\n",
            "backups/install_pctl_snapshot.json": b"existing-backup",
            "recovery/active/meta.json": b'{"phase":"existing"}',
        }
        for relative, data in preserved.items():
            path = installed / APP_DIR / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        old_nro = installed / APP_DIR / "pctc.nro"
        old_build = installed / APP_DIR / "build.json"
        old_nro.write_bytes(b"old-nro")
        old_build.write_bytes(b"old-build")
        shutil.copytree(out, installed, dirs_exist_ok=True)
        for relative, data in preserved.items():
            require((installed / APP_DIR / relative).read_bytes() == data,
                    f"direct overlay must preserve {relative}")
        require((installed / APP_DIR / "pctc.nro").read_bytes() == b"nro", "direct overlay must replace the Companion binary")
        require(read_json(installed / APP_DIR / "build.json") == expected_manifest,
                "direct overlay must replace build.json")
        require(read_json(installed / APP_DIR / "package-artifacts.json") == artifacts,
                "direct overlay must replace package-artifacts.json")
        require((installed / APP_DIR / "fonts" / "emoji.ttf").read_bytes() == b"emoji_font",
                "direct overlay must update emoji font")
        require((installed / CONTENT_DIR / "exefs.nsp").read_bytes() == b"nsp",
                "direct overlay must replace the sysmodule binary")
        require((installed / NET_CONTENT_DIR / "exefs.nsp").read_bytes() == b"net-nsp",
                "direct overlay must install the LAN companion binary")
        require((installed / APP_DIR / "web" / "index.html.gz").read_bytes() == lan_web_bytes,
                "direct overlay must install the LAN web bundle")
        require((installed / "switch" / ".overlays" / "playwise.ovl").read_bytes() == b"ovl",
                "direct overlay must replace the Overlay binary")

        invalid_out = root / "invalid-boot2"
        invalid = run_next(
            [
                PYTHON,
                "tools/build/package_sdmc.py",
                "--out",
                str(invalid_out),
                "--manifest",
                str(manifest),
                "--boot2",
            ],
            check=False,
        )
        require(invalid.returncode != 0, "boot2 without sysmodule must fail")
        require("--boot2 requires --sysmodule-exefs" in invalid.stderr, "boot2 failure must explain the missing sysmodule")


def write_report(path: Path, report: dict, *, replace: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    content = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if replace:
        with tempfile.TemporaryDirectory(prefix="playwise-test-report-", dir=path.parent) as directory:
            temporary = Path(directory) / "report.json"
            temporary.write_text(content, encoding="utf-8")
            temporary.replace(path)
    else:
        with path.open("x", encoding="utf-8") as stream:
            stream.write(content)


def check_record(result: CheckResult) -> dict:
    record = asdict(result)
    del record["diagnostics"]
    return record


def positive_jobs(value: str) -> int:
    count = int(value)
    if not 1 <= count <= MAX_JOBS:
        raise argparse.ArgumentTypeError(f"worker count must be between 1 and {MAX_JOBS}")
    return count


def positive_timeout(value: str) -> float:
    seconds = float(value)
    if not math.isfinite(seconds) or seconds <= 0:
        raise argparse.ArgumentTypeError("timeout must be finite and positive")
    return seconds


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run deterministic PlayWise Host regressions.")
    parallel = parser.add_mutually_exclusive_group()
    parallel.add_argument("--jobs", type=positive_jobs, default=DEFAULT_JOBS, help="parallel Python test processes")
    parallel.add_argument("--serial", action="store_const", const=1, dest="jobs", help="run Python tests one at a time")
    parser.add_argument("--timeout", type=positive_timeout, default=DEFAULT_TIMEOUT, metavar="SECONDS",
                        help="time budget per Python regression or built-in check (default: 300)")
    parser.add_argument("--node-only", action="store_true", help="run only JavaScript frontend regressions")
    parser.add_argument("--require-node", action="store_true", help="fail if a Node.js regression cannot run")
    parser.add_argument("--report", type=Path, help="write a JSON report with per-check timing and coverage")
    parser.add_argument("--replace-report", action="store_true", help="refresh an existing report used as a run cache")
    args = parser.parse_args(argv)
    if args.replace_report and args.report is None:
        parser.error("--replace-report requires --report")
    if args.report is not None and args.report.exists() and not args.replace_report:
        parser.error(f"report already exists: {args.report}")

    results: list[CheckResult] = []
    started = time.monotonic()
    failed_check = None
    try:
        run_python_regressions(jobs=args.jobs, timeout=args.timeout, require_node=args.require_node,
                               node_only=args.node_only, results=results)
    except Exception as error:
        if not results:
            result = CheckResult("Python regression preflight", "failed", round(time.monotonic() - started, 6),
                                 detail=str(error))
            results.append(result)
            report_check(result)
        failed_check = "Python regressions"

    if not args.node_only:
        for name, check in (("protocol smoke", verify_protocol_smoke), ("playwise package", verify_playwise_package)):
            if failed_check:
                result = CheckResult(name, "not_run", 0, detail=f"  Blocked by {failed_check}")
            else:
                result, error = measure_check(name, partial(check, timeout=args.timeout))
                if error is not None:
                    failed_check = name
            results.append(result)
            report_check(result)

    elapsed = round(time.monotonic() - started, 6)
    if args.report is not None:
        try:
            write_report(args.report, {
                "schema_version": 1,
                "profile": "node" if args.node_only else "host",
                "status": "failed" if failed_check else "passed",
                "seconds": elapsed,
                "jobs": args.jobs,
                "timeout_seconds": args.timeout,
                "checks": [check_record(result) for result in results],
            }, replace=args.replace_report)
        except OSError as error:
            print(f"FAIL: could not write Host report: {error}")
            return 1
    if failed_check:
        print(f"FAIL: {failed_check} ({elapsed:.2f}s)")
        return 1
    coverage = sum(result.status == "partial" for result in results)
    label = "Node.js frontend regressions" if args.node_only else "local tests"
    detail = f", {coverage} with skips or deferrals" if coverage else ""
    print(f"PASS: {label} ({len(results)} checks{detail}, {elapsed:.2f}s)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
