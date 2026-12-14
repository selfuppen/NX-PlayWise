#!/usr/bin/env python3
"""Plan and run the PlayWise verification gates selected by repository changes."""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass, field
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import stat
import subprocess
import sys
import time
from typing import Callable
import uuid


ROOT = Path(__file__).resolve().parents[1]
PYTHON = sys.executable
PROFILES = ("quick", "daily", "release", "feature-lan")
LAN_SUITES = ("smoke", "rules", "visual", "faults", "concurrency", "c-host")
EDEN_SUITES = ("main", "plans", "school", "school-overlap", "safeguards", "dock",
               "support", "web", "notifications", "refresh", "input", "input-hold")
DEVICE_RISKS = {
    "device-ipc": "真实 pctc:u 跨进程 IPC、会话与 SD 队列原子性",
    "device-pctl": "真实 PCTL 私有协议、1952 计时、原生阻断/解除及游戏效果",
    "device-overlay": "真实 Tesla / Ultrahand Overlay、输入焦点和通知可见性",
    "device-lifecycle": "后台启动、热加载、真实休眠和物理底座切换",
    "device-lan": "真机局域网监听、配对、真实网络切换及断开恢复",
}
EDEN_ENV_KEYS = ("eden", "profile", "mcp_python", "runtime_root", "application_root", "firmware_cache", "output_root")
HOST_CACHE = Path("build/host/python-tests.json")
EDEN_NRO = Path("build/eden-test/pctc-eden.nro")
EDEN_MANIFEST = Path("build/eden-test/generated/release-manifest.json")
STANDARD_MANIFEST = Path("build/generated/release-manifest.json")


def git(root: Path, *args: str) -> bytes:
    result = subprocess.run(["git", *args], cwd=root, capture_output=True, check=False)
    if result.returncode:
        raise ValueError(result.stderr.decode("utf-8", errors="replace").strip())
    return result.stdout


def git_paths(result: bytes) -> list[str]:
    return [os.fsdecode(path) for path in result.split(b"\0") if path]


def diff_rows(root: Path, source: str, *revisions: str) -> list[dict]:
    tokens = iter(git_paths(git(root, "diff", "--no-ext-diff", "--name-status", "-z",
                               "--find-renames", *revisions, "--")))
    rows = []
    for status in tokens:
        paths = [next(tokens)]
        if status.startswith(("R", "C")):
            paths.append(next(tokens))
        rows.append({"source": source, "status": status, "paths": paths})
    return rows


def file_identity(path: Path) -> tuple[str, str]:
    try:
        mode = path.lstat().st_mode
    except FileNotFoundError:
        return "missing", ""
    if stat.S_ISLNK(mode):
        return "link", hashlib.sha256(os.fsencode(os.readlink(path))).hexdigest()
    if not stat.S_ISREG(mode):
        raise ValueError(f"无法为工作区非普通文件计算身份：{path}")
    with path.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    return ("executable" if mode & 0o111 else "file"), digest


def read_git_snapshot(root: Path, base: str | None = None) -> dict:
    """Return the changes and an exact content fingerprint for this checkout."""
    head = git(root, "rev-parse", "--verify", "HEAD^{commit}").decode("ascii").strip()
    base_commit = (git(root, "rev-parse", "--verify", "--end-of-options", f"{base}^{{commit}}")
                   .decode("ascii").strip() if base else head)
    rows = diff_rows(root, "committed", base_commit, head) if base_commit != head else []
    rows += diff_rows(root, "staged", "--cached")
    rows += diff_rows(root, "working-tree")
    untracked = git_paths(git(root, "ls-files", "--others", "--exclude-standard", "-z"))
    rows.extend({"source": "untracked", "status": "??", "paths": [path]} for path in untracked)

    # The index preserves staged bytes even if an unstaged edit cancels them.
    # Compare actual checkout bytes so ignored build artifacts cannot alter the identity.
    index = git(root, "ls-files", "--stage", "-z")
    tracked = {entry.partition(b"\t")[2] for entry in index.split(b"\0") if entry}
    paths = sorted(tracked | {os.fsencode(path) for path in untracked})
    fingerprint = hashlib.sha256(b"playwise-workspace-v1\0" + head.encode("ascii") + b"\0" + index)
    for encoded in paths:
        kind, digest = file_identity(root / os.fsdecode(encoded))
        fingerprint.update(encoded + b"\0" + kind.encode("ascii") + b"\0" + digest.encode("ascii") + b"\0")
    return {"head": head, "base": base_commit, "base_ref": base, "workspace_sha256": fingerprint.hexdigest(),
            "dirty": any(row["source"] != "committed" for row in rows), "changes": rows}


