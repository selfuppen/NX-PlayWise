#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import zipfile

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.build.package_net_addon import read_lan_web


APP_DIR = Path("switch") / "playwise"
DEFAULTS_DIR = APP_DIR / "defaults"
ATMOSPHERE_CONTENT_DIR = Path("atmosphere") / "contents" / "4200000000BD2300"
NET_CONTENT_DIR = Path("atmosphere") / "contents" / "4200000000BD2301"
LAN_WEB_FILE = APP_DIR / "web" / "index.html.gz"
PACKAGE_ARTIFACTS_FILE = APP_DIR / "package-artifacts.json"


def write_json(path: Path, data: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def copy_file(src: Path, dst: Path) -> None:
    if not src.is_file():
        raise FileNotFoundError(f"missing input file: {src}")
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def artifact_record(path: Path) -> dict[str, int | str]:
    return {
        "size": path.stat().st_size,
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
    }


def write_zip(root: Path, zip_path: Path) -> None:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as package:
        for directory in sorted(path for path in root.rglob("*") if path.is_dir()):
            package.writestr(directory.relative_to(root).as_posix() + "/", "")
        for file_path in sorted(path for path in root.rglob("*") if path.is_file()):
            package.write(file_path, file_path.relative_to(root).as_posix())


def require_file(parser: argparse.ArgumentParser, option: str, path: Path | None) -> Path | None:
    if path is None:
        return None
    if not path.is_file():
        parser.error(f"{option} file not found: {path}. Replace the example path with a real build artifact, or omit {option}.")
    return path


def create_package(
    out: Path,
    *,
    include_boot2: bool,
    device_id: str,
    max_add_minutes: int,
    manifest: Path,
    nro: Path | None,
    sysmodule_exefs: Path | None,
    toolbox: Path | None,
    overlay: Path | None = None,
    emoji_font: Path | None = None,
    net_exefs: Path | None = None,
    lan_web: Path | None = None,
) -> None:
    if (net_exefs is None) != (lan_web is None):
        raise ValueError("--net-exefs and --lan-web must be provided together")
    if out.exists():
        shutil.rmtree(out)
    app = out / APP_DIR
    for directory in [
        out / DEFAULTS_DIR,
        app / "fonts",
        app / "inbox" / "pending",
        app / "inbox" / "processing",
        app / "inbox" / "done",
        app / "results",
        app / "logs",
        app / "logs" / "undated",
        app / "ledger",
        app / "activity",
        app / "stats",
        app / "backups",
        app / "handover",
        app / "recovery" / "active",
        app / "flags",
        app / "support",
    ]:
        directory.mkdir(parents=True, exist_ok=True)

    write_json(
        out / DEFAULTS_DIR / "config.json",
        {
            "version": 1,
            "device_id": device_id,
            "max_add_minutes": max_add_minutes,
            "default_request_timeout_ms": 60000,
            "update_check_on_startup": True,
            "reason_notifications_enabled": False,
            "pairing_base_url": "https://selfuppen.github.io/NX-PlayWise/",
        },
    )
    write_json(out / DEFAULTS_DIR / "auth.json", {"version": 1, "pin_hash": "", "pin_salt": "", "hash": "hmac-sha256", "updated_at": 0, "failed_attempts": 0, "cooldown_until": 0})
    write_json(
        out / DEFAULTS_DIR / "rules.json",
        {
            "version": 2,
            "week": [
                {"mode": "unlimited", "minutes": 120},
                {"mode": "limit", "minutes": 60},
                {"mode": "limit", "minutes": 60},
                {"mode": "limit", "minutes": 60},
                {"mode": "limit", "minutes": 60},
                {"mode": "limit", "minutes": 60},
                {"mode": "unlimited", "minutes": 120},
            ],
            "today_override_present": False,
            "today_override_day_index": 0,
            "today_override_mode": "limit",
            "today_override_minutes": 60,
            "scheduled_override_enabled": False,
            "scheduled_override_start_day_index": 0,
            "scheduled_override_end_day_index": 0,
            "scheduled_override_mode": "limit",
            "scheduled_override_minutes": 60,
            "daily_buffer_minutes": 0,
            "force_docked": False,
            "undocked_limit_enabled": False,
            "undocked_daily_minutes": 30,
            "holiday_enabled": False,
            "holiday_mode": "unlimited",
            "holiday_minutes": 120,
            "makeup_workday_mode": "limit",
            "makeup_workday_minutes": 60,
            "bedtime_enabled": False,
            "bedtime_week": [
                {"enabled": True, "start_minute": 1260, "end_minute": 420},
                {"enabled": True, "start_minute": 1260, "end_minute": 420},
                {"enabled": True, "start_minute": 1260, "end_minute": 420},
                {"enabled": True, "start_minute": 1260, "end_minute": 420},
                {"enabled": True, "start_minute": 1260, "end_minute": 420},
                {"enabled": True, "start_minute": 1320, "end_minute": 480},
                {"enabled": True, "start_minute": 1320, "end_minute": 480},
            ],
            "bedtime_calendar_enabled": True,
            "bedtime_holiday_mode": "custom",
            "bedtime_holiday_enabled": True,
            "bedtime_holiday_start_minute": 1320,
            "bedtime_holiday_end_minute": 480,
            "bedtime_makeup_mode": "custom",
            "bedtime_makeup_enabled": True,
            "bedtime_makeup_start_minute": 1260,
            "bedtime_makeup_end_minute": 420,
            "bedtime_scheduled_present": False,
            "bedtime_scheduled_start_day_index": 0,
            "bedtime_scheduled_end_day_index": 0,
            "bedtime_scheduled_mode": "inherit",
            "bedtime_scheduled_enabled": False,
            "bedtime_scheduled_start_minute": 1260,
            "bedtime_scheduled_end_minute": 420,
            "bedtime_confirmation_version": 0,
            "bedtime_official_setting_confirmed_at": 0,
            "bedtime_confirmed_environment": "",
            "bedtime_overlay_risk_accepted": False,
        },
    )
    write_json(
        out / DEFAULTS_DIR / "state.json",
        {
            "version": 1,
            "last_enforced_day_index": 0,
            "last_enforced_mode": 0,
            "last_enforced_minutes": 0,
            "apply_status": "idle",
            "buffer_claimed": False,
            "buffer_claim_day_index": 0,
            "buffer_claimed_minutes": 0,
            "summary_day_index": 0,
            "summary_grant_minutes": 0,
            "updated_at": 0,
        },
    )
    write_json(
        out / DEFAULTS_DIR / "compatibility.json",
        {
            "version": 1,
            "status": "pending",
            "accepted_fingerprint": None,
            "accepted_at": 0,
        },
    )
    write_json(
        out / DEFAULTS_DIR / "setup.json",
        {
            "version": 1,
            "phase": "unconfigured",
            "compatibility_status": "pending",
            "restriction_cleared": False,
            "snapshot_available": False,
            "activate_after": 0,
            "last_error": "",
        },
    )

    manifest_data = json.loads(manifest.read_text(encoding="utf-8"))
    if manifest_data.get("profile") != "release":
        raise ValueError("public package requires a release profile manifest")
    write_json(app / "build.json", manifest_data)

    if nro is not None:
        copy_file(nro, app / nro.name)

    if overlay is not None:
        copy_file(overlay, out / "switch" / ".overlays" / overlay.name)

    if emoji_font is not None:
        copy_file(emoji_font, app / "fonts" / "emoji.ttf")

    if sysmodule_exefs is not None:
        copy_file(sysmodule_exefs, out / ATMOSPHERE_CONTENT_DIR / "exefs.nsp")

    if toolbox is not None:
        copy_file(toolbox, out / ATMOSPHERE_CONTENT_DIR / "toolbox.json")

    if include_boot2 and sysmodule_exefs is not None:
        boot2 = out / ATMOSPHERE_CONTENT_DIR / "flags" / "boot2.flag"
        boot2.parent.mkdir(parents=True, exist_ok=True)
        boot2.write_text("", encoding="utf-8")

    if net_exefs is not None and lan_web is not None:
        net_data = net_exefs.read_bytes()
        if not net_data:
            raise ValueError(f"{net_exefs}: empty net companion NSP")
        web_data = read_lan_web(lan_web, require_marker=True)
        net_dst = out / NET_CONTENT_DIR / "exefs.nsp"
        net_dst.parent.mkdir(parents=True, exist_ok=True)
        net_dst.write_bytes(net_data)
        web_dst = out / LAN_WEB_FILE
        web_dst.parent.mkdir(parents=True, exist_ok=True)
        web_dst.write_bytes(web_data)

    if (
        nro is not None
        and overlay is not None
        and sysmodule_exefs is not None
        and net_exefs is not None
        and lan_web is not None
    ):
        artifact_paths = (
            APP_DIR / nro.name,
            Path("switch") / ".overlays" / overlay.name,
            ATMOSPHERE_CONTENT_DIR / "exefs.nsp",
            NET_CONTENT_DIR / "exefs.nsp",
            LAN_WEB_FILE,
        )
        write_json(
            out / PACKAGE_ARTIFACTS_FILE,
            {
                "schema_version": 1,
                "release_id": manifest_data["release_id"],
                "artifacts": {
                    path.as_posix(): artifact_record(out / path)
                    for path in artifact_paths
                },
            },
        )


def main() -> int:
    parser = argparse.ArgumentParser(description="Create the PlayWise SDMC package.")
    parser.add_argument("--out", required=True)
    parser.add_argument("--device-id", default="kid-switch")
    parser.add_argument("--max-add-minutes", type=int, default=240)
    parser.add_argument("--manifest", type=Path, required=True, help="Generated release-manifest.json embedded by this build.")
    parser.add_argument("--zip", dest="zip_path", help="Write a zip whose top-level entries are switch/ and optional atmosphere/.")
    parser.add_argument("--nro", type=Path, help="Optional companion NRO copied under switch/playwise/.")
    parser.add_argument("--sysmodule-exefs", type=Path, help="Optional sysmodule exefs.nsp copied under atmosphere/contents.")
    parser.add_argument("--overlay", type=Path, help="Optional Tesla overlay copied under switch/.overlays.")
    parser.add_argument("--toolbox", type=Path, help="Optional Atmosphere toolbox.json copied beside exefs.nsp.")
    parser.add_argument("--emoji-font", type=Path, help="Optional emoji font copied under switch/playwise/fonts/emoji.ttf.")
    parser.add_argument("--net-exefs", type=Path, help="LAN companion sysmodule exefs.nsp copied under atmosphere/contents/4200000000BD2301 (no boot2.flag).")
    parser.add_argument("--lan-web", type=Path, help="LAN web gzip bundle copied under switch/playwise/web/index.html.gz.")
    parser.add_argument("--boot2", action="store_true", help="Include boot2.flag; requires --sysmodule-exefs.")
    args = parser.parse_args()

    if args.max_add_minutes <= 0:
        parser.error("--max-add-minutes must be positive")
    args.nro = require_file(parser, "--nro", args.nro)
    args.sysmodule_exefs = require_file(parser, "--sysmodule-exefs", args.sysmodule_exefs)
    args.overlay = require_file(parser, "--overlay", args.overlay)
    args.toolbox = require_file(parser, "--toolbox", args.toolbox)
    args.emoji_font = require_file(parser, "--emoji-font", args.emoji_font)
    args.net_exefs = require_file(parser, "--net-exefs", args.net_exefs)
    args.lan_web = require_file(parser, "--lan-web", args.lan_web)
    args.manifest = require_file(parser, "--manifest", args.manifest)
    if (args.net_exefs is None) != (args.lan_web is None):
        parser.error("--net-exefs and --lan-web must be provided together")
    if args.boot2 and args.sysmodule_exefs is None:
        parser.error("--boot2 requires --sysmodule-exefs so the package cannot enable an empty boot2 entry")

    out = Path(args.out)
    create_package(
        out,
        include_boot2=args.boot2,
        device_id=args.device_id,
        max_add_minutes=args.max_add_minutes,
        manifest=args.manifest,
        nro=args.nro,
        sysmodule_exefs=args.sysmodule_exefs,
        overlay=args.overlay,
        toolbox=args.toolbox,
        emoji_font=args.emoji_font,
        net_exefs=args.net_exefs,
        lan_web=args.lan_web,
    )
    if args.zip_path is not None:
        write_zip(out, Path(args.zip_path))
        print(Path(args.zip_path))
    print(Path(args.out))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
