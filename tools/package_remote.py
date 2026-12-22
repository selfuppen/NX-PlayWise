#!/usr/bin/env python3
"""Test, incrementally build and verify through one devkitPro SSH session.

Daily: standard package + Eden NRO. Optional delivery, Device Lab and full UI
previews are explicit additions; see docs/开发/测试与模拟器/构建与测试分层.md.
"""
from __future__ import annotations

import sys
from pathlib import Path

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import argparse
from contextlib import nullcontext
import hashlib
import json
import os
import re
from pathlib import Path, PurePosixPath
import shlex
import shutil
import stat
import struct
import subprocess
import tempfile
import time
import zipfile
import zlib

if hasattr(sys.stdout, "reconfigure"):
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
if hasattr(sys.stderr, "reconfigure"):
    try:
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

from tools.build.package_net_addon import (
    NET_ADDON_EXPECTED_FILES,
    NET_ADDON_MANIFEST,
    NET_ADDON_NSP,
    NET_ADDON_PARENT_DIRS,
    NET_ADDON_WEB,
    NET_ADDON_WEB_MAX_BYTES as NET_ADDON_WEB_MAX_BYTES,
    NET_COMPANION_PROGRAM_ID,
    addon_manifest,
    read_lan_web,
)
from tools.build.playwise_version import read_playwise_version, device_lab_nacp_version
import tools.build.stage_timer as stage_timer
from tools.build.sync_doc_previews import PREVIEW_FILES, synchronize
from tools.build.render_ui_previews import SCOPES, selected_files


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SSH_HOST = "127.0.0.1"
LOOPBACK_HOSTS = {"127.0.0.1", "localhost", "::1"}
DEFAULT_SSH_PORT = 1888
DEFAULT_SSH_USER = "root"
DEFAULT_CONTAINER_PATH = "/ws/playwise"
DEFAULT_DOCKER_CONTAINER = "devkitpro-ssh-v1"
DEFAULT_VERIFIED_MODEL = "Nintendo Switch OLED"
DEFAULT_VERIFIED_HOS = "22.5.0"
DEFAULT_VERIFIED_ATMOSPHERE = "1.11.2"
APP_DEFAULTS = "switch/playwise/defaults"
APP_BUILD = "switch/playwise/build.json"
APP_ARTIFACTS = "switch/playwise/package-artifacts.json"
APP_DEFAULT_FILES = tuple(f"{APP_DEFAULTS}/{name}" for name in (
    "config.json",
    "auth.json",
    "rules.json",
    "state.json",
    "compatibility.json",
    "setup.json",
))
APP_MUTABLE_SEEDS = tuple(f"switch/playwise/{name}" for name in (
    "config.json",
    "auth.json",
    "rules.json",
    "state.json",
    "compatibility.json",
    "setup.json",
))
CONTENT_ROOT = "atmosphere/contents/4200000000BD2300"
DEVICE_LAB_CONTENT_ROOT = "atmosphere/contents/4200000000BD23F0"
NET_ADDON_PACKAGE_PREFIX = "playwise-net-addon-"
NET_ADDON_WEB_OUTPUT = Path("build/lan-web/index.html.gz")
NET_COMPANION_BOOT2 = f"atmosphere/contents/{NET_COMPANION_PROGRAM_ID[2:]}/flags/boot2.flag"
NET_COMPANION_NSP = "net-exefs.nsp"
NET_COMPANION_BIN = "playwise-net.bin"
NET_COMPANION_ELF = "playwise-net.elf"
NET_COMPANION_MEMORY_BUDGET_BYTES = 1024 * 1024
NET_COMPANION_MAX_STACK_BYTES = 0x10000
NET_COMPANION_MAX_BSD_TMEM_BYTES = 0x10000
ELF64_HEADER = struct.Struct("<16sHHIQQQIHHHHHH")
ELF64_PROGRAM_HEADER = struct.Struct("<IIQQQQQQ")
PACKAGE_ROOTS = ("switch/", "atmosphere/")
NRO_HEADER_OFFSET = 0x10
NRO_HEADER_SIZE_OFFSET = 0x18
NRO_HEADER_END = 0x80
NRO_ASSET_HEADER_SIZE = 0x38
NRO_MAGIC = 0x304F524E
NRO_ASSET_MAGIC = 0x54455341
NACP_SIZE = 0x4000
NACP_TITLE_SIZE = 0x200
NACP_DISPLAY_VERSION_OFFSET = 0x3060
APP_TITLE = "任我玩".encode("utf-8")
EDEN_APP_TITLE = b"PlayWise Eden Test"
DEVICE_LAB_NRO_TITLE = b"PlayWise DEVICE LAB"
DEVICE_LAB_OVERLAY_TITLE = b"PlayWise Device Lab"
DEVICE_LAB_NRO_UI_MARKER = "准备启用实验后台".encode("utf-8")
DEVICE_LAB_OVERLAY_UI_MARKER = "资格批次（推荐，连续四项）".encode("utf-8")
DEVICE_LAB_ACTIVATION_AB_MARKER = "自由：Timer 激活 A/B".encode("utf-8")
DEVICE_LAB_WARNING_MARKER = "内部取证工具".encode("utf-8")
PLAYWISE_VERSION = read_playwise_version(ROOT)
STANDARD_PACKAGE = f"playwise-{PLAYWISE_VERSION}.zip"
COMPLETE_PACKAGE = f"playwise-complete-{PLAYWISE_VERSION}.zip"
OFFLINE_HTML = ROOT / "tools" / "ptc_frontend" / "playwise-offline.html"
DEVICE_LAB_PACKAGE = f"playwise-device-lab-{PLAYWISE_VERSION}.zip"
EDEN_NRO = "pctc-eden.nro"
PACKAGE_EXPECTATIONS = {"playwise": True}
RELEASE_COMPONENTS = (
    f"{CONTENT_ROOT}/exefs.nsp",
    "switch/playwise/pctc.nro",
    "switch/.overlays/playwise.ovl",
    NET_ADDON_NSP,
    NET_ADDON_WEB,
)
SCANNABLE_RELEASE_COMPONENTS = (
    "switch/playwise/pctc.nro",
    "switch/.overlays/playwise.ovl",
)
FORBIDDEN_RELEASE_MARKERS = (
    b"raw_block",
    b"probe_suspend",
    b"prepare_device_test",
    b"parent_unlock",
    b"set_limit_action",
    b"block_today",
    b"capabilities.json",
    b"control_mode",
    b'"observe"',
    b'"grant"',
    b"lab_session_start",
    b"lab_phase_start",
    b"lab_session_restore",
    b"lab_selfdrive_start",
    b"self_driven_unobserved",
    b"restriction_effect",
    b"timer_activation_ab",
    b"GetPlayTimerSpentTimeForTest",
)
FORBIDDEN_SECRET_MARKERS = (b"replace-with-long-random-secret",)
# The emulator build shares its sources with Release, so scan every public
# artifact for its profile, app root and fixed test secret.
FORBIDDEN_EDEN_MARKERS = (
    b"operation-mode.txt",
    b"Simulate TV mode",
    b"Simulate non-TV mode",
    b"PLAYWISE_EDEN",
    b"eden-test",
    b"playwise-eden",
    b"playwise-eden-test-secret-00000001",
)
NRO_INFORMATION_MARKERS = (
    "版本与更新".encode("utf-8"),
    b"https://github.com/selfuppen/NX-PlayWise",
    b"https://gitee.com/selfuppen/nx-playwise",
    b"https://selfuppen.github.io/NX-PlayWise/",
)


class PackageError(RuntimeError):
    pass


def detect_local_docker_identity(container_name: str) -> tuple[str | None, str | None]:
    """Return the configured image tag and immutable image ID for a local container."""
    try:
        result = subprocess.run(
            [
                "docker", "inspect", container_name,
                "--format", "{{.Config.Image}}\n{{.Image}}",
            ],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=True,
            timeout=5,
        )
    except (OSError, subprocess.SubprocessError):
        return None, None
    lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    image = lines[0] if lines else None
    digest = lines[1] if len(lines) > 1 else None
    if digest and not digest.startswith("sha256:"):
        digest = None
    return image, digest