def explicit_paths(paths: list[str], root: Path) -> list[str]:
    normalized = []
    for value in paths:
        if Path(value).is_absolute():
            try:
                value = Path(os.path.abspath(value)).relative_to(root).as_posix()
            except ValueError as error:
                raise ValueError(f"路径必须在仓库内：{value}") from error
        path = PurePosixPath(value.replace("\\", "/"))
        if path.is_absolute() or ".." in path.parts or path.parts[:1] == (".git",) or not path.parts:
            raise ValueError(f"请提供仓库相对路径：{value}")
        normalized.append(path.as_posix())
    return sorted(set(normalized))


def path_impact(path: str) -> set[str]:
    name = PurePosixPath(path).name
    if path.startswith("docs/") or path in {"docs", "README.md", "README_en.md", "tools/README.md", "CLAUDE.md", "LICENSE"}:
        return {"docs"}
    if path in {"AGENTS.md", ".gitignore"}:
        return {"unknown"}
    if path.startswith("tools/ptc_frontend/lan/") or path in {"tools/ptc_frontend/lan", "tools/build/build_lan_web.py",
                                                           "tools/build/lan_preview.py"}:
        tags = {"lan-page", "lan-addon"}
        if name in {"app.js", "rules_preview.js", "build_lan_web.py", "lan_preview.py"}:
            tags.update(("lan-rules", "lan-c-host"))
        if name in {"app.js", "crypto.js", "build_lan_web.py", "lan_preview.py"}:
            tags.add("lan-network")
        return tags
    if path.startswith("tests/frontend/lan/") or path in {"tests/frontend/run_lan_browser.py", "tests/frontend/lan_browser.mjs"}:
        if name.startswith("c_host"):
            return {"package", "lan-c-host"}
        if name in {"rules.mjs", "visual.mjs", "smoke.mjs"}:
            return {"python", {"rules.mjs": "lan-rules", "visual.mjs": "lan-page", "smoke.mjs": "lan-smoke"}[name]}
        if name in {"faults.mjs", "concurrency.mjs"}:
            return {"python", "lan-faults"}
        return {"package", "lan-page", "lan-rules", "lan-network"}
    if path == "tests/frontend/test_lan_web.py":
        return {"python", "lan-page", "lan-rules"}
    if path in {"tools/build/package_net_addon.py", "platform/lan_remote.c", "platform/lan_remote.h",
                "companion/nro/nro_lan_remote.c", "companion/nro/ui_render_overlay_lan.c",
                "common/protocol/remote_auth.c", "common/protocol/remote_auth.h"} or path.startswith("net_companion/"):
        return {"package", "lan-page", "lan-rules", "lan-network", "lan-addon", "device-lan"}
    if path.startswith("tests/net_companion/") or name in {"test_net_companion.c", "test_net_fuzz.c",
                                                         "test_lan_remote.c", "test_remote_auth.c"}:
        return {"package", "lan-network", "device-lan"}
    if path.startswith("tools/ptc_frontend/") or path in {"tools/ptc_frontend_server.py",
                                                        "tools/build/build_ptc_standalone.py"}:
        tags = {"python", "eden:web"}
        if path.startswith("tools/ptc_frontend/") or name == "build_ptc_standalone.py":
            tags.add("package")
        return tags
    if path.startswith("tests/frontend/"):
        return {"python", "eden:web"}
    if path == "Makefile" or path.startswith(("docker/", ".github/workflows/")) or (
            path.startswith("tools/build/") and name.startswith(("package_", "generate_release_manifest", "playwise_version"))):
        return {"package"}
    if path == "tools/package_remote.py":
        return {"package"}
    if path.startswith(("tools/device/", "tools/lab/", "tools/qualification/", "tools/install/")):
        return {"python", "device-lifecycle"}
    if path.startswith("tools/automation/eden_") or path.startswith("tests/devkit/test_eden_"):
        return {"python"} | eden_impact(path)
    if path.startswith("tests/runtime_resources/") or path in {"tools/build/runtime_resource_report.py",
                                                              "tests/devkit/test_runtime_resource_report.py"}:
        return {"package"}
    if path.startswith(("tools/", "tests/")) and (path.endswith(".py") or path == "tools/catalog.json"):
        return {"python"}
    if path.startswith(("common/", "companion/", "sysmodule/", "platform/", "data/",
                        "tests/", "third_party/", "device_lab/", "usage_probe/")):
        tags = {"package"} | eden_impact(path)
        if path.startswith("companion/overlay/"):
            tags.add("device-overlay")
        if path.startswith(("sysmodule/", "platform/switch/", "common/protocol/", "device_lab/",
                            "usage_probe/")) or name.startswith(("switch_ipc", "transport_", "file_protocol")):
            tags.update(("device-ipc", "device-pctl"))
        if path.startswith(("sysmodule/", "platform/switch/", "device_lab/")) or any(
                part in name for part in ("hot_reload", "online_update", "dock", "time_provider", "update_install")):
            tags.add("device-lifecycle")
        if path.startswith(("common/rules/", "common/time/", "common/protocol/")) or name in {
                "sysmodule_requests.c", "sysmodule_storage.c", "calendar_store.c", "install_defaults.c"}:
            tags.update(("lan-rules", "lan-c-host", "device-pctl"))
        return tags
    return {"unknown"}


