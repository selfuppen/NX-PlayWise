"""Read-only host resource and prior-batch checks for the Eden runner."""
from __future__ import annotations

from argparse import Namespace
from collections.abc import Callable
import ctypes
from ctypes import wintypes
from datetime import date, datetime, timezone
from pathlib import Path
import shutil
import sys
import time

from tools.automation import eden_runtime

MIB = 1024 * 1024
MIN_COMMIT_MIB = 8192
ROOT = Path(__file__).resolve().parents[2]


class PerformanceInformation(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD),
        *[(name, ctypes.c_size_t) for name in (
            "CommitTotal", "CommitLimit", "CommitPeak", "PhysicalTotal",
            "PhysicalAvailable", "SystemCache", "KernelTotal", "KernelPaged",
            "KernelNonpaged", "PageSize",
        )],
        *[(name, wintypes.DWORD) for name in ("HandleCount", "ProcessCount", "ThreadCount")],
    ]


def available_commit_bytes() -> int:
    """System-wide commit headroom in bytes from Windows GetPerformanceInfo."""
    query = ctypes.WinDLL("psapi.dll", use_last_error=True, winmode=0x800).GetPerformanceInfo
    query.argtypes = [ctypes.POINTER(PerformanceInformation), wintypes.DWORD]
    query.restype = wintypes.BOOL
    info = PerformanceInformation()
    info.cb = ctypes.sizeof(info)
    if not query(ctypes.byref(info), info.cb):
        raise ctypes.WinError(ctypes.get_last_error())
    if not info.PageSize or info.CommitTotal > info.CommitLimit:
        raise ValueError("invalid system commit counters")
    return (info.CommitLimit - info.CommitTotal) * info.PageSize


def memory_preflight(minimum_mib: int, query: Callable[[], int]) -> dict:
    if type(minimum_mib) is not int or minimum_mib <= 0:
        raise ValueError("minimum system commit MiB must be a positive integer")
    minimum = minimum_mib * MIB
    result = {"schema_version": 1, "metric": "windows_system_commit_headroom",
              "minimum_bytes": minimum, "available_bytes": None,
              "threshold_basis": "empirical", "status": "unavailable"}
    try:
        available = query()
        if type(available) is not int or available < 0:
            raise ValueError("invalid available system commit")
    except (OSError, ValueError) as error:
        return {**result, "error": str(error)}
    return {**result, "available_bytes": available,
            "status": "ready" if available >= minimum else "insufficient"}


def execution_sources(suite: str, mode: str) -> dict[str, Path]:
    automation = Path(__file__).parent
    names = ["eden_runner.py", "eden_mcp_bridge.py", "eden_preflight.py"]
    if suite != "smoke":
        names.append("eden_main_flow.py")
    scenario = {"plans": "plan", "school-overlap": "school", "input-hold": "input"}.get(suite, suite)
    if suite in ("input", "input-hold"):
        names.append("eden_plan_flow.py")
    if scenario not in ("main", "smoke"):
        scenario = {"notifications": "notification", "safeguards": "safeguard"}.get(scenario, scenario)
        names.append(f"eden_{scenario}_flow.py")
    if suite == "web":
        names.append("eden_web_browser.js")
    if mode == "shared":
        names.extend(("eden_runtime.py", "eden_runtime_cleanup.ps1"))
    paths = {name: automation / name for name in names}
    paths["ptc_token_v2.py"] = ROOT / "tools/lib/ptc_token_v2.py"
    if suite == "web":
        paths["ptc_frontend_server.py"] = ROOT / "tools/ptc_frontend_server.py"
    return paths


def mcp_fingerprint(path: Path | None, python: Path) -> str | None:
    candidates = [path] if path else [python.parent / "Lib/site-packages",
                                     python.parent.parent / "Lib/site-packages"]
    for root in candidates:
        package = root / "eden_mcp"
        if (package / "server.py").is_file() or (package / "server/__main__.py").is_file():
            rows = [
                (file.relative_to(package).as_posix(), eden_runtime.digest(file))
                for file in eden_runtime.files(package)
                if "__pycache__" not in file.parts and file.suffix != ".pyc"
            ]
            return eden_runtime.fingerprint(rows)
    return None


def source_fingerprints(protected: dict) -> dict:
    profile = protected["profile"]
    firmware = [{"path": row["path"].removeprefix("system/Contents/"),
                 "bytes": row["bytes"], "sha256": row["sha256"]} for row in profile["nand"]
                if row["path"].startswith("system/Contents/")]
    return {
        "eden_sha256": protected["exe_sha256"],
        "profile_sha256": eden_runtime.fingerprint(profile),
        "firmware_sha256": eden_runtime.fingerprint(firmware),
        "languages_sha256": eden_runtime.fingerprint(protected["languages"]),
    }