def resolve_build_identity(
    host: str,
    *,
    build_image: str | None = None,
    build_image_digest: str | None = None,
    docker_container: str | None = DEFAULT_DOCKER_CONTAINER,
) -> tuple[str | None, str | None]:
    image = build_image or os.environ.get("PLAYWISE_BUILD_IMAGE")
    digest = build_image_digest or os.environ.get("PLAYWISE_BUILD_IMAGE_DIGEST")
    if docker_container and host in {"127.0.0.1", "localhost", "::1"} and (not image or not digest):
        detected_image, detected_digest = detect_local_docker_identity(docker_container)
        image = image or detected_image
        digest = digest or detected_digest
    return image, digest


def package_prefix(path: Path) -> str:
    for prefix in PACKAGE_EXPECTATIONS:
        if path.name.startswith(f"{prefix}-") and path.suffix == ".zip":
            return prefix
    raise PackageError(f"unexpected package name: {path.name}")


def safe_zip_members(package: zipfile.ZipFile) -> list[str]:
    names = package.namelist()
    for name in names:
        path = PurePosixPath(name)
        if path.is_absolute() or ".." in path.parts:
            raise PackageError(f"unsafe zip entry: {name}")
    return names


def verify_standard_lan_members(path: Path, names: list[str]) -> None:
    normalized = {PurePosixPath(name.replace("\\", "/")).as_posix().casefold() for name in names}
    for name in (NET_COMPANION_BOOT2, "switch/playwise/remote.json", NET_ADDON_MANIFEST):
        if name.casefold() in normalized:
            raise PackageError(f"{path.name}: standard package contains {name}")


def verify_nro_asset(
    data: bytes,
    label: str,
    *,
    require_icon: bool,
    expected_title: bytes = APP_TITLE,
    expected_version: str = PLAYWISE_VERSION,
) -> None:
    if len(data) < NRO_HEADER_END:
        raise PackageError(f"{label}: overlay is too small for an NRO header")
    magic = struct.unpack_from("<I", data, NRO_HEADER_OFFSET)[0]
    nro_size = struct.unpack_from("<I", data, NRO_HEADER_SIZE_OFFSET)[0]
    if magic != NRO_MAGIC:
        raise PackageError(f"{label}: missing NRO0 header")
    if nro_size < NRO_HEADER_END or nro_size + NRO_ASSET_HEADER_SIZE > len(data):
        raise PackageError(f"{label}: missing NRO asset header")

    asset_magic, asset_version = struct.unpack_from("<II", data, nro_size)
    if asset_magic != NRO_ASSET_MAGIC or asset_version != 0:
        raise PackageError(f"{label}: invalid NRO asset header")
    icon_offset, icon_size = struct.unpack_from("<QQ", data, nro_size + 0x08)
    nacp_offset, nacp_size = struct.unpack_from("<QQ", data, nro_size + 0x18)
    if require_icon and icon_size == 0:
        raise PackageError(f"{label}: missing icon asset")
    if icon_size and nro_size + icon_offset + icon_size > len(data):
        raise PackageError(f"{label}: invalid icon metadata bounds")
    if nacp_size != NACP_SIZE:
        raise PackageError(f"{label}: missing 0x4000-byte NACP metadata")
    nacp_start = nro_size + nacp_offset
    nacp_end = nacp_start + nacp_size
    if nacp_offset < NRO_ASSET_HEADER_SIZE or nacp_end > len(data):
        raise PackageError(f"{label}: invalid NACP metadata bounds")
    title = data[nacp_start : nacp_start + NACP_TITLE_SIZE].split(b"\0", 1)[0]
    if title != expected_title:
        raise PackageError(f"{label}: NACP title must be {expected_title.decode('utf-8')}")
    display_version = data[nacp_start + NACP_DISPLAY_VERSION_OFFSET : nacp_start + NACP_DISPLAY_VERSION_OFFSET + 16].split(b"\0", 1)[0]
    if display_version.decode("ascii", errors="replace") != expected_version:
        raise PackageError(f"{label}: NACP version must be {expected_version}")


def verify_eden_nro(path: Path, manifest: dict) -> None:
    """Verify the emulator-only NRO is present, self-identifying and isolated."""
    if manifest.get("profile") != "eden-test" or manifest.get("playwise_version") != PLAYWISE_VERSION:
        raise PackageError("invalid Eden manifest profile or version")
    if not path.is_file():
        raise PackageError(f"missing Eden NRO: {path}")
    data = path.read_bytes()
    verify_nro_asset(data, path.name, require_icon=True, expected_title=EDEN_APP_TITLE)
    embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
    if embedded not in data:
        raise PackageError(f"{path.name}: does not embed the Eden manifest")
    release_ids = re.findall(rb"playwise-[0-9A-Za-z.-]+\+[0-9a-f]{12}\.[0-9a-f]{16}", data)
    if any(value.decode("ascii") != manifest.get("release_id") for value in release_ids):
        raise PackageError(f"{path.name}: contains a stale compiled release identity")
    for marker in (b"EDEN TEST", b"playwise-eden", b"playwise-eden-test-secret-00000001"):
        if marker not in data:
            raise PackageError(f"{path.name}: missing Eden marker {marker.decode('ascii')}")


