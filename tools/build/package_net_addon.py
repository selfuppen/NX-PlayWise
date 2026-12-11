#!/usr/bin/env python3
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
from pathlib import Path, PurePosixPath
import sys
import tempfile
import zipfile
import zlib

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.build.build_lan_web import MAX_GZIP_BYTES as NET_ADDON_WEB_MAX_BYTES
from tools.build.package_delivery import ZIP_TIMESTAMP


NET_COMPANION_PROGRAM_ID = "0x4200000000BD2301"
NET_ADDON_NSP = f"atmosphere/contents/{NET_COMPANION_PROGRAM_ID[2:]}/exefs.nsp"
NET_ADDON_WEB = "switch/playwise/web/index.html.gz"
NET_ADDON_MANIFEST = "switch/playwise/net-addon-manifest.json"
NET_ADDON_EXPECTED_FILES = frozenset((NET_ADDON_NSP, NET_ADDON_WEB, NET_ADDON_MANIFEST))
NET_ADDON_PARENT_DIRS = frozenset(
    parent.as_posix() for name in NET_ADDON_EXPECTED_FILES
    for parent in PurePosixPath(name).parents if parent != PurePosixPath(".")
)


def read_lan_web(path: Path, *, require_marker: bool = False) -> bytes:
    with path.open("rb") as source:
        data = source.read(NET_ADDON_WEB_MAX_BYTES + 1)
    if not 1 <= len(data) <= NET_ADDON_WEB_MAX_BYTES:
        raise ValueError(f"{path}: LAN web gzip must be 1..{NET_ADDON_WEB_MAX_BYTES} bytes")
    try:
        html = gzip.decompress(data)
    except (OSError, EOFError, zlib.error) as exc:
        raise ValueError(f"{path}: invalid LAN web gzip: {exc}") from exc
    if not html:
        raise ValueError(f"{path}: LAN web gzip decompresses to an empty page")
    if require_marker and b"PlayWise LAN" not in html:
        raise ValueError(f"{path}: missing PlayWise LAN marker")
    return data


def addon_manifest(release: dict[str, object], artifacts: dict[str, bytes]) -> dict[str, object]:
    identity = {key: release.get(key) for key in ("playwise_version", "commit", "release_id")}
    for key, value in identity.items():
        if not isinstance(value, str) or not value.strip():
            raise ValueError(f"release manifest: {key} must be a nonempty string")
    return {
        "schema_version": 1,
        **identity,
        "program_id": NET_COMPANION_PROGRAM_ID,
        "default_autostart": False,
        "artifacts": {
            name: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
            for name, data in artifacts.items()
        },
    }


def build_net_addon(out: Path, zip_path: Path, manifest: Path, net_exefs: Path, lan_web: Path) -> None:
    nsp = net_exefs.read_bytes()
    if not nsp:
        raise ValueError(f"{net_exefs}: empty net companion NSP")
    files = {NET_ADDON_NSP: nsp, NET_ADDON_WEB: read_lan_web(lan_web)}
    release = json.loads(manifest.read_text(encoding="utf-8"))
    if not isinstance(release, dict):
        raise ValueError(f"{manifest}: expected a release manifest JSON object")
    metadata = json.dumps(addon_manifest(release, files), indent=2, sort_keys=True)
    files[NET_ADDON_MANIFEST] = (metadata + "\n").encode("utf-8")

    out = out.resolve()
    zip_path = zip_path.resolve()
    inputs = {path.resolve() for path in (manifest, net_exefs, lan_web)}
    if zip_path in inputs or out == zip_path or out in zip_path.parents or any(out in p.parents for p in inputs):
        raise ValueError("LAN addon staging directory, Zip and input files must be separate")
    for path in out.rglob("*"):
        name = path.relative_to(out).as_posix()
        allowed = NET_ADDON_PARENT_DIRS if path.is_dir() else NET_ADDON_EXPECTED_FILES
        if name not in allowed or path.is_symlink() or path.resolve() != path:
            raise ValueError(f"{out}: unexpected LAN addon staging entry: {name}")

    zip_path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".net-addon-", dir=zip_path.parent) as temporary:
        temporary_zip = Path(temporary) / zip_path.name
        with zipfile.ZipFile(temporary_zip, "w") as package:
            for name, data in sorted(files.items()):
                entry = zipfile.ZipInfo(name, ZIP_TIMESTAMP)
                entry.compress_type = zipfile.ZIP_DEFLATED
                entry.create_system = 3  # Store the same Unix regular-file mode on all hosts.
                entry.external_attr = 0o100644 << 16
                package.writestr(entry, data)
        for name, data in files.items():
            destination = out / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
        temporary_zip.replace(zip_path)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build the deterministic PlayWise LAN addon Zip.")
    parser.add_argument("--out", type=Path, required=True, help="unpacked addon staging directory")
    parser.add_argument("--zip", type=Path, required=True, help="output Zip path")
    parser.add_argument("--manifest", type=Path, required=True, help="generated release manifest")
    parser.add_argument("--net-exefs", type=Path, required=True, help="built net companion NSP")
    parser.add_argument("--lan-web", type=Path, required=True, help="built LAN web gzip")
    args = parser.parse_args()
    try:
        build_net_addon(args.out, args.zip, args.manifest, args.net_exefs, args.lan_web)
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        print(f"FAIL: LAN addon package: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