def inputs(args: Namespace, protected: dict, *, artifacts: Path | None = None) -> dict:
    sources = execution_sources(args.suite, args.runtime_mode)
    scripts = {name: eden_runtime.digest(artifacts / name if artifacts else path)
               for name, path in sources.items()}
    styles = getattr(args, "input_styles", None)
    python = shutil.which(str(args.mcp_python))
    mcp_python_sha256 = None
    mcp_package_sha256 = None
    if python is not None:
        try:
            mcp_python_sha256 = eden_runtime.digest(Path(python))
            mcp_package_sha256 = mcp_fingerprint(args.mcp_site, Path(python))
        except (OSError, ValueError):
            pass  # The live MCP handshake remains authoritative for this installation.
    return {
        "schema_version": 1,
        "suite": args.suite,
        "runtime_mode": args.runtime_mode,
        "nro_sha256": eden_runtime.digest(artifacts / "pctc-eden.nro" if artifacts else args.nro),
        "manifest_sha256": eden_runtime.digest(artifacts / "manifest.json" if artifacts else args.manifest),
        **source_fingerprints(protected),
        "scripts_sha256": scripts,
        "mcp_python_sha256": mcp_python_sha256,
        "mcp_package_sha256": mcp_package_sha256,
        "data_preconditions": {
            "profile": "fresh_private_sd_no_authentication_seed",
            "fixture_local_date": date.today().isoformat(),
            "fixture_utc_year": datetime.now(timezone.utc).year,
            "host_timezone": list(time.tzname),
            "host_utc_offset_seconds": int(datetime.now().astimezone().utcoffset().total_seconds()),
            "runner_python": list(sys.version_info[:3]),
        },
        "scenario_options": {
            "renderer_backend": args.renderer_backend,
            "time_zone_index": args.time_zone_index,
            "timeout": args.timeout,
            "trace_progress": args.trace_progress,
            "plans_language": args.plans_language if args.suite == "plans" else None,
            "input_language": args.input_language if args.suite in ("input", "input-hold") else None,
            "input_styles": [style for style in ("slate", "indigo", "teal", "amethyst")
                             if styles is None or style in styles] if args.suite == "input" else None,
        },
    }


def duplicate_status(previous: Path, current: Callable[[], dict], *,
                     read: Callable[[Path], dict], verify: Callable[[Path], dict],
                     verify_cleanup: Callable[[Path], dict]) -> dict:
    record = {"previous_run": str(previous), "status": "unverified"}
    try:
        evidence_path = previous / "evidence-manifest.json"
        input_path = previous / "run-inputs.json"
        identity_path = previous / "identity.json"
        if any(not path.resolve().is_relative_to(previous) for path in (evidence_path, input_path, identity_path)):
            return {**record, "reason": "previous evidence points outside the selected run"}
        evidence_sha256 = eden_runtime.digest(evidence_path)
        evidence = read(evidence_path)
        if not any(row.get("path") == "run-inputs.json" for row in evidence["files"]):
            return {**record, "reason": "previous run has no sealed input fingerprint"}
        prior_inputs = read(input_path)
        if (type(prior_inputs.get("schema_version")) is not int or prior_inputs["schema_version"] != 1 or
                prior_inputs.get("runtime_mode") != "shared"):
            return {**record, "reason": "previous run lacks comparable shared-runtime inputs"}
        if (prior_inputs.get("suite") == "web" or
                not (prior_inputs.get("mcp_python_sha256") and prior_inputs.get("mcp_package_sha256"))):
            return {**record, "reason": "previous run lacks a pinned external dependency"}
        current_inputs = current()
        if prior_inputs != current_inputs:
            return {**record, "status": "different_inputs",
                    "changed": sorted(key for key in prior_inputs.keys() | current_inputs.keys()
                                      if prior_inputs.get(key) != current_inputs.get(key))}
        cleaned = previous.with_name(previous.name + "-cleanup")
        cleanup_manifest = cleaned / "evidence-manifest.json"
        if cleaned.resolve() != cleaned or not cleanup_manifest.resolve().is_relative_to(cleaned):
            return {**record, "reason": "cleanup evidence points outside the selected run supplement"}
        cleanup_sha256 = eden_runtime.digest(cleanup_manifest)
        summary = verify(previous)
        repeated = verify(previous)
        cleanup = verify_cleanup(previous)
        repeated_cleanup = verify_cleanup(previous)
        identity = read(identity_path)
        if (summary != repeated or summary.get("overall") != "pass" or
                summary.get("suite") != prior_inputs["suite"] or
                cleanup != repeated_cleanup or cleanup.get("status") != "removed" or
                cleanup.get("run_id") != identity.get("run_id") or
                cleanup.get("evidence_manifest_sha256") != evidence_sha256 or
                eden_runtime.digest(evidence_path) != evidence_sha256 or
                eden_runtime.digest(cleanup_manifest) != cleanup_sha256):
            return {**record, "reason": "previous scenario pass or matching cleanup could not be verified"}
        return {**record, "status": "already_verified", "evidence_manifest_sha256": evidence_sha256,
                "cleanup_manifest_sha256": cleanup_sha256}
    except (OSError, RuntimeError, ValueError, KeyError, TypeError, AttributeError) as error:
        return {**record, "reason": f"previous run is unavailable or unverified ({type(error).__name__})"}