def eden_impact(path: str) -> set[str]:
    name = PurePosixPath(path).name
    suites = set()
    if name in {"eden_runner.py", "test_eden_runner.py", "eden_runtime.py", "test_eden_runtime.py",
                "eden_mcp_bridge.py", "eden_runtime_cleanup.ps1", "eden_runtime.c", "eden_runtime.h"}:
        suites.update(EDEN_SUITES)
    if path.startswith(("common/rules/", "data/")) or any(word in name for word in (
            "plan", "calendar", "bedtime", "school", "rules", "safeguard")):
        suites.update(("plans", "school", "school-overlap", "safeguards"))
    if any(word in name for word in ("backup", "support", "online_update", "hot_reload", "install", "recovery")):
        suites.add("support")
    if any(word in name for word in ("pairing", "token", "grant", "offline_html", "eden_web")):
        suites.add("web")
    if any(word in name for word in ("dock", "time_client")):
        suites.add("dock")
    if any(word in name for word in ("notification", "reason_", "brief_notice")):
        suites.add("notifications")
    if any(word in name for word in ("refresh", "result_poll", "status_state", "render_gate")):
        suites.add("refresh")
    if any(word in name for word in ("input", "ui_theme", "ui_language", "ui_text", "hit_test", "layout", "touch")):
        suites.update(("input", "input-hold"))
    return {f"eden:{suite}" for suite in suites}


@dataclass
class Stage:
    id: str
    reason: str
    argv: list[str] = field(default_factory=list)
    status: str = "planned"
    seconds: float | None = None
    returncode: int | None = None
    depends_on: list[str] = field(default_factory=list)
    covers: list[str] = field(default_factory=list)
    details: dict = field(default_factory=dict)


def python(script: str, *args: str) -> list[str]:
    return [PYTHON, "-X", "utf8", script, *args]


def devkit_flags(args: argparse.Namespace) -> list[str]:
    flags = []
    for name in ("port", "user", "container_path"):
        value = getattr(args, name)
        if value is not None:
            flags.extend(("--" + name.replace("_", "-"), str(value)))
    if args.identity is not None:
        flags.extend(("--identity", "<provided>"))
    return flags


def eden_settings(config: Path | None) -> tuple[dict[str, Path], str | None]:
    if config is None:
        return {}, None
    try:
        value = json.loads(config.read_text(encoding="utf-8"))
        required = set(EDEN_ENV_KEYS)
        if not isinstance(value, dict) or not required <= value.keys() <= required | {"mcp_site"}:
            raise ValueError("需要键 " + ", ".join(EDEN_ENV_KEYS) + "，可选 mcp_site")
        if any(not isinstance(item, str) or not Path(item).is_absolute() for item in value.values()):
            raise ValueError("各路径必须为绝对路径")
        settings = {key: Path(item) for key, item in value.items()}
        if os.name != "nt" or not shutil.which("pwsh"):
            raise ValueError("共享运行环境需要 Windows 和 PowerShell 7（pwsh）")
        for key in ("eden", "mcp_python"):
            if not settings[key].is_file():
                raise ValueError(f"{key} 文件缺失")
        profile = settings["profile"]
        if not (profile / "config/qt-config.ini").is_file() or any(
                not (profile / name).is_dir() for name in ("keys", "nand/system/Contents")):
            raise ValueError("Eden profile 缺少配置、密钥目录或固件目录")
        if "mcp_site" in settings and not settings["mcp_site"].is_dir():
            raise ValueError("mcp_site 目录缺失")
        if settings["eden"].drive.lower() != settings["application_root"].drive.lower():
            raise ValueError("application_root 与 Eden 可执行文件须在同卷")
        return settings, None
    except (OSError, ValueError) as error:
        return {}, str(error)


