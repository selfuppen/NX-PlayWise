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
    "child/child-light.png",
    "child/child-update-available-light.png",
    "parent/parent-update-available-dark.png",
    "child/child-exhausted-light.png",
    "child/child-details-light.png",
    "child/child-buffer-claimed-light.png",
    "parent/parent-dark.png",
    "parent/today-planning-light.png",
    "parent/today-planning-dark.png",
    "parent/parent-details-eye-care-resting-dark.png",
    "parent/today-unlimited-tv-dark.png",
    "parent/today-multiple-limits-light.png",
    "parent/today-stale-light.png",
    "parent/today-policies-off-light.png",
    "parent/parent-details-rules-light.png",
    "parent/parent-details-rules-restricted-light.png",
    "parent/parent-details-rules-bedtime-active-dark.png",
    "parent/today-rules-stale-light.png",
    "parent/today-rules-control-off-light.png",
    "parent/today-rules-explanation-light.png",
    "parent/quota-editor-light.png",
    "parent/quota-positive-confirm-light.png",
    "parent/quick-add-confirm-dark.png",
    "parent/unlimited-confirm-dark.png",
    "setup/setup-step-1-light.png",
    "setup/setup-pctl-help-light.png",
    "setup/setup-step-2-light.png",
    "setup/setup-notifications-light.png",
    "setup/setup-notifications-dark.png",
    "setup/setup-step-3-light.png",
    "setup/setup-review-light.png",
    "setup/setup-review-dark.png",
    "grant/grant-entry-light.png",
    "grant/grant-duration-editor-light.png",
    "grant/grant-issued-light.png",
    "parent/pairing-qr-demo-light.png",
    "redeem/redeem-input-light.png",
    "redeem/redeem-confirm-light.png",
    "redeem/redeem-confirm-hold-dark.png",
    "redeem/redeem-confirm-hold-progress-light.png",
    "redeem/redeem-success-light.png",
    "redeem/redeem-success-capped-light.png",
    "redeem/redeem-pending-light.png",
    "redeem/redeem-failed-light.png",
    "plan/plan-root-light.png",
    "plan/plan-draft-today-light.png",
    "plan/plan-draft-today-dark.png",
    "plan/plan-minute-editor-light.png",
    "plan/weekly-confirm-change-light.png",
    "holiday/holiday-draft-light.png",
    "holiday/holiday-makeup-duration-editor-light.png",
    "holiday/holiday-confirm-light.png",
    "scheduled/scheduled-draft-light.png",
    "scheduled/scheduled-duration-editor-light.png",
    "bedtime/bedtime-section-0-dark.png",
    "bedtime/bedtime-section-1-dark.png",
    "bedtime/bedtime-section-2-dark.png",
    "bedtime/bedtime-window-input-dark.png",
    "bedtime/bedtime-time-editor-dark.png",
    "bedtime/bedtime-special-custom-dark.png",
    "school/school-week-light.png",
    "school/school-date-dark.png",
    "school/school-leave-dark.png",
    "school/school-child-light.png",
    "overlay/overlay-school.png",
    "autonomy/autonomy-policy-light.png",
    "plan/eye-care-switch-on-light.png",
    "settings/settings-root-dark.png",
    "settings/settings-notifications-ready-light.png",
    "settings/settings-notifications-ready-dark.png",
    "settings/settings-notifications-no-shortcut-light.png",
    "settings/settings-notifications-dark.png",
    "settings/settings-notifications-unknown-light.png",
    "settings/settings-notifications-short-light.png",
    "settings/settings-notifications-short-dark.png",
    "settings/settings-notifications-off-light.png",
    "settings/settings-notifications-test-sent-light.png",
    "settings/settings-notifications-test-failed-dark.png",
    "settings/config-backup-create-light.png",
    "settings/config-backup-light.png",
    "settings/config-backup-security-dark.png",
    "settings/config-backup-invalid-dark.png",
    "settings/settings-pin-dark.png",
    "settings/settings-theme-dark.png",
    "settings/settings-language-dark.png",
    "settings/settings-shortcut-dark.png",
    "settings/settings-album-dark.png",
    "settings/settings-usage-dark.png",
    "settings/settings-activity-dark.png",
    "settings/settings-redemption-dark.png",
    "grant/grant-manager-dark.png",
    "settings/settings-software-info-dark.png",
    "settings/settings-online-update-light.png",
    "settings/settings-online-update-reboot-light.png",
    "settings/settings-upgrade-flow-done-reboot-dark.png",
    "settings/settings-online-update-notes-light.png",
    "settings/settings-online-update-downloading-dark.png",
    "settings/settings-online-update-recovery-light.png",
    "settings/settings-update-backups-dark.png",
    "overlay/overlay-code-entry.png",
    "overlay/overlay-code-confirm.png",
    "overlay/overlay-code-danger.png",
    "overlay/overlay-code-success.png",
    "overlay/overlay-code-pending.png",
    "overlay/overlay-code-failed.png",
    "overlay/overlay-parent-actions.png",
    "overlay/overlay-parent-top.png",
    "overlay/overlay-parent-bottom.png",
    "overlay/overlay-parent-pin.png",
    "overlay/overlay-parent-pin-error.png",
    "overlay/overlay-parent-pin-cooldown.png",
    "overlay/overlay-parent-restore-confirm.png",
    "overlay/overlay-parent-result.png",
    "overlay/overlay-console-details.png",
    "overlay/overlay-console-details-unknown.png",
    "overlay/overlay-bedtime.png",
    "overlay/overlay-eye-care.png",
    "overlay/overlay-auto-detail-eye.png",
    "overlay/overlay-rest-stale.png",
    "overlay/overlay-rest-expired.png",
    "overlay/overlay-eye-playing.png",
    "overlay/overlay-unknown.png",
    "overlay/overlay-dock-handheld.png",
    "overlay/overlay-dock-restricted.png",
    "overlay/overlay-dock-waiver.png",
    "overlay/overlay-language-confirm.png",
    "plan/dock-policy-light.png",
    "child/dock-restricted-light.png",
    "parent/dock-today-details-light.png",
    "support/support-guide-1-light.png",
    "support/support-guide-2-light.png",
    "support/support-guide-3-light.png",
    "support/support-guide-4-light.png",
    "support/support-healthy-dark.png",
    "support/parent-pin-error-light.png",
    "support/parent-pin-cooldown-dark.png",
    "support/support-failed-light.png",
    "support/support-event-details-light.png",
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
    """Require every selected scene; return the number of changed files."""
    missing = [name for name in PREVIEW_FILES if not (preview_dir / name).is_file()]
    if missing:
        raise FileNotFoundError("missing generated UI previews: " + ", ".join(missing))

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
