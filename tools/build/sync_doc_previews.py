#!/usr/bin/env python3
"""Copy the documented UI scenes from a fresh host render into the guide."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import struct
import zlib


ROOT = Path(__file__).resolve().parents[2]
PREVIEW_FILES = (
    # 首次设置 (6)
    "setup/setup-step-1-light.png",
    "setup/setup-pctl-help-light.png",
    "setup/setup-step-2-light.png",
    "setup/setup-notifications-light.png",
    "setup/setup-step-3-light.png",
    "setup/setup-review-light.png",
    # 孩子区与兑换 (15)
    "child/child-light.png",
    "child/child-exhausted-light.png",
    "child/child-details-light.png",
    "child/child-buffer-claimed-light.png",
    "child/dock-restricted-light.png",
    "child/school-child-light.png",
    "child/redeem-input-light.png",
    "child/redeem-blind-stick-light.png",
    "child/redeem-confirm-light.png",
    "child/redeem-confirm-hold-dark.png",
    "child/redeem-confirm-hold-progress-light.png",
    "child/redeem-success-light.png",
    "child/redeem-success-capped-light.png",
    "child/redeem-pending-light.png",
    "child/redeem-failed-light.png",
    # 今日安排 (18)
    "today/parent-dark.png",
    "today/today-planning-light.png",
    "today/today-planning-dark.png",
    "today/parent-details-eye-care-resting-dark.png",
    "today/today-unlimited-tv-dark.png",
    "today/today-multiple-limits-light.png",
    "today/today-stale-light.png",
    "today/today-policies-off-light.png",
    "today/parent-details-rules-light.png",
    "today/parent-details-rules-restricted-light.png",
    "today/parent-details-rules-bedtime-active-dark.png",
    "today/today-rules-stale-light.png",
    "today/today-rules-control-off-light.png",
    "today/today-rules-explanation-light.png",
    "today/quota-editor-light.png",
    "today/quota-positive-confirm-light.png",
    "today/quick-add-confirm-dark.png",
    "today/unlimited-confirm-dark.png",
    # 时间计划 (23)
    "plan/plan-root-light.png",
    "plan/plan-draft-today-light.png",
    "plan/plan-minute-editor-light.png",
    "plan/weekly-confirm-change-light.png",
    "plan/holiday-draft-light.png",
    "plan/holiday-makeup-duration-editor-light.png",
    "plan/holiday-confirm-light.png",
    "plan/calendar-schedule-light.png",
    "plan/calendar-import-light.png",
    "plan/calendar-format-light.png",
    "plan/scheduled-draft-light.png",
    "plan/scheduled-duration-editor-light.png",
    "plan/bedtime-section-0-dark.png",
    "plan/bedtime-section-1-dark.png",
    "plan/bedtime-section-2-dark.png",
    "plan/bedtime-window-input-dark.png",
    "plan/bedtime-time-editor-dark.png",
    "plan/bedtime-special-custom-dark.png",
    "plan/school-week-light.png",
    "plan/school-date-dark.png",
    "plan/autonomy-policy-light.png",
    "plan/eye-care-switch-on-light.png",
    "plan/dock-policy-light.png",
    # 离线加时 (7)
    "grant/grant-entry-light.png",
    "grant/grant-duration-editor-light.png",
    "grant/grant-issued-light.png",
    "grant/pairing-qr-demo-light.png",
    "grant/grant-file-pairing-light.png",
    "grant/passcode-list-light.png",
    "grant/passcode-editor-light.png",
    # 安全与偏好 (20)
    "settings/settings-root-dark.png",
    "settings/settings-pin-dark.png",
    "settings/parent-pin-error-light.png",
    "settings/parent-pin-cooldown-dark.png",
    "settings/settings-theme-dark.png",
    "settings/settings-language-dark.png",
    "settings/settings-shortcut-dark.png",
    "settings/settings-album-dark.png",
    "settings/settings-notifications-ready-light.png",
    "settings/settings-notifications-short-dark.png",
    "settings/settings-notifications-off-light.png",
    "settings/settings-notifications-unknown-light.png",
    "settings/settings-notifications-test-sent-light.png",
    "settings/settings-notifications-test-failed-dark.png",
    "settings/lan-remote-off-light.png",
    "settings/lan-remote-listening-dark.png",
    "settings/settings-usage-dark.png",
    "settings/settings-activity-dark.png",
    "settings/settings-redemption-dark.png",
    "settings/grant-manager-dark.png",
    # 支持、备份与更新 (18)
    "support/support-healthy-dark.png",
    "support/support-failed-light.png",
    "support/support-event-details-light.png",
    "support/support-guide-1-light.png",
    "support/support-guide-2-light.png",
    "support/support-guide-3-light.png",
    "support/support-guide-4-light.png",
    "support/error-page-light.png",
    "support/config-backup-create-light.png",
    "support/config-backup-light.png",
    "support/config-backup-security-dark.png",
    "support/config-backup-invalid-dark.png",
    "support/settings-software-info-dark.png",
    "support/settings-online-update-light.png",
    "support/settings-online-update-notes-light.png",
    "support/settings-online-update-reboot-light.png",
    "support/settings-upgrade-flow-done-reboot-dark.png",
    "support/settings-update-backups-dark.png",
    # 游戏内浮窗 (23)
    "overlay/overlay-eye-playing.png",
    "overlay/overlay-eye-care.png",
    "overlay/overlay-auto-detail-eye.png",
    "overlay/overlay-rest-stale.png",
    "overlay/overlay-rest-expired.png",
    "overlay/overlay-bedtime.png",
    "overlay/overlay-school.png",
    "overlay/overlay-dock-restricted.png",
    "overlay/overlay-dock-waiver.png",
    "overlay/overlay-console-details.png",
    "overlay/overlay-console-details-unknown.png",
    "overlay/overlay-code-entry.png",
    "overlay/overlay-code-confirm.png",
    "overlay/overlay-code-danger.png",
    "overlay/overlay-code-success.png",
    "overlay/overlay-code-pending.png",
    "overlay/overlay-code-failed.png",
    "overlay/overlay-parent-pin.png",
    "overlay/overlay-parent-pin-error.png",
    "overlay/overlay-parent-pin-cooldown.png",
    "overlay/overlay-parent-top.png",
    "overlay/overlay-parent-actions.png",
    "overlay/overlay-parent-restore-confirm.png",
)


def preview_pixels(path: Path) -> tuple[bytes, bytes]:
    """Compare our unfiltered RGB previews independently of zlib's encoder version."""
    data = path.read_bytes()
    if not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError(f"invalid preview PNG: {path}")
    offset = 8
    header = b""
    compressed = bytearray()
    finished = False
    while offset < len(data):
        if len(data) - offset < 12:
            raise ValueError(f"truncated preview PNG: {path}")
        length = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        payload = data[offset + 8:offset + 8 + length]
        end = offset + 12 + length
        if end > len(data) or zlib.crc32(kind + payload) != struct.unpack_from(">I", data, end - 4)[0]:
            raise ValueError(f"invalid preview PNG chunk: {path}")
        if kind == b"IHDR":
            header = payload
        elif kind == b"IDAT":
            compressed.extend(payload)
        elif kind == b"IEND":
            finished = length == 0 and end == len(data)
            break
        offset = end
    if not finished or len(header) != 13 or header[8:] != b"\x08\x02\x00\x00\x00":
        raise ValueError(f"unsupported preview PNG layout: {path}")
    width, height = struct.unpack(">II", header[:8])
    rows = zlib.decompress(compressed)
    stride = width * 3 + 1
    if len(rows) != stride * height or any(rows[y * stride] != 0 for y in range(height)):
        raise ValueError(f"invalid preview PNG pixels: {path}")
    return header, rows