def build_plan(args: argparse.Namespace, root: Path, git_info: dict, output: Path) -> dict:
    profile = args.profile
    explicit = explicit_paths(args.path, root)
    detected = sorted({path for row in git_info["changes"] for path in row["paths"]})
    paths = explicit if args.command == "plan" and explicit else sorted(set(explicit + detected))
    impacts = {path: sorted(path_impact(path)) for path in paths}
    domains = {domain for impact in impacts.values() for domain in impact}
    # A clean release without a scoped change set must still verify the release surfaces.
    broad = "unknown" in domains or (profile == "release" and not paths)
    if broad:
        domains.update(("package", "lan-page", "lan-rules", "lan-network", *DEVICE_RISKS))
        domains.update(f"eden:{suite}" for suite in EDEN_SUITES)
    explicit_lan = profile == "feature-lan" or args.lan
    if explicit_lan:
        domains.update(("lan-page", "lan-rules", "lan-network", "device-lan", "lan-addon"))
    lan = {domain for domain in domains if domain.startswith("lan-")}
    addon = "lan-addon" in domains
    release = profile == "release"
    package = profile != "quick" and (release or bool({"package", "lan-addon", "lan-network", "lan-c-host"} & domains))
    host = not package and (bool(domains - {"docs"}) or not paths)
    stages = []
    if package:
        flags = ["--release", "--clean"] if release else []
        if addon:
            flags.append("--with-net-companion")
        reason = ("发布包组需全清理并经统一入口构建、校验" if release else
                  "C/NRO/Overlay、打包或局域网扩展变更需统一 devkitPro 门禁")
        if broad:
            reason += "。影响范围未知或无发布差异，扩大验证"
        stages.append(Stage("package", reason, python("tools/package_remote.py", *flags, *devkit_flags(args)),
                            covers=["host-python", "docs-integrity", "eden-nro", *(["lan-addon"] if addon else [])]))
        stages.append(Stage("host-node", "仅当本次容器 Host 报告缺少 Node 检查时在本机补齐",
                            python("tools/test.py", "--node-only", "--require-node", "--report", str(output / "host-node.json")),
                            depends_on=["package"]))
        stages.append(Stage("eden-nro", "统一打包入口包含 Eden NRO 构建和校验", depends_on=["package"]))
    elif host:
        host_flags = ["--require-node"] if lan or "eden:web" in domains else []
        stages.append(Stage("host-python", "Python、协议与确定性前端检查",
                            python("tools/test.py", *host_flags, "--report", str(output / "host.json")),
                            covers=["docs-integrity"]))
    else:
        stages.append(Stage("docs-integrity", "文档变更只需本地链接、锚点和索引检查",
                            python("tests/devkit/test_docs_integrity.py")))
    if profile == "quick":
        if {"package", "lan-addon"} & domains:
            stages.append(Stage("package", "快速档仅提供 Host 反馈，完整验证走 daily 或 release", status="not_executed"))
        stages.append(Stage("eden-nro", "快速档不构建 Eden NRO", status="not_executed"))

    if lan and profile != "quick":
        suites = ["smoke"]
        if "lan-page" in domains:
            suites.append("visual")
        if "lan-rules" in domains:
            suites.append("rules")
        if {"lan-network", "lan-faults"} & domains:
            suites.extend(("faults", "concurrency"))
        if {"lan-network", "lan-c-host"} & domains:
            suites.append("c-host")
        suites = [suite for suite in LAN_SUITES if suite in suites]
        browser_args = [str(args.node_modules.resolve())] if args.node_modules else []
        browser_args += [value for suite in suites for value in ("--suite", suite)]
        browser_args += ["--report", str(output / "lan-browser.json")]
        if "c-host" in suites:
            browser_args += devkit_flags(args)
            if args.ssh:
                browser_args.append("--ssh")
        stages.append(Stage("lan-browser", "局域网影响选择一组去重浏览器场景",
                            python("tests/frontend/run_lan_browser.py", *browser_args),
                            depends_on=["package", "host-node"] if package else ["host-python"],
                            details={"suites": suites}))
    elif lan:
        stages.append(Stage("lan-browser", "快速档不启动浏览器，完整局域网验证走 daily 或 feature lan",
                            status="not_executed"))

    if addon and package:
        stages.append(Stage("lan-addon", "同一打包入口构建和校验独立局域网附加包", depends_on=["package"]))
    elif broad and release:
        stages.append(Stage("lan-addon", "范围扩大时需要 --lan 或明确影响 LAN 产物的路径才构建附加包",
                            status="not_required"))

    if release:
        settings, error = eden_settings(args.eden_config)
        suites = [suite for suite in EDEN_SUITES if suite == "main" or f"eden:{suite}" in domains]
        for suite in suites:
            reason = ("主流程包含 smoke，合并入口烟测" if suite == "main" else f"覆盖受影响的 Eden {suite} 场景")
            stage = Stage(f"eden:{suite}", reason, depends_on=["eden-nro", "host-node"], details={"suite": suite})
            if not settings:
                stage.status = "precondition_not_met" if error else "not_executed"
                stage.details["precondition"] = error or "未提供 --eden-config"
            else:
                suite_out = settings["output_root"] / suite
                stage.argv = python("tools/automation/eden_runner.py", "run", "--runtime-mode", "shared",
                                    "--suite", suite, "--timeout", "1200" if suite == "main" else "600")
                for key, path in settings.items():
                    if key != "output_root":
                        stage.argv.extend(("--" + key.replace("_", "-"), str(path)))
                if args.eden_min_commit_mib is not None:
                    stage.argv.extend(("--min-commit-mib", str(args.eden_min_commit_mib)))
                if args.eden_previous_root is not None:
                    previous = args.eden_previous_root.resolve() / suite
                    if previous.is_dir():
                        stage.argv.extend(("--previous-run", str(previous)))
                        if args.eden_rerun:
                            stage.argv.append("--rerun")
                    else:
                        stage.details["previous_run"] = "指定的批次根目录没有本场景证据"
                stage.argv.extend(("--out", str(suite_out)))
                stage.details["output"] = str(suite_out)
                if suite_out.exists():
                    stage.status = "precondition_not_met"
                    stage.details["precondition"] = "Eden 场景输出必须使用全新目录"
            stages.append(stage)
    else:
        stages.append(Stage("eden-scenarios", "按日常策略未执行模拟器业务场景", status="not_executed"))
        if not package and profile != "quick":
            stages.append(Stage("eden-nro", "当前范围无需构建 Eden NRO", status="not_required"))

    risks = [risk for risk in DEVICE_RISKS if risk in domains]
    if risks or release:
        stages.append(Stage("real-device", "真机验证和资格需独立安排，本入口无设备操作",
                            status="not_executed", details={"risks": {risk: DEVICE_RISKS[risk] for risk in risks}}))
    return {"schema_version": 1, "kind": "playwise-verification", "mode": "plan", "profile": profile,
            "git": git_info, "scope": {"paths": paths, "explicit_paths": explicit, "domains": sorted(domains),
                                       "path_impact": impacts, "conservative": broad},
            "stages": [asdict(stage) for stage in stages]}