def verify_package_zip(
    path: Path,
    prefix: str | None = None,
    *,
    expected_manifest: dict | None = None,
) -> None:
    expected_prefix = prefix or package_prefix(path)
    expect_boot2 = PACKAGE_EXPECTATIONS[expected_prefix]
    with zipfile.ZipFile(path) as package:
        names = safe_zip_members(package)
        unexpected = [name for name in names if not name.startswith(PACKAGE_ROOTS)]
        if unexpected:
            raise PackageError(f"{path.name}: package contains non-runtime entries: {', '.join(unexpected)}")
        verify_standard_lan_members(path, names)
        missing_defaults = [name for name in APP_DEFAULT_FILES if name not in names]
        if missing_defaults:
            raise PackageError(f"{path.name}: missing install defaults: {', '.join(missing_defaults)}")
        forbidden_mutable = [name for name in APP_MUTABLE_SEEDS if name in names]
        if forbidden_mutable:
            raise PackageError(f"{path.name}: package must not overwrite runtime data: {', '.join(forbidden_mutable)}")
        config = json.loads(package.read(f"{APP_DEFAULTS}/config.json").decode("utf-8"))
        for default_name in APP_DEFAULT_FILES[1:]:
            json.loads(package.read(default_name).decode("utf-8"))
        if APP_BUILD not in names:
            raise PackageError(f"{path.name}: missing {APP_BUILD}")
        build = json.loads(package.read(APP_BUILD).decode("utf-8"))
        if APP_ARTIFACTS not in names:
            raise PackageError(f"{path.name}: missing {APP_ARTIFACTS}")
        try:
            artifacts = json.loads(package.read(APP_ARTIFACTS).decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise PackageError(f"{path.name}: invalid {APP_ARTIFACTS}: {exc}") from exc
        manifest = build if expected_manifest is None else expected_manifest
        component_data = {name: package.read(name) for name in RELEASE_COMPONENTS if name in names}
        nro_data = component_data.get("switch/playwise/pctc.nro")
        overlay_data = component_data.get("switch/.overlays/playwise.ovl")
        package_payloads = {name: package.read(name) for name in names if not name.endswith("/")}
    if any(key in config for key in ("grant_secret", "control_mode", "allow_unlimited_to_limited")):
        raise PackageError(f"{path.name}: config contains removed secret or mode fields")
    if "switch/playwise/credentials.json" in names or "switch/playwise/capabilities.json" in names:
        raise PackageError(f"{path.name}: release must not seed credentials or capabilities")
    if expected_manifest is not None and build != expected_manifest:
        raise PackageError(f"{path.name}: package build.json differs from the generated release manifest")
    if manifest.get("profile") != "release":
        raise PackageError(f"{path.name}: build manifest is not a release profile")
    if manifest.get("playwise_version") != PLAYWISE_VERSION:
        raise PackageError(f"{path.name}: manifest version must be {PLAYWISE_VERSION}")
    if not isinstance(artifacts, dict) or artifacts.get("schema_version") != 1 or \
            artifacts.get("release_id") != manifest.get("release_id"):
        raise PackageError(f"{path.name}: invalid package artifact identity")
    artifact_entries = artifacts.get("artifacts")
    if not isinstance(artifact_entries, dict) or set(artifact_entries) != set(RELEASE_COMPONENTS):
        raise PackageError(f"{path.name}: package artifact list must match release components")
    for member_name in RELEASE_COMPONENTS:
        entry = artifact_entries.get(member_name)
        data = component_data.get(member_name)
        if not isinstance(entry, dict) or data is None or entry.get("size") != len(data) or \
                entry.get("sha256") != hashlib.sha256(data).hexdigest():
            raise PackageError(f"{path.name}: artifact digest mismatch for {member_name}")
    for member_name, data in package_payloads.items():
        for marker in FORBIDDEN_SECRET_MARKERS:
            if marker in data:
                raise PackageError(f"{path.name}: {member_name} contains forbidden secret marker {marker.decode('ascii')}")
        for marker in FORBIDDEN_EDEN_MARKERS:
            if marker in data:
                raise PackageError(f"{path.name}: {member_name} contains forbidden Eden marker {marker.decode('ascii')}")
    boot2 = f"{CONTENT_ROOT}/flags/boot2.flag"
    exefs = f"{CONTENT_ROOT}/exefs.nsp"
    nro = "switch/playwise/pctc.nro"
    overlay = "switch/.overlays/playwise.ovl"
    if (boot2 in names) != expect_boot2:
        raise PackageError(f"{path.name}: unexpected boot2.flag state")
    if expect_boot2 and exefs not in names:
        raise PackageError(f"{path.name}: missing exefs.nsp")
    if nro not in names:
        raise PackageError(f"{path.name}: missing pctc.nro")
    if expect_boot2 and overlay not in names:
        raise PackageError(f"{path.name}: missing playwise.ovl")
    if expect_boot2 and overlay_data is not None:
        verify_nro_asset(overlay_data, f"{path.name}: playwise.ovl", require_icon=False)
    if nro_data is not None:
        verify_nro_asset(nro_data, f"{path.name}: pctc.nro", require_icon=True)
        for marker in NRO_INFORMATION_MARKERS:
            if marker not in nro_data:
                raise PackageError(f"{path.name}: pctc.nro is missing software information marker {marker!r}")
    embedded_manifest = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
    for member_name in RELEASE_COMPONENTS:
        data = component_data.get(member_name)
        if data is None:
            raise PackageError(f"{path.name}: missing release component {member_name}")
        if not data:
            raise PackageError(f"{path.name}: empty release component {member_name}")
    lan_web_data = component_data[NET_ADDON_WEB]
    if not 1 <= len(lan_web_data) <= NET_ADDON_WEB_MAX_BYTES:
        raise PackageError(f"{path.name}: {NET_ADDON_WEB} exceeds size limit")
    try:
        lan_html = zlib.decompress(lan_web_data, 16 + zlib.MAX_WBITS)
    except (OSError, EOFError, zlib.error) as exc:
        raise PackageError(f"{path.name}: invalid {NET_ADDON_WEB}: {exc}") from exc
    if not lan_html or b"PlayWise LAN" not in lan_html:
        raise PackageError(f"{path.name}: {NET_ADDON_WEB} is missing PlayWise LAN marker")
    for member_name in SCANNABLE_RELEASE_COMPONENTS:
        data = component_data[member_name]
        if embedded_manifest not in data:
            raise PackageError(f"{path.name}: {member_name} does not embed the package manifest")
        for marker in FORBIDDEN_RELEASE_MARKERS:
            if marker in data:
                label = marker.decode("ascii")
                raise PackageError(f"{path.name}: {member_name} contains forbidden Release marker {label}")


def verify_device_lab_zip(path: Path) -> None:
    with zipfile.ZipFile(path) as package:
        names = safe_zip_members(package)
        build_path = "switch/playwise-device-lab/build.json"
        exefs_path = f"{DEVICE_LAB_CONTENT_ROOT}/exefs.nsp"
        nro_path = "switch/playwise-device-lab/playwise-device-lab.nro"
        overlay_path = "switch/.overlays/playwise-device-lab.ovl"
        flags_dir = f"{DEVICE_LAB_CONTENT_ROOT}/flags/"
        required = {build_path, exefs_path, nro_path, overlay_path, flags_dir, "DEVICE-LAB.txt"}
        missing = sorted(required.difference(names))
        if missing:
            raise PackageError(f"{path.name}: missing Device Lab entries: {', '.join(missing)}")
        if any(name.endswith("/boot2.flag") for name in names):
            raise PackageError(f"{path.name}: Device Lab must not enable boot2.flag by default")
        manifest = json.loads(package.read(build_path).decode("utf-8"))
        if manifest.get("profile") != "device-lab" or manifest.get("playwise_version") != PLAYWISE_VERSION:
            raise PackageError(f"{path.name}: invalid Device Lab manifest profile or version")
        embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
        nro_data = package.read(nro_path)
        overlay_data = package.read(overlay_path)
        if embedded not in nro_data:
            raise PackageError(f"{path.name}: {nro_path} does not embed the Device Lab manifest")
        if embedded not in overlay_data:
            raise PackageError(f"{path.name}: {overlay_path} does not embed the Device Lab manifest")
        if DEVICE_LAB_NRO_UI_MARKER not in nro_data:
            raise PackageError(f"{path.name}: {nro_path} does not contain the Chinese guided UI")
        if DEVICE_LAB_OVERLAY_UI_MARKER not in overlay_data:
            raise PackageError(f"{path.name}: {overlay_path} does not contain the Chinese guided UI")
        if DEVICE_LAB_ACTIVATION_AB_MARKER not in overlay_data:
            raise PackageError(f"{path.name}: {overlay_path} does not contain the timer activation A/B UI")
        if DEVICE_LAB_WARNING_MARKER not in package.read("DEVICE-LAB.txt"):
            raise PackageError(f"{path.name}: DEVICE-LAB.txt is not localized")
        lab_version = device_lab_nacp_version(PLAYWISE_VERSION)
        verify_nro_asset(package.read(nro_path), f"{path.name}: playwise-device-lab.nro", require_icon=False,
            expected_title=DEVICE_LAB_NRO_TITLE, expected_version=lab_version)
        verify_nro_asset(package.read(overlay_path), f"{path.name}: playwise-device-lab.ovl", require_icon=False,
            expected_title=DEVICE_LAB_OVERLAY_TITLE, expected_version=lab_version)


def verify_complete_package(path: Path, standard_package: Path, offline_html: Path = OFFLINE_HTML) -> bytes:
    expected = {standard_package.name, "playwise-offline.html"}
    with zipfile.ZipFile(path) as package:
        names = safe_zip_members(package)
        if len(names) != len(set(names)):
            raise PackageError(f"{path.name}: complete package contains duplicate entries")
        if set(names) != expected:
            details = ", ".join(sorted(names)) or "<empty>"
            raise PackageError(f"{path.name}: complete package must contain only {', '.join(sorted(expected))}; got {details}")
        embedded_standard = package.read(standard_package.name)
        embedded_html = package.read("playwise-offline.html")
    if embedded_standard != standard_package.read_bytes():
        raise PackageError(f"{path.name}: embedded standard package differs from {standard_package.name}")
    if embedded_html != offline_html.read_bytes():
        raise PackageError(f"{path.name}: embedded playwise-offline.html differs from the generated standalone page")
    return embedded_html


def write_offline_release_asset(path: Path, verified_html: bytes) -> None:
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}-", delete=False) as output:
            temporary = Path(output.name)
            output.write(verified_html)
        temporary.replace(path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def verify_flat_sysmodule(path: Path, manifest: dict, *, release: bool) -> None:
    if not path.is_file():
        raise PackageError(f"missing uncompressed sysmodule verification image: {path}")
    data = path.read_bytes()
    embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
    if embedded not in data:
        raise PackageError(f"{path.name}: sysmodule does not embed its generated manifest")
    if release:
        for marker in FORBIDDEN_RELEASE_MARKERS:
            if marker in data:
                raise PackageError(f"{path.name}: sysmodule contains forbidden Release marker {marker.decode('ascii')}")
        for marker in FORBIDDEN_SECRET_MARKERS:
            if marker in data:
                raise PackageError(f"{path.name}: sysmodule contains forbidden secret marker {marker.decode('ascii')}")
    for marker in FORBIDDEN_EDEN_MARKERS:
        if marker in data:
            raise PackageError(f"{path.name}: sysmodule contains forbidden Eden marker {marker.decode('ascii')}")


def page_align_bytes(size: int) -> int:
    return (size + 0xfff) & ~0xfff


def net_companion_elf_memory_bytes(path: Path) -> int:
    """Sum the 4 KiB page-rounded memory size of each AArch64 PT_LOAD."""
    try:
        with path.open("rb") as stream:
            file_size = os.fstat(stream.fileno()).st_size
            header = stream.read(ELF64_HEADER.size)
            if len(header) != ELF64_HEADER.size:
                raise PackageError(f"{path}: truncated ELF64 header")
            ident, _, machine, version, _, phoff, _, _, ehsize, phsize, phnum, *_ = (
                ELF64_HEADER.unpack(header)
            )
            if ident[:7] != b"\x7fELF\x02\x01\x01" or version != 1:
                raise PackageError(f"{path}: expected a little-endian ELF64 image")
            if machine != 183:
                raise PackageError(f"{path}: expected AArch64 ELF64 (e_machine=183), got {machine}")
            if (ehsize != ELF64_HEADER.size or phsize != ELF64_PROGRAM_HEADER.size
                    or not 0 < phnum < 0xffff or phoff < ehsize
                    or phoff + phnum * phsize > file_size):
                raise PackageError(f"{path}: invalid ELF64 program header table")
            stream.seek(phoff)
            total = 0
            for _ in range(phnum):
                entry = stream.read(phsize)
                if len(entry) != phsize:
                    raise PackageError(f"{path}: truncated ELF64 program header")
                kind, _, offset, _, _, filesz, memsz, _ = ELF64_PROGRAM_HEADER.unpack(entry)
                if kind == 1:  # PT_LOAD
                    if memsz < filesz or (filesz and offset + filesz > file_size):
                        raise PackageError(f"{path}: invalid ELF64 PT_LOAD file range")
                    total += page_align_bytes(memsz)
            if not total:
                raise PackageError(f"{path}: ELF64 has no nonempty PT_LOAD segments")
            return total
    except OSError as exc:
        raise PackageError(f"{path}: cannot read net companion ELF: {exc}") from exc


def net_companion_bsd_tmem_bytes(path: Path) -> int:
    try:
        source = path.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as exc:
        raise PackageError(f"{path}: cannot read BSD configuration: {exc}") from exc
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
    configs = re.findall(r"\bSocketInitConfig\s+minimal_cfg\s*=\s*\{([^{}]*)\}\s*;", source)
    if len(configs) != 1:
        raise PackageError(f"{path}: expected one SocketInitConfig minimal_cfg initializer")
    fields: dict[str, str] = {}
    for entry in configs[0].strip().rstrip(",").split(","):
        match = re.fullmatch(r"\s*\.(\w+)\s*=\s*([^\n]+?)\s*", entry)
        if not match or match[1] in fields:
            raise PackageError(f"{path}: invalid minimal_cfg designated initializer")
        fields[match[1]] = match[2]

    def read_size(name: str, default: str = "") -> int:
        value = fields.get(name, default)
        if not re.fullmatch(r"(?:0[xX][0-9a-fA-F]+|0|[1-9][0-9]*)[uU]?", value):
            raise PackageError(f"{path}: minimal_cfg.{name} must be an integer literal")
        try:
            result = int(value.rstrip("uU"), 0)
        except ValueError as exc:
            raise PackageError(f"{path}: invalid minimal_cfg.{name} literal") from exc
        if result > 0xffffffff:
            raise PackageError(f"{path}: minimal_cfg.{name} exceeds uint32")
        return result

    tx, rx = read_size("tcp_tx_buf_size"), read_size("tcp_rx_buf_size")
    efficiency = read_size("sb_efficiency")
    if not efficiency:
        raise PackageError(f"{path}: minimal_cfg.sb_efficiency must be positive")
    # libnx socket.c passes these fields to bsd.c, which uses TCP maxima
    # when nonzero and rounds the buffer sum before applying sb_efficiency.
    buffers = (read_size("tcp_tx_buf_max_size", "0") or tx) + (
        read_size("tcp_rx_buf_max_size", "0") or rx
    ) + read_size("udp_tx_buf_size", "0") + read_size("udp_rx_buf_size", "0")
    return page_align_bytes(buffers) * efficiency


def verify_net_addon(path: Path, manifest: dict, artifacts: dict[str, bytes]) -> None:
    if not path.is_file() or not path.stat().st_size:
        raise PackageError(f"missing or empty LAN addon package: {path}")
    try:
        with zipfile.ZipFile(path) as package:
            names = safe_zip_members(package)
            if any(PurePosixPath(name).name.casefold() == "boot2.flag" for name in names):
                raise PackageError(f"{path.name}: LAN addon must not contain boot2.flag")
            if len(names) != len(set(names)):
                raise PackageError(f"{path.name}: duplicate LAN addon ZIP member")
            files = set()
            for entry in package.infolist():
                name = entry.filename
                kind = stat.S_IFMT(entry.external_attr >> 16)
                if entry.orig_filename != name or entry.flag_bits & 1:
                    raise PackageError(f"{path.name}: invalid LAN addon ZIP member: {name}")
                if entry.is_dir():
                    if name[:-1] not in NET_ADDON_PARENT_DIRS or entry.file_size or kind not in (0, stat.S_IFDIR):
                        raise PackageError(f"{path.name}: unexpected LAN addon directory: {name}")
                elif kind in (0, stat.S_IFREG) and not entry.external_attr & 0x10:
                    files.add(name)
                else:
                    raise PackageError(f"{path.name}: invalid LAN addon file: {name}")
            missing = sorted(NET_ADDON_EXPECTED_FILES - files)
            unexpected = sorted(files - NET_ADDON_EXPECTED_FILES)
            if missing or unexpected:
                raise PackageError(f"{path.name}: LAN addon file whitelist mismatch: {missing=}, {unexpected=}")
            for name, data in artifacts.items():
                if package.getinfo(name).file_size != len(data) or package.read(name) != data:
                    raise PackageError(f"{path.name}: packaged {name} differs from the verified build artifact")
            actual = json.loads(package.read(NET_ADDON_MANIFEST).decode("utf-8"))
            expected = addon_manifest(manifest, artifacts)
            # Compare JSON types as well as values (Python treats False and 0 as equal).
            if json.dumps(actual, sort_keys=True) != json.dumps(expected, sort_keys=True):
                raise PackageError(f"{path.name}: {NET_ADDON_MANIFEST} identity or artifact digest mismatch")
    except (OSError, ValueError, EOFError, NotImplementedError, zipfile.BadZipFile, zlib.error) as exc:
        raise PackageError(f"{path.name}: invalid LAN addon package: {exc}") from exc


def verify_net_companion(
    manifest: dict, *, standard_package: Path | None = None, package_dir: Path | None = None,
) -> None:
    switch_dir = ROOT / "build" / "switch"
    nsp = switch_dir / NET_COMPANION_NSP
    if not nsp.is_file() or nsp.stat().st_size == 0:
        raise PackageError(f"missing or empty net companion NSP: {nsp}")
    verify_flat_sysmodule(switch_dir / NET_COMPANION_BIN, manifest, release=True)

    config_path = ROOT / "net_companion" / "sysmodule.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    if not isinstance(config, dict):
        raise PackageError(f"{config_path}: expected a JSON object")
    if config.get("program_id") != NET_COMPANION_PROGRAM_ID:
        raise PackageError(f"{config_path}: program_id must be {NET_COMPANION_PROGRAM_ID}")
    if config.get("service_host") != []:
        raise PackageError(f"{config_path}: service_host must be empty")
    if config.get("service_access") != ["fsp-srv", "time:u", "spl:", "bsd:u", "nifm:u", "pctc:u"]:
        raise PackageError(f"{config_path}: unexpected service_access for the net companion")

    stack_setting = config.get("main_thread_stack_size")
    try:
        stack_bytes = int(stack_setting, 0) if isinstance(stack_setting, str) else stack_setting
    except ValueError as exc:
        raise PackageError(f"{config_path}: invalid main_thread_stack_size") from exc
    if type(stack_bytes) is not int or not 0 < stack_bytes <= NET_COMPANION_MAX_STACK_BYTES:
        raise PackageError(
            f"{config_path}: main_thread_stack_size must be 1..{NET_COMPANION_MAX_STACK_BYTES} bytes"
        )
    bsd_tmem_bytes = net_companion_bsd_tmem_bytes(ROOT / "net_companion" / "source" / "main.c")
    if not 0 < bsd_tmem_bytes <= NET_COMPANION_MAX_BSD_TMEM_BYTES:
        raise PackageError(
            f"net companion BSD transfer memory is {bsd_tmem_bytes} bytes, "
            f"expected 1..{NET_COMPANION_MAX_BSD_TMEM_BYTES}"
        )
    elf_mem_bytes = net_companion_elf_memory_bytes(switch_dir / NET_COMPANION_ELF)
    total = elf_mem_bytes + stack_bytes + bsd_tmem_bytes
    report = f"ELF PT_LOAD {elf_mem_bytes} + stack {stack_bytes} + BSD transfer {bsd_tmem_bytes} = {total} bytes"
    if total > NET_COMPANION_MEMORY_BUDGET_BYTES:
        raise PackageError(
            f"net companion memory budget exceeded: {report} > {NET_COMPANION_MEMORY_BUDGET_BYTES} bytes"
        )

    if standard_package is not None:
        with zipfile.ZipFile(standard_package) as package:
            names = package.namelist()
            verify_standard_lan_members(standard_package, names)
            if package.read(NET_ADDON_NSP) != nsp.read_bytes():
                raise PackageError(f"{standard_package.name}: packaged {NET_ADDON_NSP} differs from the verified build artifact")
            if package.read(NET_ADDON_WEB) != (ROOT / NET_ADDON_WEB_OUTPUT).read_bytes():
                raise PackageError(f"{standard_package.name}: packaged {NET_ADDON_WEB} differs from the verified build artifact")

    try:
        read_lan_web(ROOT / NET_ADDON_WEB_OUTPUT, require_marker=True)
    except (OSError, ValueError) as exc:
        raise PackageError(str(exc)) from exc
    if package_dir is not None:
        addon = package_dir / f"{NET_ADDON_PACKAGE_PREFIX}{manifest['playwise_version']}.zip"
        if addon.is_file():
            web = read_lan_web(ROOT / NET_ADDON_WEB_OUTPUT, require_marker=True)
            verify_net_addon(addon, manifest, {NET_ADDON_NSP: nsp.read_bytes(), NET_ADDON_WEB: web})
    print(f"net companion memory: {report} / {NET_COMPANION_MEMORY_BUDGET_BYTES} bytes")


def verify_packaged_artifacts(path: Path, manifest: dict) -> None:
    with zipfile.ZipFile(path) as package:
        package_manifest = json.loads(package.read(APP_BUILD).decode("utf-8"))
        if package_manifest != manifest:
            raise PackageError(f"{path.name}: package build.json differs from the generated release manifest")
        expected = {
            f"{CONTENT_ROOT}/exefs.nsp": ROOT / "build" / "switch" / "exefs.nsp",
            "switch/playwise/pctc.nro": ROOT / "build" / "switch" / "pctc.nro",
            "switch/.overlays/playwise.ovl": ROOT / "build" / "switch" / "playwise.ovl",
            NET_ADDON_NSP: ROOT / "build" / "switch" / NET_COMPANION_NSP,
            NET_ADDON_WEB: ROOT / NET_ADDON_WEB_OUTPUT,
        }
        for member_name, artifact in expected.items():
            if package.read(member_name) != artifact.read_bytes():
                raise PackageError(f"{path.name}: packaged {member_name} differs from the verified build artifact")


def latest_packages(
    package_dir: Path, target_packages: set[str] | None = None, *, net_addon_package: Path | None = None,
) -> dict[str, Path]:
    all_map = {
        "playwise": package_dir / STANDARD_PACKAGE,
        "complete": package_dir / COMPLETE_PACKAGE,
        "device_lab": package_dir / DEVICE_LAB_PACKAGE,
    }
    if target_packages is None:
        active_targets = {"playwise", "complete", "device_lab"}
    else:
        active_targets = target_packages

    result: dict[str, Path] = {}
    expected_names: set[str] = set()
    for target in active_targets:
        pkg_path = all_map.get(target)
        if pkg_path is not None:
            result[target] = pkg_path
            expected_names.add(pkg_path.name)

    missing = [path.name for path in result.values() if not path.is_file()]
    if missing:
        raise PackageError(f"missing generated package: {', '.join(missing)}")
    if target_packages is None or target_packages == {"playwise", "complete", "device_lab"}:
        zip_names = {path.name for path in package_dir.glob("*.zip")}
        if net_addon_package is not None:
            zip_names.discard(net_addon_package.name)
        if zip_names != expected_names:
            raise PackageError("release build must produce exactly the standard, complete and device lab public zips")
    return result


def host_git_autocrlf() -> str | None:
    """Use the checkout's effective normalization, not the container's global Git config."""
    try:
        result = subprocess.run(["git", "config", "--get", "core.autocrlf"], cwd=ROOT,
                                capture_output=True, text=True, check=False)
    except OSError:
        return None  # Manifest Git failures still remain dirty, never force clean.
    if result.returncode == 1:
        return "false"  # Git's unset default.
    if result.returncode != 0:
        return None
    value = result.stdout.strip().lower()
    aliases = {"yes": "true", "on": "true", "1": "true", "no": "false", "off": "false", "0": "false"}
    value = aliases.get(value, value)
    if value not in ("true", "false", "input"):
        raise PackageError("cannot identify host Git newline policy")
    return value


def _resolve_preview_scope(only: str, preview_scope: str | None) -> str:
    resolved = ("docs" if only == "all" else "docs-zh") if preview_scope is None else preview_scope
    if resolved not in SCOPES:
        raise PackageError(f"unknown preview scope: {resolved}")
    return resolved


def container_command(
    container_path: str = DEFAULT_CONTAINER_PATH,
    *,
    only: str = "default",
    with_eden: bool = True,
    with_device_lab: bool = False,
    with_net_companion: bool = False,
    with_usage_probe: bool = False,
    with_pctl_capture: bool = False,
    with_complete: bool = False,
    with_previews: bool = False,
    preview_scope: str | None = None,
    clean: bool = False,
    run_tests: bool = True,
    jobs: int | None = None,
    build_image: str | None = None,
    build_image_digest: str | None = None,
    manual_verification: tuple[str, str, str] | None = None,
    git_autocrlf: str | None = None,
) -> str:
    path = "/opt/devkitpro/devkitA64/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
    job_flag = f"-j{jobs} " if jobs else "-j "

    clean_cmd = ""
    if clean:
        clean_eden = " CLEAN_EDEN=1" if with_eden else ""
        clean_cmd = f"make clean{clean_eden} && "

    targets: list[str] = []
    if only == "all":
        with_previews = True
        targets.append("packages")
        if with_eden:
            targets.append("eden-test-nro")
    elif only == "playwise":
        targets.append("package-playwise")
    elif only == "complete":
        targets.append("package-complete")
    elif only == "device-lab":
        targets.append("device-lab-package")
    elif only == "eden":
        targets.append("eden-test-nro")
    elif only == "previews":
        with_previews = True
    elif only == "default":
        if with_complete:
            targets.append("package-complete")
        else:
            targets.append("package-playwise")
        if with_device_lab:
            targets.append("device-lab-package")
        if with_eden:
            targets.append("eden-test-nro")
    else:
        raise PackageError(f"unknown package target: {only}")

    if with_usage_probe:
        targets.append("usage-probe-package")
    if with_pctl_capture:
        targets.append("pctl-capture-package")
    if with_net_companion and only in ("eden", "device-lab", "previews"):
        targets.append("net-companion-nsp")

    targets_str = f"make {job_flag}{' '.join(targets)}"
    test_cmd = f"make {job_flag}test && " if (run_tests and only != "previews") else ""
    preview_scope = _resolve_preview_scope(only, preview_scope)
    preview_cmd = (f"make {job_flag}ui-previews PREVIEW_SCOPE={preview_scope} PREVIEW_JOBS={jobs or 8} && "
                   if with_previews else "")
    sync_cmd = (f"python3 tools/build/sync_doc_previews.py --scope {preview_scope} && "
                if with_previews else "")
    identity_exports = ""
    if build_image:
        identity_exports += f" PLAYWISE_BUILD_IMAGE={shlex.quote(build_image)}"
    if build_image_digest:
        identity_exports += f" PLAYWISE_BUILD_IMAGE_DIGEST={shlex.quote(build_image_digest)}"
    if git_autocrlf is not None:
        if git_autocrlf not in ("true", "false", "input"):
            raise PackageError("invalid host Git newline policy")
        identity_exports += f" PLAYWISE_GIT_AUTOCRLF={shlex.quote(git_autocrlf)}"
    verification_exports = ""
    if manual_verification is not None:
        model, hos, atmosphere = manual_verification
        verification_exports = (
            "PLAYWISE_MANUAL_DEVICE_VERIFIED=1 "
            f"PLAYWISE_VERIFIED_MODEL={shlex.quote(model)} "
            f"PLAYWISE_VERIFIED_HOS={shlex.quote(hos)} "
            f"PLAYWISE_VERIFIED_ATMOSPHERE={shlex.quote(atmosphere)} "
        )
    targets_str = verification_exports + targets_str
    container_script = (
        "export DEVKITPRO=/opt/devkitpro "
        "DEVKITARM=/opt/devkitpro/devkitARM "
        "DEVKITA64=/opt/devkitpro/devkitA64 "
        f"PATH={shlex.quote(path)}{identity_exports} "
        f"&& cd {shlex.quote(container_path)} "
        f"&& {clean_cmd}{test_cmd}{preview_cmd}{sync_cmd}"
        f"{targets_str if only != 'previews' or with_net_companion else 'true'}"
    )
    return f"sh -lc {shlex.quote(container_script)}"


def ssh_command(
    host: str = DEFAULT_SSH_HOST,
    port: int = DEFAULT_SSH_PORT,
    user: str = DEFAULT_SSH_USER,
    container_path: str = DEFAULT_CONTAINER_PATH,
    identity: Path | None = None,
    *,
    known_hosts: Path | None = None,
    only: str = "default",
    with_eden: bool = True,
    with_device_lab: bool = False,
    with_net_companion: bool = False,
    with_usage_probe: bool = False,
    with_pctl_capture: bool = False,
    with_complete: bool = False,
    with_previews: bool = False,
    preview_scope: str | None = None,
    clean: bool = False,
    run_tests: bool = True,
    jobs: int | None = None,
    build_image: str | None = None,
    build_image_digest: str | None = None,
    manual_verification: tuple[str, str, str] | None = None,
    git_autocrlf: str | None = None,
) -> list[str]:
    command = ["ssh", "-p", str(port), "-o", "ConnectTimeout=10"]
    if host in LOOPBACK_HOSTS and known_hosts is not None:
        # Git for Windows SSH treats Python's os.devnull (nul) as a checkout file.
        command.extend(["-o", "StrictHostKeyChecking=accept-new", "-o",
                        f'UserKnownHostsFile "{known_hosts.as_posix()}"'])
    if identity is not None:
        command.extend(["-i", str(identity)])
    command.extend([
        f"{user}@{host}",
        container_command(
            container_path,
            only=only,
            with_eden=with_eden,
            with_device_lab=with_device_lab,
            with_net_companion=with_net_companion,
            with_usage_probe=with_usage_probe,
            with_pctl_capture=with_pctl_capture,
            with_complete=with_complete,
            with_previews=with_previews,
            preview_scope=preview_scope,
            clean=clean,
            run_tests=run_tests,
            jobs=jobs,
            build_image=build_image,
            build_image_digest=build_image_digest,
            manual_verification=manual_verification,
            git_autocrlf=git_autocrlf,
        ),
    ])
    return command


def run_container(
    host: str = DEFAULT_SSH_HOST,
    port: int = DEFAULT_SSH_PORT,
    user: str = DEFAULT_SSH_USER,
    container_path: str = DEFAULT_CONTAINER_PATH,
    identity: Path | None = None,
    *,
    only: str = "default",
    with_eden: bool = True,
    with_device_lab: bool = False,
    with_net_companion: bool = False,
    with_usage_probe: bool = False,
    with_pctl_capture: bool = False,
    with_complete: bool = False,
    with_previews: bool = False,
    preview_scope: str | None = None,
    clean: bool = False,
    run_tests: bool = True,
    jobs: int | None = None,
    build_image: str | None = None,
    build_image_digest: str | None = None,
    manual_verification: tuple[str, str, str] | None = None,
) -> None:
    temporary = tempfile.TemporaryDirectory(prefix="playwise-build-ssh-") if host in LOOPBACK_HOSTS else nullcontext()
    with temporary as directory:
        command = ssh_command(
            host,
            port,
            user,
            container_path,
            identity,
            known_hosts=Path(directory) / "known_hosts" if directory else None,
            only=only,
            with_eden=with_eden,
            with_device_lab=with_device_lab,
            with_net_companion=with_net_companion,
            with_usage_probe=with_usage_probe,
            with_pctl_capture=with_pctl_capture,
            with_complete=with_complete,
            with_previews=with_previews,
            preview_scope=preview_scope,
            clean=clean,
            run_tests=run_tests,
            jobs=jobs,
            build_image=build_image,
            build_image_digest=build_image_digest,
            manual_verification=manual_verification,
            git_autocrlf=host_git_autocrlf(),
        )
        process = subprocess.run(command, cwd=ROOT, stdin=None)
    return_code = process.returncode
    if return_code != 0:
        raise PackageError(f"container package command failed with exit code {return_code}")


def remove_path(path: Path) -> None:
    try:
        if path.is_dir():
            shutil.rmtree(path, ignore_errors=True)
        elif path.exists():
            path.unlink()
    except OSError:
        pass


def clean_package_results(package_dir: Path) -> None:
    package_dir = package_dir.resolve()
    expected_root = (ROOT / "build" / "packages").resolve()
    if package_dir != expected_root:
        raise PackageError(f"refusing to clean unexpected package directory: {package_dir}")
    remove_path(package_dir)
    package_dir.mkdir(parents=True)


def build_and_verify(
    host: str = DEFAULT_SSH_HOST,
    port: int = DEFAULT_SSH_PORT,
    user: str = DEFAULT_SSH_USER,
    container_path: str = DEFAULT_CONTAINER_PATH,
    identity: Path | None = None,
    *,
    only: str = "default",
    with_eden: bool = True,
    with_device_lab: bool = False,
    with_net_companion: bool = False,
    with_usage_probe: bool = False,
    with_pctl_capture: bool = False,
    with_complete: bool = False,
    with_previews: bool = False,
    preview_scope: str | None = None,
    clean: bool = False,
    run_tests: bool = True,
    jobs: int | None = None,
    build_image: str | None = None,
    build_image_digest: str | None = None,
    docker_container: str | None = DEFAULT_DOCKER_CONTAINER,
    manual_verification: tuple[str, str, str] | None = None,
) -> None:
    if manual_verification is not None:
        if only not in ("all", "playwise", "complete", "default") or not all(value.strip() for value in manual_verification):
            raise PackageError("manual device verification requires a release package and nonempty model, HOS and Atmosphère")
    overall_t0 = time.perf_counter()
    package_dir = ROOT / "build" / "packages"
    offline_release_asset = package_dir / OFFLINE_HTML.name
    device_lab_dir = ROOT / "build" / "device-lab"
    eden_dir = ROOT / "build" / "eden-test"
    preview_scope = _resolve_preview_scope(only, preview_scope)

    if only == "all":
        target_pkgs = {"playwise", "complete", "device_lab"}
        check_eden = with_eden
        with_previews = True
    elif only == "playwise":
        target_pkgs = {"playwise"}
        check_eden = False
    elif only == "complete":
        target_pkgs = {"playwise", "complete"}
        check_eden = False
    elif only == "device-lab":
        target_pkgs = {"device_lab"}
        check_eden = False
    elif only == "eden":
        target_pkgs = set()
        check_eden = True
    elif only == "previews":
        target_pkgs = set()
        check_eden = False
        with_previews = True
    elif only == "default":
        target_pkgs = {"playwise"}
        if with_complete:
            target_pkgs.add("complete")
        if with_device_lab:
            target_pkgs.add("device_lab")
        check_eden = with_eden
    else:
        raise PackageError(f"unknown package target: {only}")

    if "playwise" in target_pkgs:
        offline_release_asset.unlink(missing_ok=True)
    if "playwise" in target_pkgs or with_net_companion:
        switch_dir = ROOT / "build" / "switch"
        (switch_dir / NET_COMPANION_NSP).unlink(missing_ok=True)
        (switch_dir / NET_COMPANION_BIN).unlink(missing_ok=True)
        (switch_dir / NET_COMPANION_ELF).unlink(missing_ok=True)
        (ROOT / NET_ADDON_WEB_OUTPUT).unlink(missing_ok=True)
        for addon in package_dir.glob(f"{NET_ADDON_PACKAGE_PREFIX}*.zip"):
            addon.unlink(missing_ok=True)
    stage_timer.clear_timing_records()
    if clean:
        clean_package_results(package_dir)
        if with_device_lab or only in ("all", "device-lab"):
            remove_path(device_lab_dir)
        if check_eden:
            remove_path(eden_dir)
        if with_previews:
            remove_path(ROOT / "build" / "ui-previews")
    else:
        package_dir.mkdir(parents=True, exist_ok=True)
        if "playwise" in target_pkgs:
            remove_path(package_dir / STANDARD_PACKAGE)
        if "complete" in target_pkgs:
            remove_path(package_dir / COMPLETE_PACKAGE)
        if "device_lab" in target_pkgs:
            remove_path(package_dir / DEVICE_LAB_PACKAGE)
        if check_eden:
            remove_path(eden_dir / EDEN_NRO)

    build_image, build_image_digest = resolve_build_identity(
        host,
        build_image=build_image,
        build_image_digest=build_image_digest,
        docker_container=docker_container,
    )
    if not build_image:
        print("WARN: Docker image tag is unavailable; manifest container_image will be unknown.")
    if not build_image_digest:
        print("WARN: Docker image ID is unavailable; manifest container_image_digest will be unknown.")

    run_container(
        host,
        port,
        user,
        container_path,
        identity,
        only=only,
        with_eden=check_eden,
        with_device_lab=with_device_lab or ("device_lab" in target_pkgs),
        with_net_companion=with_net_companion,
        with_usage_probe=with_usage_probe,
        with_pctl_capture=with_pctl_capture,
        with_complete=with_complete or ("complete" in target_pkgs),
        with_previews=with_previews,
        preview_scope=preview_scope,
        clean=clean,
        run_tests=run_tests,
        jobs=jobs,
        build_image=build_image,
        build_image_digest=build_image_digest,
        manual_verification=manual_verification,
    )

    if with_previews or only == "previews":
        preview_dir = ROOT / "build" / "ui-previews"
        synchronize(preview_dir, ROOT / "docs" / "images" / "usage", check=True)
        if preview_scope != "docs-zh":
            synchronize(preview_dir / "en", ROOT / "docs" / "images" / "usage-en", check=True)

        if only == "previews":
            t0 = time.perf_counter()
            if not preview_dir.is_dir():
                raise PackageError(f"missing preview directory: {preview_dir}")
            selection = selected_files(preview_scope)
            png_files = (sorted(preview_dir.rglob("*.png")) if selection is None else
                         [(preview_dir / name).with_suffix(".png") for name in selection])
            if not png_files or not all(path.is_file() and path.stat().st_size for path in png_files):
                raise PackageError(f"no preview PNG images found in {preview_dir}")
            stage_timer.write_timing_record("playwise", "verify-previews", time.perf_counter() - t0)
            print(f"PASS: verified {len(png_files)} UI preview PNGs in {preview_dir}")
            print(f"PASS: synchronized {len(PREVIEW_FILES)} documentation preview images -> {ROOT / 'docs' / 'images' / 'usage'}")
            if preview_scope != "docs-zh":
                print(f"PASS: synchronized {len(PREVIEW_FILES)} documentation preview images -> {ROOT / 'docs' / 'images' / 'usage-en'}")
    
    if with_usage_probe:
        import tools.legacy.package_usage_probe as package_usage_probe
        package_usage_probe.verify()
        print(f"PASS: standalone usage probe -> {package_usage_probe.ZIP}")

    if with_pctl_capture:
        import tools.legacy.package_pctl_capture as package_pctl_capture
        package_pctl_capture.verify()
        print(f"PASS: internal PCTL capture staging -> {package_pctl_capture.ZIP}")

    verified_offline_html = None
    standard_package = None
    if "playwise" in target_pkgs or with_net_companion:
        manifest_path = ROOT / "build" / "generated" / "release-manifest.json"
        if not manifest_path.is_file():
            raise PackageError(f"missing generated release manifest: {manifest_path}")
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))

    if only != "previews":
        packages = latest_packages(package_dir, target_pkgs)

        if "playwise" in target_pkgs:
            standard_package = packages["playwise"]
            t0 = time.perf_counter()
            verify_package_zip(standard_package, "playwise", expected_manifest=manifest)
            verify_packaged_artifacts(standard_package, manifest)
            verify_flat_sysmodule(ROOT / "build" / "switch" / "pctc-sysmodule.bin", manifest, release=True)
            stage_timer.write_timing_record("playwise", "verify", time.perf_counter() - t0)

        if "complete" in target_pkgs:
            t0 = time.perf_counter()
            verified_offline_html = verify_complete_package(packages["complete"], packages["playwise"])
            stage_timer.write_timing_record("playwise-complete", "verify", time.perf_counter() - t0)

        if "device_lab" in target_pkgs:
            t0 = time.perf_counter()
            device_lab_package = packages["device_lab"]
            verify_device_lab_zip(device_lab_package)
            with zipfile.ZipFile(device_lab_package) as package:
                lab_manifest = json.loads(package.read("switch/playwise-device-lab/build.json").decode("utf-8"))
            verify_flat_sysmodule(device_lab_dir / "switch" / "pwtl-sysmodule.bin", lab_manifest, release=False)
            stage_timer.write_timing_record("device-lab", "verify", time.perf_counter() - t0)

        if check_eden:
            t0 = time.perf_counter()
            eden_manifest_path = eden_dir / "generated" / "release-manifest.json"
            if not eden_manifest_path.is_file():
                raise PackageError(f"missing generated Eden manifest: {eden_manifest_path}")
            eden_manifest = json.loads(eden_manifest_path.read_text(encoding="utf-8"))
            verify_eden_nro(eden_dir / EDEN_NRO, eden_manifest)
            stage_timer.write_timing_record("eden-test", "verify", time.perf_counter() - t0)

    if "playwise" in target_pkgs or with_net_companion:
        t0 = time.perf_counter()
        verify_net_companion(manifest, standard_package=standard_package)
        stage_timer.write_timing_record("playwise", "verify-net-companion", time.perf_counter() - t0)

    if verified_offline_html is not None:
        write_offline_release_asset(offline_release_asset, verified_offline_html)
        print(f"PASS: standalone offline HTML release asset -> {offline_release_asset}")

    records = stage_timer.read_timing_records()
    overall_wall_time = time.perf_counter() - overall_t0

    if jobs is None:
        parallel_mode = "自动多核 (-j)"
    elif jobs == 1:
        parallel_mode = "串行 (-j1)"
    else:
        parallel_mode = f"手动指定 (-j{jobs})"

    target_desc = "标准包 UI 界面预览图 (previews)" if only == "previews" else only
    metadata = {
        "目标": target_desc,
        "清理模式": "增量复用 (Incremental)" if not clean else "完整清理 (Clean)",
        "单元测试": "跳过" if only == "previews" or not run_tests else "已执行",
        "并行机制": parallel_mode,
    }
    print("\n" + stage_timer.format_timing_report(records, metadata, wall_clock_duration=overall_wall_time) + "\n")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Clean, test, build, and verify the PlayWise Switch package in the local devkitPro container.")
    parser.add_argument("--host", default=DEFAULT_SSH_HOST, help=f"Container SSH host. Default: {DEFAULT_SSH_HOST}")
    parser.add_argument("--port", type=int, default=DEFAULT_SSH_PORT, help=f"Container SSH port. Default: {DEFAULT_SSH_PORT}")
    parser.add_argument("--user", default=DEFAULT_SSH_USER, help=f"Container SSH user. Default: {DEFAULT_SSH_USER}")
    parser.add_argument(
        "--container-path",
        default=DEFAULT_CONTAINER_PATH,
        help=f"Mounted repository path in the container. Default: {DEFAULT_CONTAINER_PATH}",
    )
    parser.add_argument("--identity", type=Path, help="Optional SSH private key path.")
    parser.add_argument(
        "--build-image",
        help="Build image tag recorded in manifests. Defaults to PLAYWISE_BUILD_IMAGE or local Docker inspection.",
    )
    parser.add_argument(
        "--build-image-digest",
        help="Immutable build image ID recorded in manifests. Defaults to PLAYWISE_BUILD_IMAGE_DIGEST or local Docker inspection.",
    )
    parser.add_argument(
        "--docker-container",
        default=DEFAULT_DOCKER_CONTAINER,
        help=f"Local container inspected for build identity. Default: {DEFAULT_DOCKER_CONTAINER}",
    )
    parser.add_argument(
        "--manual-device-verified",
        action="store_true",
        help="Record manual verification of the main features in the release manifest.",
    )
    parser.add_argument("--verified-model", help=f"Switch model used for manual verification. Default: {DEFAULT_VERIFIED_MODEL}")
    parser.add_argument("--verified-hos", help=f"HOS version used for manual verification. Default: {DEFAULT_VERIFIED_HOS}")
    parser.add_argument("--verified-atmosphere", help=f"Atmosphère version used for manual verification. Default: {DEFAULT_VERIFIED_ATMOSPHERE}")
    parser.add_argument(
        "--only",
        choices=["default", "all", "playwise", "complete", "device-lab", "eden", "previews"],
        default="default",
        help="Only build and verify a specific package target. Choices: default, all, playwise, complete, device-lab, eden, previews. (Default: default)",
    )
    parser.add_argument(
        "--release",
        action="store_true",
        help="Build full release suite (standard, complete, device-lab, eden, previews) with complete packaging.",
    )
    parser.add_argument("--with-pctl-capture", action="store_true", help="Build an inert same-process PCTL diagnostic staging zip; never activate automatically.")
    parser.add_argument("--with-usage-probe", action="store_true", help="Build and verify the independent internal usage probe in the same SSH session.")
    parser.add_argument("--with-net-companion", action="store_true", help="Compatibility flag: the LAN companion module and web bundle are now included in the standard package by default.")
    device_lab_group = parser.add_mutually_exclusive_group()
    device_lab_group.add_argument(
        "--with-device-lab",
        "--device-lab",
        dest="with_device_lab",
        action="store_true",
        default=False,
        help="Build and verify the Device Lab package. (Default: disabled)",
    )
    device_lab_group.add_argument(
        "--no-device-lab",
        "--without-device-lab",
        dest="with_device_lab",
        action="store_false",
        help="Disable building and verifying the Device Lab package.",
    )
    complete_group = parser.add_mutually_exclusive_group()
    complete_group.add_argument(
        "--with-complete",
        "--complete",
        dest="with_complete",
        action="store_true",
        default=False,
        help="Build and verify the complete delivery package including offline HTML. (Default: disabled)",
    )
    complete_group.add_argument(
        "--no-complete",
        "--without-complete",
        dest="with_complete",
        action="store_false",
        help="Disable building and verifying the complete delivery package.",
    )
    preview_group = parser.add_mutually_exclusive_group()
    preview_group.add_argument(
        "--with-previews",
        dest="with_previews",
        action="store_true",
        default=False,
        help="Render, convert, and verify Chinese documentation UI images. (Default: disabled)",
    )
    preview_group.add_argument(
        "--no-previews",
        "--without-previews",
        dest="with_previews",
        action="store_false",
        help="Disable rendering and verifying UI preview images.",
    )
    parser.add_argument(
        "--preview-scope",
        choices=SCOPES,
        default=None,
        help="Preview set: docs-zh (default), docs (Chinese/English; default for --release), all (full matrix on demand).",
    )
    parser.add_argument(
        "--previews",
        action="store_true",
        help="Generate standard package UI preview images without building packages (shorthand for --only previews).",
    )
    eden_group = parser.add_mutually_exclusive_group()
    eden_group.add_argument(
        "--with-eden",
        dest="with_eden",
        action="store_true",
        default=True,
        help="Build and verify the emulator-only Eden NRO in build/eden-test/. (Default: enabled)",
    )
    eden_group.add_argument(
        "--no-eden",
        "--without-eden",
        dest="with_eden",
        action="store_false",
        help="Disable building and verifying the emulator-only Eden NRO.",
    )
    clean_group = parser.add_mutually_exclusive_group()
    clean_group.add_argument(
        "--clean",
        dest="clean",
        action="store_true",
        default=False,
        help="Perform an authoritative full clean before building.",
    )
    clean_group.add_argument(
        "--incremental",
        "--no-clean",
        dest="clean",
        action="store_false",
        help="Incremental build: reuse valid object files and skip make clean. (Default: enabled)",
    )
    parser.add_argument(
        "--skip-tests",
        action="store_true",
        help="Skip running container tests (make test) to accelerate packaging during development.",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=None,
        help="Parallel compilation and preview worker budget. Default: 8; use 1 for serial execution.",
    )
    args = parser.parse_args()
    if args.preview_scope is None:
        args.preview_scope = "docs" if (args.release or args.only == "all") else "docs-zh"
    if args.jobs is not None and args.jobs < 1:
        parser.error("--jobs must be positive")
    values = (args.verified_model, args.verified_hos, args.verified_atmosphere)
    if args.manual_device_verified:
        if any(value is not None and not value.strip() for value in values):
            parser.error("--verified-model, --verified-hos and --verified-atmosphere must be nonempty")
        if args.previews or (args.only not in ("all", "playwise", "complete", "default") and not args.release):
            parser.error("--manual-device-verified requires a release package target")
        args.verified_model = args.verified_model or DEFAULT_VERIFIED_MODEL
        args.verified_hos = args.verified_hos or DEFAULT_VERIFIED_HOS
        args.verified_atmosphere = args.verified_atmosphere or DEFAULT_VERIFIED_ATMOSPHERE
    elif any(value is not None for value in values):
        parser.error("--verified-model, --verified-hos and --verified-atmosphere require --manual-device-verified")
    return args


