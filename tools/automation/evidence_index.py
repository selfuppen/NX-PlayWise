#!/usr/bin/env python3
"""Create or recheck a redacted index of existing PlayWise verification evidence."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import re
import sys
from zipfile import BadZipFile


ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.verify import (DEVICE_RISKS, EDEN_SUITES, LAN_SUITES, PROFILES,
                          validate_host_report, verification_outcome)


STAGE_IDS = {"docs-integrity", "host-python", "host-node", "package", "eden-nro", "eden-scenarios",
             "lan-browser", "lan-addon", "real-device", *(f"eden:{suite}" for suite in EDEN_SUITES)}
STAGE_STATUSES = {"planned", "passed", "covered", "partial", "failed", "blocked", "not_executed",
                  "not_required", "precondition_not_met"}
OPERATIONS = {
    "pin": "开始前，在已核对的家长页面按正常方式完成本批需要的 PIN 或授权长按。只回复是否成功。",
    "game": "使用已约定的游戏，按同一场景确认实际可玩、受限与恢复后的操作结果。",
    "dock": "在约定阶段实体拔出底座并按下一个标记插回。记录两个阶段的实际模式或限制表现。",
    "power": "在约定阶段用 POWER 让主机真实休眠，达到本批规定的时间后再唤醒。休眠期间由宿主只拉取日志。",
    "network": "在计划指定的局域网切换窗口操作对应网络条件，并确认配对页面能否重新连接。",
    "visibility": "集中复核标记为待确认的画面，记录实际看到的限制、解除或浮窗提示。",
}
RISK_OPERATIONS = {"device-pctl": {"game"}, "device-overlay": {"visibility"}, "device-lan": {"network"}}


class EvidenceIndexError(ValueError):
    pass


def require(condition: bool, label: str) -> None:
    if not condition:
        raise EvidenceIndexError(label)


def fields(value: object, keys: set[str], label: str, *, exact: bool = True) -> dict:
    require(isinstance(value, dict) and keys <= value.keys() and (not exact or value.keys() == keys), label)
    return value


def sha(value: object, size: int = 64) -> str:
    require(isinstance(value, str) and re.fullmatch(rf"[0-9a-f]{{{size}}}", value) is not None, "哈希或身份格式无效")
    return value


def token(value: object) -> str:
    require(isinstance(value, str) and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+()-]{0,127}", value) is not None,
            "候选或环境标识无效")
    return value


def duration(value: object) -> float | int | None:
    require(value is None or type(value) in (int, float) and math.isfinite(value) and value >= 0,
            "阶段耗时无效")
    return value


def json_object(pairs: list[tuple[str, object]]) -> dict:
    value = dict(pairs)
    require(len(value) == len(pairs), "JSON 含有重复键")
    return value


def invalid_constant(_value: str) -> None:
    raise EvidenceIndexError("JSON 含有非有限数值")


def parse(raw: bytes) -> dict:
    return fields(json.loads(raw.decode("utf-8"), object_pairs_hook=json_object, parse_constant=invalid_constant),
                  set(), "JSON 须为对象", exact=False)


def read(path: Path) -> tuple[dict, str]:
    raw = path.read_bytes()
    return parse(raw), hashlib.sha256(raw).hexdigest()


def file_hash(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def version(value: dict) -> None:
    require(type(value.get("schema_version")) is int and value["schema_version"] == 1, "不支持此证据 schema")


def candidate(manifest: dict) -> dict:
    build = fields(manifest.get("build"), {"source_fingerprint", "source_dirty"}, "缺少候选构建身份", exact=False)
    require(type(build["source_dirty"]) is bool, "候选 dirty 标记无效")
    return {"commit": sha(manifest.get("commit"), 40), "release_id": token(manifest.get("release_id")),
            "source_sha256": sha(build["source_fingerprint"]), "source_dirty": build["source_dirty"]}


def verify_result(value: dict) -> tuple[dict, dict[str, dict]]:
    version(value)
    base = {"schema_version", "kind", "mode", "profile", "git", "scope", "stages"}
    run = value.get("mode") == "run"
    fields(value, base | ({"git_end", "workspace_changed", "status", "gate_complete"} if run else set()), "验证报告字段无效")
    require(value["kind"] == "playwise-verification" and value["mode"] in ("plan", "run") and
            value["profile"] in PROFILES, "验证报告类型无效")
    git = fields(value["git"], {"head", "base", "base_ref", "workspace_sha256", "dirty", "changes"}, "Git 身份无效")
    require(type(git["dirty"]) is bool and type(git["changes"]) is list, "Git 变更字段无效")
    result = {"profile": value["profile"], "mode": value["mode"], "status": value.get("status", "planned"),
              "commit": sha(git["head"], 40), "base": sha(git["base"], 40),
              "workspace_sha256": sha(git["workspace_sha256"]), "dirty": git["dirty"],
              "workspace_changed": None, "gate_complete": None}
    if run:
        end = fields(value["git_end"], {"head", "workspace_sha256"}, "缺少验证收尾 Git 身份")
        changed = value["workspace_changed"]
        end_id = sha(end["head"], 40), sha(end["workspace_sha256"])
        require(type(changed) is bool and value["status"] in {"passed", "partial", "failed"} and
                (changed or end_id == (result["commit"], result["workspace_sha256"])), "验证收尾身份有冲突")
        result["workspace_changed"] = changed
    require(type(value["stages"]) is list and value["stages"], "阶段列表无效")
    stages = {}
    for stage in value["stages"]:
        fields(stage, {"id", "reason", "argv", "status", "seconds", "returncode", "depends_on", "covers", "details"},
               "验证阶段字段无效")
        name = stage["id"]
        require(name in STAGE_IDS and name not in stages and stage["status"] in STAGE_STATUSES and
                isinstance(stage["details"], dict), "未知或重复的验证阶段")
        duration(stage["seconds"])
        code, status = stage["returncode"], stage["status"]
        require(code is None or type(code) is int, "阶段退出码无效")
        if status in {"passed", "partial"}:
            require(run and (code == 0 if stage["argv"] else code is None), "通过阶段与退出码冲突")
        elif status in {"planned", "blocked", "covered", "not_required", "not_executed"}:
            require(code is None and stage["seconds"] is None, "未运行阶段含有执行结果")
        elif status == "failed":
            require(run and (code != 0 or "evidence_error" in stage["details"] or
                             stage["details"].get("report", {}).get("status") == "failed"), "失败阶段与退出码冲突")
        if not run:
            require(status in {"planned", "not_required", "not_executed", "precondition_not_met"} and
                    code is None and stage["seconds"] is None, "计划中含有执行成绩")
        stages[name] = stage
    if "real-device" in stages:
        require(stages["real-device"]["status"] == "not_executed", "统一入口不能授予真机成绩")
    if run:
        status, gate_complete = verification_outcome(value["profile"], value["stages"], changed)
        require(value["gate_complete"] is gate_complete and value["status"] == status,
                "统一验证门禁状态与各阶段不一致")
        result["gate_complete"] = gate_complete
    return result, stages


def operations(scope: dict, extra: list[str]) -> tuple[list[str], list[dict]]:
    fields(scope, {"paths", "domains"}, "缺少变更范围", exact=False)
    paths, domains = scope["paths"], scope["domains"]
    require(type(paths) is list and all(type(path) is str for path in paths) and
            type(domains) is list and all(type(domain) is str for domain in domains), "变更范围格式无效")
    risks = set(extra) | (set(domains) & set(DEVICE_RISKS))
    wanted = risks & set(OPERATIONS)
    for risk in risks:
        wanted.update(RISK_OPERATIONS.get(risk, ()))
    for path in paths:
        if not path.startswith(("companion/", "common/", "sysmodule/", "platform/", "net_companion/")):
            continue
        name = PurePosixPath(path.lower()).name
        if any(word in name for word in ("sleep", "wake", "suspend")):
            wanted.add("power")
        if "dock" in name:
            wanted.add("dock")
    return sorted(risks), [{"id": kind, "operation_zh": instruction} for kind, instruction in OPERATIONS.items()
                           if kind in wanted]


def host_report(value: dict) -> dict:
    version(value)
    fields(value, {"schema_version", "profile", "status", "seconds", "jobs", "timeout_seconds", "checks"}, "Host 字段无效")
    validate_host_report(value)
    counts = {"passed": 0, "partial": 0, "failed": 0, "not_run": 0}
    skips = deferred = 0
    for check in value["checks"]:
        fields(check, {"name", "status", "seconds", "returncode", "skips", "deferred", "detail"}, "Host 检查字段无效")
        duration(check["seconds"])
        counts[check["status"]] += 1
        skips += len(check["skips"])
        deferred += len(check["deferred"])
    status = "partial" if value["status"] == "passed" and (skips or deferred or counts["partial"]) else value["status"]
    return {"profile": value["profile"], "status": status, "checks": counts, "skipped": skips, "deferred": deferred}


def browser_report(value: dict) -> dict:
    version(value)
    fields(value, {"schema_version", "status", "duration_seconds", "browser_check", "suites"}, "浏览器字段无效")
    require(value["status"] in {"passed", "failed"} and type(value["suites"]) is list and bool(value["suites"]),
            "浏览器结果无效")
    check = fields(value["browser_check"], {"status", "duration_seconds", "exit_code", "reason"}, "浏览器前提字段无效")
    require(check["status"] in {"passed", "failed"}, "浏览器前提状态无效")
    suites = {}
    for row in value["suites"]:
        fields(row, {"suite", "status", "duration_seconds", "exit_code", "reason"}, "浏览器套件字段无效")
        name, status = row["suite"], row["status"]
        require(name in LAN_SUITES and name not in suites and status in {"passed", "failed", "blocked"},
                "浏览器套件状态无效")
        code = row["exit_code"]
        require((code is None or type(code) is int) and (status == "passed") == (code == 0) and
                (status != "blocked" or code is None), "浏览器套件与退出码冲突")
        suites[name] = {"status": status, "seconds": duration(row["duration_seconds"])}
    passed = check["status"] == "passed" and all(row["status"] == "passed" for row in suites.values())
    require((value["status"] == "passed") == passed, "浏览器批次状态与套件成绩冲突")
    return {"status": "precondition_not_met" if check["status"] == "failed" else value["status"], "suites": suites}


def eden_report(out: Path, stages: dict, source_stable: bool) -> dict:
    from tools.automation.eden_runner import verify
    from tools.automation.eden_runtime import verify_cleanup

    before = file_hash(out / "evidence-manifest.json")
    report = verify(out)
    identity, identity_sha = read(out / "identity.json")
    summary, report_sha = read(out / "summary.json")
    version(identity)
    version(summary)
    require(report == summary and summary["suite"] in (*EDEN_SUITES, "smoke") and summary["overall"] in {"pass", "partial"},
            "Eden 场景成绩无效")
    require(before == file_hash(out / "evidence-manifest.json"), "Eden 证据清单在读取时变化")
    nro_sha = sha(identity["nro_sha256"])
    require(nro_sha == file_hash(out / "artifacts/pctc-eden.nro"), "Eden 实际 NRO 哈希不符")
    manifest, manifest_sha = read(out / "artifacts/manifest.json")
    require(manifest == identity["manifest"], "Eden 归档构建身份不一致")
    mode = identity["runtime_mode"]
    require(mode in ("shared", "copy"), "未知 Eden 运行模式")
    cleanup_path = out.with_name(out.name + "-cleanup")
    cleanup, cleanup_sha = "not_verified", None
    if cleanup_path.exists():
        cleanup_report = verify_cleanup(out)
        require(cleanup_report["run_id"] == identity["run_id"] and cleanup_report["evidence_manifest_sha256"] == before,
                "Eden 清理证据与本批身份不一致")
        cleanup = cleanup_report["status"]
        cleanup_sha = file_hash(cleanup_path / "evidence-manifest.json")
    status = "passed" if summary["overall"] == "pass" else "partial"
    stage = stages.get(f"eden:{summary['suite']}", {})
    details = stage.get("details", {})
    bound = (source_stable and details.get("report_sha256") == report_sha and
             details.get("identity_sha256") == identity_sha and details.get("evidence_manifest_sha256") == before and
             details.get("nro_sha256") == nro_sha and details.get("manifest_sha256") == manifest_sha)
    return {"suite": summary["suite"], "status": status, "candidate": candidate(identity["manifest"]),
            "identity_sha256": identity_sha, "summary_sha256": report_sha, "evidence_manifest_sha256": before,
            "manifest_sha256": manifest_sha,
            "nro_sha256": nro_sha, "eden_sha256": sha(identity["eden_sha256"]), "runtime_mode": mode,
            "cleanup_status": cleanup, "cleanup_manifest_sha256": cleanup_sha,
            "binding": "verification_run" if bound else "independent"}


def sealed_update(out: Path) -> dict:
    from tools.device.auto_update import identity, package_files

    seal_path = out / "verification.json"
    require(seal_path.is_file(), "自动更新证据尚未封存，缺少 verification.json")
    seal, seal_sha = read(seal_path)
    fields(seal, {"run_id", "phase", "files", "ready_for_tests", "qualified", "manual_observations"}, "更新封存字段无效")
    require(seal["qualified"] is False and seal["manual_observations"] is None and
            type(seal["ready_for_tests"]) is bool and seal["ready_for_tests"] == (seal["phase"] == "ready_for_tests"),
            "更新封存状态无效")
    run_id, phase = sha(seal["run_id"], 32), token(seal["phase"])
    files = fields(seal["files"], {"plan.json", "run.json", "candidate.zip"}, "更新封存附件不全", exact=False)
    actual = {path.relative_to(out).as_posix(): path for path in out.rglob("*") if path.is_file() and path != seal_path}
    require(set(files) == set(actual), "更新封存附件集合变化")
    for name, attachment in files.items():
        fields(attachment, {"sha256", "size"}, "更新附件字段无效")
        path = actual[name]
        require(path.resolve().is_relative_to(out.resolve()) and type(attachment["size"]) is int and
                path.stat().st_size == attachment["size"] and file_hash(path) == sha(attachment["sha256"]),
                "更新封存附件哈希变化")
    plan, _ = read(out / "plan.json")
    state, _ = read(out / "run.json")
    package_sha = sha(files["candidate.zip"]["sha256"])
    require(type(plan.get("version")) is int and plan["version"] == 1 and plan["run_id"] == run_id and
            state["phase"] == phase and plan["package_sha256"] == package_sha, "更新批次与附件不一致")
    manifest, installed = package_files(out / "candidate.zip")
    build = candidate(manifest)
    require(build["release_id"] == plan["target_release_id"] and
            plan["files"] == {name: {"sha256": hashlib.sha256(data).hexdigest(), "size": len(data)}
                              for name, data in installed.items()}, "更新候选与计划文件不一致")
    runtime, environment = None, None
    if seal["ready_for_tests"]:
        source, _ = read(out / "source-runtime.json")
        target, _ = read(out / "target-runtime.json")
        identity(source)
        identity(target)
        final, _ = read(out / "final-installed.json")
        status, _ = read(out / "final-status.json")
        require(final == plan["files"] and target["release_id"] == build["release_id"] and
                target["boot_id"] != source["boot_id"] and target["pid"] != source["pid"] and
                status["setup"]["phase"] == "active" and status["setup"]["disable_flag_present"] is False and
                status["setup"]["recovery_active"] is False and
                files["final-rules.json"]["sha256"] == files["before-rules.json"]["sha256"],
                "更新归档中的目标、规则或最终状态不一致")
        runtime = {"source_boot_id": sha(source["boot_id"], 16), "target_boot_id": sha(target["boot_id"], 16)}
        info = status.get("environment", {})
        if info.get("available") is True:
            environment = {key: token(info[key]) for key in ("hos", "model", "atmosphere_version") if info.get(key)}
    return {"seal_sha256": seal_sha, "run_id": run_id, "phase": phase, "candidate": build,
            "package_sha256": package_sha, "attachment_count": len(files), "runtime": runtime,
            "environment": environment, "scope": "handover_only", "qualified": False}


def standard_capture(plan_path: Path, raw_path: Path) -> dict:
    from tools.device.pctl_standard_evidence import audit

    plan, plan_sha = read(plan_path)
    version(plan)
    require(plan.get("kind") == "production_usage_evidence_plan" and plan.get("qualified") is False,
            "仅支持已保存的标准只读采集计划")
    config = fields(plan["config"], {"schema_version", "run_id", "commit", "release_id", "duration_s"}, "标准采集配置无效")
    version(config)
    require(type(config["duration_s"]) is int and 300 <= config["duration_s"] <= 7200, "标准采集租期无效")
    raw = raw_path.read_bytes()
    result = audit(raw, config)
    return {"plan_sha256": plan_sha, "raw_sha256": sha(result["raw_sha256"]), "status": "partial",
            "commit": sha(config["commit"], 40), "release_id": token(config["release_id"]),
            "run_id": sha(config["run_id"], 32), "boot_id": sha(result["start"]["boot_id"], 16),
            "samples": len(result["samples"]), "stop_record_present": result["stop_record_present"],
            "invalid_samples": len(result["invalid_sample_lines"]), "incomplete_tail": bool(result["partial_tail_lines"]),
            "time_gaps": len(result["gaps"]), "scope": "production_capture_only", "qualified": False}


def optional_report(path: Path, kind: str, stages: dict, source_stable: bool) -> dict:
    value, digest = read(path)
    if kind == "host":
        result = host_report(value)
        candidates = [(stages.get("host-node" if result["profile"] == "node" else "host-python", {}), "report")]
        if result["profile"] == "host":
            candidates.append((stages.get("package", {}), "host_report"))
    else:
        result = browser_report(value)
        candidates = [(stages.get("lan-browser", {}), "report")]
    bound = any(stage.get("details", {}).get(key + "_sha256") == digest and
                stage["details"].get(key) == value for stage, key in candidates)
    return {**result, "sha256": digest, "binding": "verification_run" if bound and source_stable else "independent"}


def stage_result(stage: dict) -> dict:
    details = stage["details"]
    result = {"stage": stage["id"], "status": stage["status"], "seconds": stage["seconds"],
              "exit_code": stage["returncode"]}
    for key in ("report_sha256", "host_report_sha256", "manifest_sha256", "nro_sha256", "evidence_manifest_sha256"):
        if key in details:
            result[key] = sha(details[key])
    if "manifest" in details:
        result["candidate"] = candidate(details["manifest"])
    if "artifacts" in details:
        require(type(details["artifacts"]) is list, "打包产物列表无效")
        result["packages"] = []
        for artifact in details["artifacts"]:
            fields(artifact, {"path", "sha256"}, "打包产物字段无效")
            name = PurePosixPath(artifact["path"]).name
            require(re.fullmatch(r"playwise(?:-complete|-device-lab|-net-addon)?-[0-9][A-Za-z0-9.+_-]*\.zip", name)
                    is not None, "打包产物名称无效")
            result["packages"].append({"name": name, "sha256": sha(artifact["sha256"])})
    if "host_report" in details:
        result["host"] = host_report(details["host_report"])
    if "report" in details:
        if stage["id"] in ("host-python", "host-node"):
            result["host"] = host_report(details["report"])
        if stage["id"] == "lan-browser":
            result["browser"] = browser_report(details["report"])
    if stage["status"] in {"passed", "partial"}:
        if stage["id"] in ("host-python", "host-node"):
            require(result["host"]["status"] == stage["status"], "Host 阶段与子报告冲突")
        elif stage["id"] == "package":
            require(details["host_report"]["status"] == "passed", "打包阶段与 Host 结果冲突")
        elif stage["id"] == "lan-browser":
            require(result["browser"]["status"] == "passed" and
                    list(result["browser"]["suites"]) == details["suites"], "浏览器阶段与套件范围冲突")
    return result


def assemble(args: argparse.Namespace) -> dict:
    verification, verification_sha = read(args.verification)
    run, stages = verify_result(verification)
    stable = run["workspace_changed"] is False and run["mode"] == "run"
    risks, checklist = operations(verification["scope"], args.risk)
    results = [stage_result(stage) for stage in stages.values()]
    host = [optional_report(path, "host", stages, stable) for path in args.host]
    browsers = [optional_report(path, "browser", stages, stable) for path in args.browser]
    eden = [eden_report(out, stages, stable) for out in args.eden]
    updates = [sealed_update(out) for out in args.auto_update]
    captures = [standard_capture(plan, raw) for plan, raw in args.device_raw]
    gaps = [row["stage"] for row in results if row["status"] in
            {"planned", "failed", "blocked", "not_executed", "partial", "precondition_not_met"}]
    return {"schema_version": 1, "kind": "playwise-evidence-index", "verification_sha256": verification_sha,
            "verification": run, "stages": results, "host": host, "browsers": browsers, "eden": eden,
            "gaps": gaps, "real_device": {
                "risks": risks, "automated_machine_evidence": {"sealed_updates": updates, "standard_captures": captures},
                "manual_observations": {"status": "not_executed", "operations": checklist},
                "restoration": {"status": "not_verified"},
                "qualification": {"status": "not_evaluated", "qualified": False},
            }}


def encode(value: dict) -> str:
    return json.dumps(value, ensure_ascii=False, allow_nan=False, indent=2, sort_keys=True) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("create", "verify"))
    parser.add_argument("--verification", type=Path, required=True, help="tools/verify.py run or plan report")
    parser.add_argument("--output", type=Path, required=True, help="new index for create, existing index for verify")
    parser.add_argument("--host", type=Path, action="append", default=[], help="optional tools/test.py report")
    parser.add_argument("--browser", type=Path, action="append", default=[], help="optional LAN browser report")
    parser.add_argument("--eden", type=Path, action="append", default=[], help="optional formal Eden evidence directory")
    parser.add_argument("--auto-update", type=Path, action="append", default=[], help="optional sealed update directory")
    parser.add_argument("--device-raw", type=Path, action="append", default=[], nargs=2, metavar=("PLAN", "RAW"),
                        help="optional existing standard PCTL capture plan and raw JSONL")
    parser.add_argument("--risk", choices=(*DEVICE_RISKS, *OPERATIONS), action="append", default=[])
    args = parser.parse_args(argv)
    try:
        output = args.output.resolve()
        protected = [*args.eden, *args.auto_update,
                     *(out.with_name(out.name + "-cleanup") for out in args.eden)]
        require(not any(output.is_relative_to(path.resolve()) for path in protected), "索引须放在原证据目录之外")
        if args.action == "create":
            require(not args.output.exists(), "新索引不能覆盖现有文件")
        initial = encode(assemble(args))
        require(encode(assemble(args)) == initial, "两次离线核验期间输入变化")
        if args.action == "create":
            args.output.parent.mkdir(parents=True, exist_ok=True)
            with args.output.open("x", encoding="utf-8", newline="\n") as stream:
                stream.write(initial)
        saved, _ = read(args.output)
        require(encode(saved) == initial and encode(assemble(args)) == initial, "结果索引、输入哈希或 schema 改变")
    except (OSError, ValueError, KeyError, TypeError, AttributeError, IndexError, RuntimeError, OverflowError,
            BadZipFile) as error:
        # Foreign verifiers may include raw evidence and local environment details in exceptions.
        message = str(error) if isinstance(error, EvidenceIndexError) else type(error).__name__
        print(f"证据索引失败：{message}", file=sys.stderr)
        return 1
    print("离线结果索引已创建并读回核验" if args.action == "create" else "离线结果索引复核通过")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