def guard_source(root: Path, expected: dict) -> bool:
    return read_git_snapshot(root)["workspace_sha256"] == expected["workspace_sha256"]


def file_stamp(path: Path) -> tuple[int, int, int, int] | None:
    try:
        info = path.stat()
        return info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns
    except FileNotFoundError:
        return None


def read_evidence(path: Path) -> dict:
    value = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(value, dict) or type(value.get("schema_version")) is not int or value["schema_version"] != 1:
        raise ValueError("子报告 schema 无效")
    return value


def validate_host_report(value: dict) -> None:
    if (value.get("profile") not in {"host", "node"} or value.get("status") not in {"passed", "failed"}
            or not isinstance(value.get("checks"), list) or not value["checks"]):
        raise ValueError("Host 子报告缺少档位或检查结果")
    names = set()
    failed = False
    for check in value["checks"]:
        if (not isinstance(check, dict) or not isinstance(check.get("name"), str)
                or not check["name"] or check["name"] in names):
            raise ValueError("Host 子报告检查项无效")
        names.add(check["name"])
        for key in ("skips", "deferred"):
            if not isinstance(check.get(key), list) or not all(isinstance(item, str) for item in check[key]):
                raise ValueError(f"Host 子报告缺少 {key} 检查记录")
        status, code = check.get("status"), check["returncode"]
        if code is not None and type(code) is not int:
            raise ValueError("Host 检查退出码无效")
        if status in ("passed", "partial"):
            expected = "partial" if check["skips"] or check["deferred"] else "passed"
            if status != expected or code != 0:
                raise ValueError("Host 检查状态与覆盖或退出码冲突")
        elif status in ("failed", "not_run"):
            if code == 0 or (status == "not_run" and code is not None):
                raise ValueError("Host 失败或未执行检查的退出码无效")
            failed = True
        else:
            raise ValueError("Host 检查状态无效")
    if failed != (value["status"] == "failed"):
        raise ValueError("Host 汇总与检查结果冲突")


def read_host_report(path: Path, profile: str) -> dict:
    value = read_evidence(path)
    validate_host_report(value)
    if value["profile"] != profile:
        raise ValueError("Host 子报告档位不符")
    return value


def node_gaps(report: dict) -> bool:
    return any("node" in item.lower() for check in report["checks"] for item in check["skips"] + check["deferred"])