def synchronize(preview_dir: Path, docs_dir: Path, *, check: bool = False) -> int:
    """Require every selected scene and reject/prune stale extras; return changed count."""
    missing = [name for name in PREVIEW_FILES if not (preview_dir / name).is_file()]
    if missing:
        raise FileNotFoundError("missing generated UI previews: " + ", ".join(missing))

    expected = set(PREVIEW_FILES)
    changed = 0
    for name in PREVIEW_FILES:
        source = preview_dir / name
        target = docs_dir / name
        if not target.is_file() or preview_pixels(source) != preview_pixels(target):
            if check:
                raise ValueError(f"documentation preview is stale or missing: {target}")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
            changed += 1

    if docs_dir.is_dir():
        existing = {
            path.relative_to(docs_dir).as_posix()
            for path in docs_dir.rglob("*")
            if path.is_file()
        }
        extras = sorted(existing - expected)
        if extras:
            if check:
                raise ValueError(
                    "unexpected extra files in documentation previews: " + ", ".join(extras)
                )
            for name in extras:
                (docs_dir / name).unlink()
                changed += 1
            for subdir in sorted(
                (p for p in docs_dir.rglob("*") if p.is_dir()),
                key=lambda p: len(p.parts),
                reverse=True,
            ):
                if not any(subdir.iterdir()):
                    subdir.rmdir()
    return changed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scope", choices=("docs-zh", "docs", "all"), default="docs-zh")
    parser.add_argument("--check", action="store_true", help="Fail when documented screenshots differ from generated scenes")
    args = parser.parse_args()
    changed_zh = synchronize(ROOT / "build" / "ui-previews", ROOT / "docs" / "images" / "usage", check=args.check)
    changed_en = 0
    languages = 1
    if args.scope != "docs-zh":
        changed_en = synchronize(ROOT / "build" / "ui-previews" / "en", ROOT / "docs" / "images" / "usage-en", check=args.check)
        languages = 2
    changed = changed_zh + changed_en
    print(f"PASS: {len(PREVIEW_FILES) * languages} documented UI previews checked ({args.scope}); {changed} updated")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