def main() -> int:
    args = parse_args()
    if args.release:
        only = "all"
    elif args.previews:
        only = "previews"
    else:
        only = args.only

    with_previews = args.with_previews or args.previews or args.release or (only == "all")
    with_device_lab = args.with_device_lab or args.release or (only == "all")
    with_complete = args.with_complete or args.release or (only == "all")
    jobs = args.jobs if args.jobs is not None else 8
    try:
        build_and_verify(
            args.host,
            args.port,
            args.user,
            args.container_path,
            args.identity,
            only=only,
            with_eden=args.with_eden,
            with_device_lab=with_device_lab,
            with_net_companion=args.with_net_companion,
            with_usage_probe=args.with_usage_probe,
            with_pctl_capture=args.with_pctl_capture,
            with_complete=with_complete,
            with_previews=with_previews,
            preview_scope=args.preview_scope,
            clean=args.clean,
            run_tests=not args.skip_tests,
            jobs=jobs,
            build_image=args.build_image,
            build_image_digest=args.build_image_digest,
            docker_container=args.docker_container,
            manual_verification=(args.verified_model, args.verified_hos, args.verified_atmosphere)
            if args.manual_device_verified else None,
        )
    except (OSError, ValueError, PackageError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
        print(f"FAIL: container packages: {exc}")
        return 1
    if only == "previews":
        print(f"PASS: container previews -> {ROOT / 'build' / 'ui-previews'}")
    else:
        print(f"PASS: container packages -> {ROOT / 'build' / 'packages'}")
        if args.with_eden and only in ("default", "all", "eden"):
            print(f"PASS: Eden test app -> {ROOT / 'build' / 'eden-test' / EDEN_NRO}")
    if args.with_net_companion:
        print("INFO: --with-net-companion is now integrated into the standard package by default; no separate addon zip is produced.")
        if only in ("default", "all", "playwise", "complete"):
            print(f"PASS: LAN sysmodule -> {ROOT / 'build' / 'switch' / NET_COMPANION_NSP}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