def artifact_identity(root: Path, manifest_path: Path) -> dict:
    manifest = read_evidence(root / manifest_path)
    if not isinstance(manifest.get("release_id"), str) or not isinstance(manifest.get("commit"), str):
        raise ValueError("构建 manifest 缺少发布身份")
    return {"manifest": manifest, "manifest_sha256": file_identity(root / manifest_path)[1],
            "release_id": manifest["release_id"]}


def package_artifacts(root: Path, manifest: dict, release: bool, addon: bool) -> list[dict]:
    version = manifest["playwise_version"]
    packages = ["playwise"]
    if release:
        packages.extend(("playwise-complete", "playwise-device-lab"))
    if addon:
        packages.append("playwise-net-addon")
    result = []
    for name in packages:
        path = Path("build/packages") / f"{name}-{version}.zip"
        digest = file_identity(root / path)[1]
        if not digest:
            raise ValueError(f"打包报告缺少本轮产物 {path.as_posix()}")
        result.append({"path": path.as_posix(), "sha256": digest})
    return result


def child_report(stage: dict, root: Path) -> None:
    stage_id = stage["id"]
    details, argv = stage["details"], stage["argv"]
    if stage_id in ("host-python", "host-node", "lan-browser"):
        evidence = Path(argv[argv.index("--report") + 1])
        report = (read_host_report(evidence, "node" if stage_id == "host-node" else "host")
                  if stage_id != "lan-browser" else read_evidence(evidence))
        details["report"] = report
        details["report_sha256"] = file_identity(evidence)[1]
        if stage_id == "lan-browser":
            check = report.get("browser_check", {})
            if check.get("status") == "failed":
                stage["status"] = "precondition_not_met"
                details["precondition"] = check.get("reason")
            elif report.get("status") == "passed":
                suites = report["suites"]
                if (check.get("status") != "passed" or [item["suite"] for item in suites] != details["suites"]
                        or any(item["status"] != "passed" or type(item["exit_code"]) is not int
                               or item["exit_code"] != 0 for item in suites)):
                    raise ValueError("浏览器通过范围与计划不符")
        elif report["status"] == "passed" and stage["status"] == "passed":
            if any(check["skips"] or check["deferred"] for check in report["checks"]):
                stage["status"] = "partial"
        if report["status"] != "passed" and stage["status"] == "passed":
            stage["status"] = "failed"
    elif stage_id.startswith("eden:"):
        evidence = Path(details["output"])
        preparation = evidence / "preparation.json"
        if preparation.is_file():
            report = read_evidence(preparation)
            if report.get("status") == "precondition_not_met":
                details["preparation"] = report
                details["precondition"] = report.get("error")
                stage["status"] = "precondition_not_met"
                return
        summary_file = evidence / "summary.json"
        report = read_evidence(summary_file)
        identity_file = evidence / "identity.json"
        identity = read_evidence(identity_file)
        details["report"] = report
        details["report_sha256"] = file_identity(summary_file)[1]
        details["identity_sha256"] = file_identity(identity_file)[1]
        details["evidence_manifest_sha256"] = file_identity(evidence / "evidence-manifest.json")[1]
        manifest_sha256 = file_identity(root / EDEN_MANIFEST)[1]
        if (not details["evidence_manifest_sha256"] or report.get("suite") != details["suite"]
                or identity.get("nro_sha256") != file_identity(root / EDEN_NRO)[1]
                or file_identity(evidence / "artifacts/manifest.json")[1] != manifest_sha256
                or identity.get("manifest") != read_evidence(root / EDEN_MANIFEST)):
            raise ValueError("Eden 缺少封存证据或场景身份不一致")
        details["nro_sha256"] = identity["nro_sha256"]
        details["manifest_sha256"] = manifest_sha256
        if stage["status"] == "passed" and report.get("overall") != "pass":
            stage["status"] = "failed"


def run_command(argv: list[str], root: Path) -> int:
    return subprocess.run(argv, cwd=root, stdout=sys.stderr, check=False).returncode


def verification_outcome(profile: str, stages: list[dict], changed: bool) -> tuple[str, bool]:
    if not stages or any(stage["status"] == "planned" for stage in stages):
        raise ValueError("执行报告缺少完成的阶段")
    if changed or any(stage["status"] in {"failed", "blocked"} for stage in stages):
        return "failed", False
    if any(stage["status"] == "precondition_not_met" or
           (stage["status"] == "not_executed" and stage["id"].startswith("eden:")) for stage in stages):
        return "partial", False
    if any(stage["status"] in {"partial", "not_executed"} and (
            stage["id"] not in {"eden-nro", "eden-scenarios", "real-device"} or profile == "release")
           for stage in stages):
        return "partial", True
    return "passed", True


def execute_plan(plan: dict, root: Path, *, identity: Path | None = None,
                 run: Callable[[list[str], Path], int] = run_command) -> dict:
    plan["mode"] = "run"
    outcomes = {}
    changed = not guard_source(root, plan["git"])
    cache = root / HOST_CACHE
    host_report = None
    for stage in plan["stages"]:
        stage_id = stage["id"]
        outcomes[stage_id] = stage
        if stage["status"] != "planned":
            continue
        reasons = [name for name in stage["depends_on"] if outcomes[name]["status"] not in
                   {"passed", "covered", "partial"}]
        if changed or reasons:
            stage["status"] = "blocked"
            stage["details"]["blocked_by"] = ["workspace_changed"] if changed else reasons
            continue
        argv = stage["argv"]
        if not argv or (stage_id == "host-node" and host_report is not None and not node_gaps(host_report)):
            stage["status"] = "covered"
            stage["details"]["executed_by"] = "package"
            if stage_id == "eden-nro":
                stage["details"].update(outcomes["package"]["details"]["eden"])
                stage["status"] = "passed"
            elif stage_id == "lan-addon":
                stage["details"]["artifacts"] = [item for item in outcomes["package"]["details"]["artifacts"]
                                                  if "/playwise-net-addon-" in item["path"]]
                stage["status"] = "passed"
            continue
        if stage_id.startswith("eden:") and any(not (root / path).is_file() for path in (EDEN_NRO, EDEN_MANIFEST)):
            stage["status"] = "precondition_not_met"
            stage["details"]["precondition"] = "缺少本轮已验证的 Eden NRO 或 manifest"
            continue
        command = list(argv)
        if "--identity" in command and identity is not None:
            command[command.index("--identity") + 1] = str(identity.resolve())
        before = file_stamp(cache) if stage_id == "package" else None
        started = time.monotonic()
        print(f"▶ {stage_id}  {stage['reason']}", file=sys.stderr, flush=True)
        try:
            status = run(command, root)
            stage["returncode"] = status
            stage["status"] = "passed" if status == 0 else "failed"
        except OSError as error:
            stage["status"] = "failed"
            stage["details"]["error"] = type(error).__name__
        stage["seconds"] = round(time.monotonic() - started, 6)
        try:
            if stage_id == "package":
                after = file_stamp(cache)
                if after is not None and after != before:
                    host_report = read_host_report(cache, "host")
                    stage["details"]["host_report"] = host_report
                    stage["details"]["host_report_sha256"] = file_identity(cache)[1]
                    if host_report["status"] != "passed" and stage["status"] == "passed":
                        raise ValueError("统一打包成功但本轮容器 Host 报告记录失败")
                elif stage["status"] == "passed":
                    raise ValueError("缺少本轮容器 Host 证明或报告未刷新")
                if stage["status"] == "passed":
                    details = stage["details"]
                    details.update(artifact_identity(root, STANDARD_MANIFEST))
                    details["eden"] = artifact_identity(root, EDEN_MANIFEST)
                    details["eden"]["nro_sha256"] = file_identity(root / EDEN_NRO)[1]
                    for manifest in (details["manifest"], details["eden"]["manifest"]):
                        if manifest["commit"] != plan["git"]["head"]:
                            raise ValueError("构建 manifest 的 Git 提交与本轮不一致")
                    details["artifacts"] = package_artifacts(root, details["manifest"], "--release" in argv,
                                                             "--with-net-companion" in argv)
                    if not details["eden"]["nro_sha256"]:
                        raise ValueError("打包返回成功但缺少 Eden NRO")
            else:
                child_report(stage, root)
        except (OSError, ValueError, KeyError, TypeError) as error:
            if stage["status"] == "passed":
                stage["status"] = "failed"
            stage["details"]["evidence_error"] = str(error)
        changed = not guard_source(root, plan["git"])
    end = read_git_snapshot(root)
    plan["git_end"] = {"head": end["head"], "workspace_sha256": end["workspace_sha256"]}
    plan["workspace_changed"] = changed or end["workspace_sha256"] != plan["git"]["workspace_sha256"]
    plan["status"], plan["gate_complete"] = verification_outcome(
        plan["profile"], plan["stages"], plan["workspace_changed"])
    return plan


def write_report(path: Path, report: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8", newline="\n") as stream:
        stream.write(json.dumps(report, ensure_ascii=True, indent=2) + "\n")
    if json.loads(path.read_text(encoding="utf-8")) != report:
        raise ValueError("验证报告读回不一致")


def display(report: dict) -> None:
    print(f"PlayWise {report['profile']} · {report.get('status', report['mode'])}")
    print(f"HEAD {report['git']['head']}  工作区 {report['git']['workspace_sha256']}")
    paths = report["scope"]["paths"]
    if paths:
        for path in paths:
            print(f"  {path}")
    else:
        print("  没有检测到变更路径")
    for stage in report["stages"]:
        seconds = f"  {stage['seconds']:.2f}s" if stage["seconds"] is not None else ""
        print(f"[{stage['status']}] {stage['id']}{seconds}  {stage['reason']}")
        details = stage["details"]
        for key in ("precondition", "evidence_error", "error"):
            if key in details:
                print(f"  {details[key]}")
        for message in details.get("risks", {}).values():
            print(f"  {message}")
        host = details.get("host_report") or (details.get("report") if stage["id"].startswith("host-") else None)
        if host:
            for check in host["checks"]:
                for gap in check["skips"] + check["deferred"]:
                    print(f"  {check['name']}: {gap}")
        if stage["covers"]:
            print("  同一入口已包含 " + ", ".join(stage["covers"]))
        if report["mode"] == "plan" and stage["argv"]:
            print(f"  {subprocess.list2cmdline(stage['argv'])}")
    if report.get("workspace_changed"):
        print("工作区在验证期间改变，结果需要按新的来源身份复核。")


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    options = argparse.ArgumentParser(add_help=False)
    options.add_argument("--base", help="compare commits from REF through HEAD and include current Git changes")
    options.add_argument("--path", action="append", default=[], help="explicit path (repeatable); additive when running")
    options.add_argument("--json", action="store_true", help="write JSON to stdout")
    options.add_argument("--report", type=Path, help="write a new JSON report")
    options.add_argument("--lan", action="store_true", help="explicitly include the LAN addon and selected browser checks")
    options.add_argument("--node-modules", type=Path, help="directory containing Playwright, forwarded to the browser runner")
    options.add_argument("--eden-config", type=Path, help="shared Eden environment JSON for release")
    options.add_argument("--eden-previous-root", type=Path, help="explicit root containing previously sealed suite directories")
    options.add_argument("--eden-rerun", action="store_true", help="explicitly rerun despite equivalent previous evidence")
    options.add_argument("--eden-min-commit-mib", type=int, help="Eden minimum Windows system commit headroom in MiB")
    options.add_argument("--identity", type=Path, help="existing SSH key, argument redacted in the report")
    options.add_argument("--port", type=int, help="devkitPro SSH port")
    options.add_argument("--user", help="devkitPro SSH user")
    options.add_argument("--container-path", type=PurePosixPath, help="absolute repository mount in devkitPro")
    options.add_argument("--ssh", action="store_true", help="use loopback SSH for LAN c-host on POSIX")
    commands = parser.add_subparsers(dest="command", required=True)
    preview = commands.add_parser("plan", parents=[options], help="show gates without executing them")
    preview.add_argument("--profile", choices=PROFILES, default="daily")
    for profile in PROFILES[:-1]:
        command = commands.add_parser(profile, parents=[options])
        command.set_defaults(profile=profile)
    feature = commands.add_parser("feature", parents=[options])
    feature.add_argument("name", choices=("lan",))
    feature.set_defaults(profile="feature-lan")
    args = parser.parse_args(argv)
    if args.eden_config is not None and args.profile != "release":
        parser.error("--eden-config requires the release profile")
    if args.eden_config is None and (args.eden_previous_root is not None or args.eden_rerun
                                     or args.eden_min_commit_mib is not None):
        parser.error("Eden options require --eden-config")
    if args.eden_rerun and args.eden_previous_root is None:
        parser.error("--eden-rerun requires --eden-previous-root")
    if args.eden_previous_root is not None and not args.eden_previous_root.is_dir():
        parser.error("--eden-previous-root must be an existing directory")
    if args.eden_min_commit_mib is not None and args.eden_min_commit_mib <= 0:
        parser.error("--eden-min-commit-mib must be positive")
    if args.port is not None and not 0 < args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    if args.container_path is not None and not args.container_path.is_absolute():
        parser.error("--container-path must be absolute")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    preview = args.command == "plan"
    output = ROOT / "build" / "verify" / ("plan" if preview else uuid.uuid4().hex)
    destination = args.report or (None if preview else output / "report.json")
    try:
        if destination is not None and destination.exists():
            raise ValueError(f"验证报告必须使用新路径：{destination}")
        report = build_plan(args, ROOT, read_git_snapshot(ROOT, args.base), output)
        if not preview:
            execute_plan(report, ROOT, identity=args.identity)
        if destination is not None:
            write_report(destination, report)
    except (OSError, ValueError) as error:
        print(f"验证入口失败：{error}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(report, ensure_ascii=True, indent=2))
    else:
        display(report)
        if destination is not None:
            print(f"报告 {destination}")
    return int(not preview and not report["gate_complete"])


if __name__ == "__main__":
    raise SystemExit(main())
