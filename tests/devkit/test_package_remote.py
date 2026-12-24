#!/usr/bin/env python3
from __future__ import annotations

import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
from unittest import mock
import zipfile
import zlib


ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
sys.path.insert(0, str(ROOT))

import tools.package_remote as package_remote  # noqa: E402
import tools.build.sync_doc_previews as sync_doc_previews  # noqa: E402
from tools.build.build_lan_web import MAX_GZIP_BYTES, build_bundle  # noqa: E402
from tools.build.convert_ui_previews import chunk  # noqa: E402


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def valid_nro(*, with_icon: bool, embedded_manifest: bytes = b"", title: bytes | None = None,
              display_version: str | None = None) -> bytes:
    nro_size = 0x80
    icon = b"JFIF" if with_icon else b""
    icon_offset = package_remote.NRO_ASSET_HEADER_SIZE
    nacp_offset = icon_offset + len(icon)
    data = bytearray(nro_size + nacp_offset + package_remote.NACP_SIZE)
    struct.pack_into("<I", data, package_remote.NRO_HEADER_OFFSET, package_remote.NRO_MAGIC)
    struct.pack_into("<I", data, package_remote.NRO_HEADER_SIZE_OFFSET, nro_size)
    struct.pack_into("<II", data, nro_size, package_remote.NRO_ASSET_MAGIC, 0)
    struct.pack_into("<QQ", data, nro_size + 0x08, icon_offset, len(icon))
    struct.pack_into("<QQ", data, nro_size + 0x18, nacp_offset, package_remote.NACP_SIZE)
    data[nro_size + icon_offset : nro_size + icon_offset + len(icon)] = icon
    nacp_start = nro_size + nacp_offset
    app_title = package_remote.APP_TITLE if title is None else title
    data[nacp_start : nacp_start + len(app_title)] = app_title
    version_start = nacp_start + package_remote.NACP_DISPLAY_VERSION_OFFSET
    version_bytes = (package_remote.PLAYWISE_VERSION if display_version is None else display_version).encode("ascii") + b"\0"
    data[version_start : version_start + len(version_bytes)] = version_bytes
    return bytes(data) + embedded_manifest + b"".join(package_remote.NRO_INFORMATION_MARKERS)


def overlay_without_assets() -> bytes:
    data = bytearray(0x80)
    struct.pack_into("<I", data, package_remote.NRO_HEADER_OFFSET, package_remote.NRO_MAGIC)
    struct.pack_into("<I", data, package_remote.NRO_HEADER_SIZE_OFFSET, len(data))
    return bytes(data)


def write_package(
    path: Path,
    boot2: bool,
    overlay_data: bytes | None = None,
    *,
    component_marker: bytes = b"",
    missing_nro_marker: bytes | None = None,
) -> dict:
    version = package_remote.PLAYWISE_VERSION
    manifest = (f'{{"schema_version":1,"playwise_version":"{version}","commit":"' + "a" * 40 +
        f'","release_id":"playwise-{version}+aaaaaaaaaaaa","profile":"release","protocol_version":1,'
        '"recovery_version":1,"pctl_layout_version":1,"build":{},"verified_environment":{}}')
    embedded = manifest.encode()
    _, lan_gzip = build_bundle()
    components = {
        "switch/playwise/pctc.nro": valid_nro(with_icon=True, embedded_manifest=embedded + component_marker),
        "switch/.overlays/playwise.ovl": valid_nro(with_icon=False, embedded_manifest=embedded) if overlay_data is None else overlay_data,
        "atmosphere/contents/4200000000BD2300/exefs.nsp": embedded,
        "atmosphere/contents/4200000000BD2301/exefs.nsp": b"net-sysmodule-nsp",
        "switch/playwise/web/index.html.gz": lan_gzip,
    }
    if missing_nro_marker is not None:
        name = "switch/playwise/pctc.nro"
        components[name] = components[name].replace(missing_nro_marker, b"")
    artifacts = {
        "schema_version": 1,
        "release_id": f"playwise-{version}+aaaaaaaaaaaa",
        "artifacts": {
            name: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
            for name, data in components.items()
        },
    }
    with zipfile.ZipFile(path, "w") as package:
        package.writestr("switch/playwise/defaults/config.json", '{"version":1,"device_id":"kid-switch"}')
        package.writestr("switch/playwise/defaults/auth.json", '{"version":1,"pin_hash":"","pin_salt":"","hash":"hmac-sha256","updated_at":0,"failed_attempts":0,"cooldown_until":0}')
        package.writestr("switch/playwise/defaults/rules.json", '{"version":1,"week":[]}')
        package.writestr("switch/playwise/defaults/state.json", '{"version":1}')
        package.writestr("switch/playwise/defaults/compatibility.json", '{"version":1}')
        package.writestr("switch/playwise/defaults/setup.json", '{"version":1,"phase":"unconfigured"}')
        package.writestr("switch/playwise/build.json", manifest)
        package.writestr("switch/playwise/package-artifacts.json", json.dumps(artifacts))
        package.writestr("switch/playwise/pctc.nro", components["switch/playwise/pctc.nro"])
        package.writestr("atmosphere/contents/4200000000BD2301/exefs.nsp", components["atmosphere/contents/4200000000BD2301/exefs.nsp"])
        package.writestr("switch/playwise/web/index.html.gz", components["switch/playwise/web/index.html.gz"])
        if boot2:
            package.writestr("switch/.overlays/playwise.ovl", components["switch/.overlays/playwise.ovl"])
            package.writestr("atmosphere/contents/4200000000BD2300/exefs.nsp", components["atmosphere/contents/4200000000BD2300/exefs.nsp"])
            package.writestr("atmosphere/contents/4200000000BD2300/flags/boot2.flag", b"")
    return json.loads(manifest)


def test_container_command() -> None:
    command = package_remote.container_command()
    makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
    require("/ws/playwise" in command, "container command must use the mounted repository")
    require("make -j test && make -j package-playwise eden-test-nro" in command,
            "container command must run fast tests before building default targets")
    require("python3 tools/build/sync_doc_previews.py" not in command,
            "default container command must omit preview synchronization")
    require("packages: package-complete device-lab-package" in makefile,
            "packages target must verify the isolated Device Lab target")
    require("make clean" not in command, "the default build must reuse valid intermediates")
    require("--emit-bundle" not in command, "container command must not stream a copied bundle")
    require("git " not in command, "mounted local source must not require a git update")
    require("eden-test-nro" in command, "the default build must include the emulator NRO target")
    require("CLEAN_EDEN=1" not in command, "the default build must keep valid Eden intermediates")

    release = package_remote.container_command(only="all")
    require("packages" in release and "eden-test-nro" in release,
            "release build must target all packages and Eden")
    require("python3 tools/build/sync_doc_previews.py" in release,
            "release build must synchronize previews before packaging")

    clean = package_remote.container_command(clean=True)
    require("make clean" in clean, "explicit clean build must remove stale intermediates first")
    require("CLEAN_EDEN=1" in clean, "explicit clean build must remove Eden intermediates")

    without_eden = package_remote.container_command(with_eden=False)
    require("eden-test-nro" not in without_eden, "with_eden=False must omit Eden target")
    require("CLEAN_EDEN=1" not in without_eden, "with_eden=False must omit CLEAN_EDEN")

    incremental = package_remote.container_command(clean=False)
    require("make clean" not in incremental, "incremental build must omit make clean")
    require("make -j test && make -j package-playwise eden-test-nro" in incremental,
            "incremental build must run tests before compiling default packages")

    skip_tests = package_remote.container_command(run_tests=False)
    require("test" not in skip_tests.split("make -j ")[1].split(), "skip_tests must omit test target")
    require("ui-previews" not in skip_tests, "skipping tests must not run ui-previews by default")

    only_lab = package_remote.container_command(only="device-lab")
    require("device-lab-package" in only_lab, "only=device-lab must target device-lab-package")
    require("eden-test-nro" not in only_lab, "only=device-lab must omit Eden")

    only_previews = package_remote.container_command(only="previews")
    require("PREVIEW_SCOPE=docs-zh PREVIEW_JOBS=8" in only_previews,
            "default previews select only Chinese documentation with bounded parallelism")
    require("--scope docs-zh" in only_previews, "Chinese-only preview must not synchronize English")
    require("PREVIEW_SCOPE=docs" in release and "--scope docs" in release,
            "release defaults to bilingual documentation previews instead of full uncompressed matrix")
    release_all = package_remote.container_command(only="all", preview_scope="all")
    require("PREVIEW_SCOPE=all" in release_all and "--scope all" in release_all,
            "explicit preview_scope=all still preserves the full visual matrix on demand")
    require("PREVIEW_SCOPE=docs PREVIEW_JOBS=1" in package_remote.container_command(
        only="previews", preview_scope="docs", jobs=1), "scope and serial budget propagate")
    require("ui-previews" in only_previews, "only=previews must target ui-previews")
    require("python3 tools/build/sync_doc_previews.py" in only_previews,
            "only=previews must synchronize selected documentation scenes")
    require("make -j test &&" not in only_previews, "only=previews must skip redundant make test")
    require("packages" not in only_previews, "only=previews must omit package targets")

    jobs_cmd = package_remote.container_command(jobs=4)
    require("make -j4 " in jobs_cmd, "explicit jobs must be reflected in make command")

    identified = package_remote.container_command(
        build_image="devkitpro:v1",
        build_image_digest="sha256:" + "a" * 64,
    )
    require("PLAYWISE_BUILD_IMAGE=devkitpro:v1" in identified,
            "container command must explicitly export the image tag")
    require("PLAYWISE_BUILD_IMAGE_DIGEST=sha256:" + "a" * 64 in identified,
            "container command must explicitly export the immutable image ID")
    manual = package_remote.container_command(
        manual_verification=("Nintendo Switch OLED", "22.5.0", "1.11.2"))
    manual_script = shlex.split(manual)[2]
    require("PLAYWISE_MANUAL_DEVICE_VERIFIED=1" in manual_script, "manual status must reach manifest generation")
    require(manual_script.index("make -j test") < manual_script.index("PLAYWISE_MANUAL_DEVICE_VERIFIED=1"),
            "manual status must apply after the default regression tests")
    require("PLAYWISE_VERIFIED_MODEL='Nintendo Switch OLED'" in manual_script and
            "PLAYWISE_VERIFIED_HOS=22.5.0" in manual_script and
            "PLAYWISE_VERIFIED_ATMOSPHERE=1.11.2" in manual_script,
            "manual device environment must reach manifest generation")
    require("PLAYWISE_MANUAL_DEVICE_VERIFIED" not in command, "default packaging must remain pending")


def test_net_companion_command() -> None:
    for only in ("default", "all"):
        require("net-companion-package" not in package_remote.container_command(only=only),
                "default and full release commands must not build a separate addon zip")

    ssh = package_remote.ssh_command(with_net_companion=True)
    script = shlex.split(ssh[-1])[2]
    require(ssh[0] == "ssh" and script.endswith(
        "make -j test && make -j package-playwise eden-test-nro"),
        "default standard build already includes the LAN companion module")
    require(shlex.split(package_remote.container_command(only="eden", with_net_companion=True))[2].endswith(
        "make -j eden-test-nro net-companion-nsp"),
        "explicit net companion request builds net-companion-nsp alongside non-standard targets")
    require(shlex.split(package_remote.container_command(only="previews", with_net_companion=True))[2].endswith(
        "make -j net-companion-nsp"),
        "preview-only builds still honor an explicit net-companion-nsp request")


def test_net_companion_cleanup() -> None:
    with tempfile.TemporaryDirectory(prefix="ptc-net-clean-") as temporary:
        root = Path(temporary)
        build = root / "build"
        package_dir = build / "packages"
        paths = (
            build / "switch/net-exefs.nsp", build / "switch/playwise-net.bin", build / "switch/playwise-net.elf",
            build / "lan-web/index.html.gz", package_dir / "playwise-net-addon-old.zip",
            package_dir / f"playwise-net-addon-{package_remote.PLAYWISE_VERSION}.zip",
        )
        standard = package_dir / package_remote.STANDARD_PACKAGE
        for only, enabled, should_clean in (("previews", False, False), ("previews", True, True), ("default", False, True)):
            for path in (*paths, standard):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"old artifact")
            with (mock.patch.object(package_remote, "ROOT", root),
                  mock.patch.object(package_remote, "resolve_build_identity", return_value=("test", "sha256:test")),
                  mock.patch.object(package_remote.stage_timer, "clear_timing_records"),
                  mock.patch.object(package_remote, "run_container", side_effect=package_remote.PackageError("stop before build"))):
                try:
                    package_remote.build_and_verify(only=only, with_net_companion=enabled)
                except package_remote.PackageError as exc:
                    require(str(exc) == "stop before build", f"unexpected build failure: {exc}")
                else:
                    raise AssertionError("mocked container build must stop before verification")
                require(all(path.is_file() != should_clean for path in paths), "standard and explicit LAN builds clean stale LAN outputs")
                if only == "previews":
                    require(standard.read_bytes() == b"old artifact", "LAN cleanup must preserve unrelated ZIPs")


def test_clean_build_profiles() -> None:
    # Execute the real clean recipes in an isolated tree; no compiler is needed.
    # Windows host regression delegates GNU Make execution to the devkitPro gate.
    if os.name == "nt":
        print("Clean profile integration: deferred to the required devkitPro regression")
        return
    make = shutil.which("make")
    require(make is not None, "clean profile regression requires GNU Make")
    with tempfile.TemporaryDirectory(prefix="ptc-clean-profiles-") as tmp_dir:
        root = Path(tmp_dir)
        for name in ("Makefile", "common/version.mk", "sysmodule/Makefile",
                     "tools/build/stage_timer.py"):
            target = root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, target)
        # Unrelated components are stubbed; sysmodule uses its actual clean recipe.
        for name in ("companion/nro", "companion/overlay", "device_lab/nro", "device_lab/overlay"):
            target = root / name / "Makefile"
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("clean:\n\t@true\n", encoding="utf-8")
        devkit = root / "devkitpro"
        (devkit / "libnx").mkdir(parents=True)
        (devkit / "libnx/switch_rules").write_text("", encoding="utf-8")
        preserved = ("sysmodule/source/main.c", "sysmodule/sysmodule.json",
                     "sysmodule/sysmodule.device-lab.json", "device-reports/keep.txt")
        for name in preserved:
            target = root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(b"preserve")
        generated = ["sysmodule/build/main.o", "sysmodule/build-device-lab/main.o",
                     "sysmodule/build-device-lab/main.d", "sysmodule/build-device-lab/exefs/main",
                     "build/device-lab/generated/release_manifest.h", "build/switch/exefs.nsp",
                     "companion/nro/build-eden/main.o", "companion/nro/pctc-eden.nro"]
        generated += [f"sysmodule/{target}.{suffix}"
                      for target in ("pctc-sysmodule", "pwtl-sysmodule")
                      for suffix in ("nsp", "nso", "npdm", "elf")]
        eden = root / "build/eden-test/pctc-eden.nro"
        env = {key: value for key, value in os.environ.items()
               if key not in {"MAKEFLAGS", "MAKEOVERRIDES", "MFLAGS", "MAKELEVEL", "TOPDIR", "BUILD", "TARGET"}}
        for clean_eden in (False, True):
            for name in generated:
                target = root / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b"main.o: /ws/old-checkout/sysmodule/source/main.c\n")
            eden.parent.mkdir(parents=True, exist_ok=True)
            eden.write_bytes(b"eden")
            command = [make, "--no-print-directory", "clean", f"DEVKITPRO={devkit}",
                       f"CLEAN_EDEN={int(clean_eden)}"]
            # Repeated cleanup must also succeed when its outputs no longer exist.
            for _ in range(2):
                result = subprocess.run(command, cwd=root, env=env, text=True, capture_output=True)
                require(result.returncode == 0, f"clean failed: {result.stdout}\n{result.stderr}")
                remaining = [name for name in generated if (root / name).exists()]
                require(not remaining, f"clean left stale profile outputs: {remaining}")
                require(all((root / name).read_bytes() == b"preserve" for name in preserved),
                        "clean must preserve source, configuration and device evidence")
                require(eden.exists() == (not clean_eden), "clean must honor CLEAN_EDEN")


def test_build_identity_detection() -> None:
    inspected = subprocess.CompletedProcess(
        args=[],
        returncode=0,
        stdout="devkitpro:v1\nsha256:" + "b" * 64 + "\n",
        stderr="",
    )
    with mock.patch.object(package_remote.subprocess, "run", return_value=inspected):
        image, digest = package_remote.detect_local_docker_identity("devkitpro-ssh-v1")
    require(image == "devkitpro:v1", "Docker inspection must return the configured image tag")
    require(digest == "sha256:" + "b" * 64, "Docker inspection must return the immutable image ID")

    with mock.patch.dict(package_remote.os.environ, {
        "PLAYWISE_BUILD_IMAGE": "explicit:v2",
        "PLAYWISE_BUILD_IMAGE_DIGEST": "sha256:" + "c" * 64,
    }, clear=True), mock.patch.object(
        package_remote, "detect_local_docker_identity", side_effect=AssertionError("must not inspect Docker")
    ):
        image, digest = package_remote.resolve_build_identity("127.0.0.1")
    require(image == "explicit:v2" and digest == "sha256:" + "c" * 64,
            "explicit environment identity must take precedence over Docker inspection")


def test_git_newline_transport() -> None:
    with mock.patch.object(package_remote.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, "true\n")):
        require(package_remote.host_git_autocrlf() == "true", "host checkout policy must be discovered")
    with mock.patch.object(package_remote.subprocess, "run", return_value=subprocess.CompletedProcess([], 1, "")):
        require(package_remote.host_git_autocrlf() == "false", "unset host policy uses Git's default")
    with mock.patch.object(package_remote.subprocess, "run", side_effect=OSError("Git missing")):
        require(package_remote.host_git_autocrlf() is None, "missing Git cannot force source clean")
    command = package_remote.ssh_command(git_autocrlf="true")[-1]
    require("PLAYWISE_GIT_AUTOCRLF=true" in command and "git config" not in command,
            "single SSH build transports policy without mutating repo configuration")


def test_ssh_command() -> None:
    command = package_remote.ssh_command()
    require(command[0] == "ssh", "build transport must use OpenSSH")
    require("1888" in command, "default container SSH port must be 1888")
    require("root@127.0.0.1" in command, "default container SSH target must be local root")
    known_hosts = Path("test directory/known_hosts")
    for host in ("127.0.0.1", "localhost", "::1"):
        options = package_remote.ssh_command(host, known_hosts=known_hosts)
        require('UserKnownHostsFile "test directory/known_hosts"' in options and
                "StrictHostKeyChecking=accept-new" in options, "loopback builds must quote the isolated host file")
    remote = package_remote.ssh_command("builder.example.invalid", known_hosts=known_hosts)
    require(not any(arg.startswith(("UserKnownHostsFile", "StrictHostKeyChecking=")) for arg in remote),
            "remote builders must retain the user's SSH host policy")
    require(command[-1] == package_remote.container_command(), "SSH must execute the container build command")
    without_eden_command = package_remote.ssh_command(with_eden=False)
    require(without_eden_command[-1] == package_remote.container_command(with_eden=False),
            "without eden must reach container through same SSH transport")
    lab_command = package_remote.ssh_command(only="device-lab")
    require(lab_command[-1] == package_remote.container_command(only="device-lab"),
            "only=device-lab must propagate to container command")


def test_loopback_host_file_lifetime() -> None:
    paths = []

    def run(command: list[str], **kwargs: object) -> subprocess.CompletedProcess:
        option = next(arg for arg in command if arg.startswith("UserKnownHostsFile "))
        file = Path(shlex.split(option)[1])
        require(file.is_absolute() and file.parent != ROOT and not file.exists(), "fresh isolated SSH host file")
        file.write_text("fixture", encoding="utf-8")
        paths.append(file)
        return subprocess.CompletedProcess(command, 0 if len(paths) == 1 else 255)

    with mock.patch.object(package_remote, "host_git_autocrlf", return_value=None), \
            mock.patch.object(subprocess, "run", side_effect=run):
        package_remote.run_container()
        try:
            package_remote.run_container()
        except package_remote.PackageError:
            pass
        else:
            raise AssertionError("SSH failures must block the build")
    require(len(set(paths)) == 2 and all(not path.parent.exists() for path in paths),
            "each SSH build must clean its own known hosts directory on success and failure")


def test_container_ssh_key_persistence() -> None:
    dockerfile = (ROOT / "docker" / "Dockerfile").read_text(encoding="utf-8")
    compose = (ROOT / "docker" / "docker-compose.yml").read_text(encoding="utf-8")
    require("install -d -m 0700 /root/.ssh" in dockerfile,
            "container image must initialize the SSH directory with a safe mode")
    require("chmod 0600 /root/.ssh/authorized_keys" in dockerfile,
            "container image must initialize authorized_keys with a safe mode")
    require("playwise-ssh-keys:/root/.ssh" in compose,
            "Compose must persist root SSH authorization outside the container layer")
    require("name: playwise-devkitpro-ssh-keys" in compose,
            "SSH authorization volume must remain stable across Compose recreation")


def test_zip_verification() -> None:
    catalog = (ROOT / "companion/ui_text/zh_hans/common.inc").read_text(encoding="utf-8")
    title = re.search(r'PTC_UI_TEXT_VALUE\(PTC_UI_T_SOFTWARE_INFO, "([^"]+)"\)', catalog)
    require(title is not None and title.group(1).encode("utf-8") in package_remote.NRO_INFORMATION_MARKERS,
            "the artifact marker must match the production software information title")
    with tempfile.TemporaryDirectory(prefix="ptc-package-test-") as tmp_dir:
        root = Path(tmp_dir)
        for prefix, boot2 in package_remote.PACKAGE_EXPECTATIONS.items():
            path = root / f"{prefix}-20260730-120000.zip"
            manifest = write_package(path, boot2)
            package_remote.verify_package_zip(path, prefix, expected_manifest=manifest)

        for name, data in ((package_remote.NET_COMPANION_BOOT2, b""),
                           ("switch/playwise/remote.json", b'{"lan_enabled":true}')):
            contaminated = root / "playwise-contaminated.zip"
            base = write_package(contaminated, boot2=True)
            with zipfile.ZipFile(contaminated, "a") as package:
                package.writestr(name, data)
            try:
                package_remote.verify_package_zip(contaminated, "playwise", expected_manifest=base)
            except package_remote.PackageError as exc:
                require(name in str(exc), f"standard package must identify the forbidden LAN file: {exc}")
            else:
                raise AssertionError(f"standard package accepted {name}")

        missing_info = root / "playwise-20260730-120099.zip"
        missing_manifest = write_package(missing_info, True,
            missing_nro_marker=title.group(1).encode("utf-8"))
        try:
            package_remote.verify_package_zip(missing_info, "playwise", expected_manifest=missing_manifest)
        except package_remote.PackageError as exc:
            require("missing software information marker" in str(exc),
                    "a correctly hashed package without the information page must be rejected")
        else:
            raise AssertionError("missing software information marker must not pass the package gate")

        invalid_path = root / "playwise-20260730-120001.zip"
        invalid_manifest = write_package(invalid_path, True, overlay_without_assets())
        try:
            package_remote.verify_package_zip(invalid_path, "playwise", expected_manifest=invalid_manifest)
        except package_remote.PackageError as exc:
            require("missing NRO asset header" in str(exc), "missing NACP overlay must explain the failure")
        else:
            raise AssertionError("overlay without NACP metadata must be rejected")

        contaminated_path = root / "playwise-20260730-120002.zip"
        contaminated_manifest = write_package(contaminated_path, True, component_marker=b"probe_suspend")
        try:
            package_remote.verify_package_zip(contaminated_path, "playwise", expected_manifest=contaminated_manifest)
        except package_remote.PackageError as exc:
            require("forbidden Release marker probe_suspend" in str(exc), "binary contamination must identify the marker")
        else:
            raise AssertionError("a Release binary containing a Device Lab handler marker must be rejected")

        eden_path = root / "playwise-20260730-120004.zip"
        eden_manifest = write_package(eden_path, True, component_marker=b"playwise-eden")
        try:
            package_remote.verify_package_zip(eden_path, "playwise", expected_manifest=eden_manifest)
        except package_remote.PackageError as exc:
            require("forbidden Eden marker playwise-eden" in str(exc),
                    "Eden marker rejection must explain the isolation boundary")
        else:
            raise AssertionError("a Release binary containing Eden markers must be rejected")

        mutable_path = root / "playwise-20260730-120003.zip"
        mutable_manifest = write_package(mutable_path, True)
        with zipfile.ZipFile(mutable_path, "a") as package:
            package.writestr("switch/playwise/auth.json", "{}")
        try:
            package_remote.verify_package_zip(mutable_path, "playwise", expected_manifest=mutable_manifest)
        except package_remote.PackageError as exc:
            require("must not overwrite runtime data" in str(exc), "runtime seed rejection must explain data preservation")
        else:
            raise AssertionError("a package containing a live mutable seed must be rejected")

        missing_artifacts = root / "playwise-20260730-120005.zip"
        with zipfile.ZipFile(mutable_path) as source, zipfile.ZipFile(missing_artifacts, "w") as destination:
            for name in source.namelist():
                if name != package_remote.APP_ARTIFACTS and name != "switch/playwise/auth.json":
                    destination.writestr(name, source.read(name))
        try:
            package_remote.verify_package_zip(missing_artifacts, "playwise", expected_manifest=mutable_manifest)
        except package_remote.PackageError as exc:
            require("missing switch/playwise/package-artifacts.json" in str(exc),
                    "missing artifact manifest must be rejected explicitly")
        else:
            raise AssertionError("a standard package without artifact identity must be rejected")

        bad_digest = root / "playwise-20260730-120006.zip"
        with zipfile.ZipFile(mutable_path) as source, zipfile.ZipFile(bad_digest, "w") as destination:
            artifact_data = json.loads(source.read(package_remote.APP_ARTIFACTS))
            artifact_data["artifacts"]["switch/playwise/pctc.nro"]["sha256"] = "0" * 64
            for name in source.namelist():
                if name == "switch/playwise/auth.json":
                    continue
                destination.writestr(name,
                    json.dumps(artifact_data) if name == package_remote.APP_ARTIFACTS else source.read(name))
        try:
            package_remote.verify_package_zip(bad_digest, "playwise", expected_manifest=mutable_manifest)
        except package_remote.PackageError as exc:
            require("artifact digest mismatch for switch/playwise/pctc.nro" in str(exc),
                    "torn component copy must identify the mismatched artifact")
        else:
            raise AssertionError("a standard package with a torn component digest must be rejected")


def test_eden_nro_verification() -> None:
    version = package_remote.PLAYWISE_VERSION
    manifest = {
        "schema_version": 1,
        "playwise_version": version,
        "commit": "a" * 40,
        "release_id": f"playwise-{version}+aaaaaaaaaaaa",
        "profile": "eden-test",
        "protocol_version": 1,
        "recovery_version": 1,
        "pctl_layout_version": 1,
        "build": {},
        "verified_environment": {},
    }
    embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
    markers = b"EDEN TEST" + b"playwise-eden" + b"playwise-eden-test-secret-00000001"
    with tempfile.TemporaryDirectory(prefix="ptc-eden-nro-") as tmp_dir:
        root = Path(tmp_dir)
        good = root / package_remote.EDEN_NRO
        good.write_bytes(valid_nro(
            with_icon=True,
            embedded_manifest=embedded + markers,
            title=package_remote.EDEN_APP_TITLE,
        ))
        package_remote.verify_eden_nro(good, manifest)

        stale = root / "stale-identity.nro"
        stale.write_bytes(good.read_bytes() + b"playwise-3.1.2-beta.1+111111111111.2222222222222222\0")
        try:
            package_remote.verify_eden_nro(stale, manifest)
        except package_remote.PackageError as exc:
            require("stale compiled release identity" in str(exc), "old observation constants must be rejected even with a fresh manifest")
        else:
            raise AssertionError("mixed compiled Eden identities must not pass packaging")

        try:
            package_remote.verify_eden_nro(good, dict(manifest, profile="release"))
        except package_remote.PackageError as exc:
            require("invalid Eden manifest profile" in str(exc), "a Release manifest must not describe the Eden NRO")
        else:
            raise AssertionError("verifying the Eden NRO against a Release manifest must be rejected")

        unbadged = root / "unbadged.nro"
        unbadged.write_bytes(valid_nro(
            with_icon=True,
            embedded_manifest=embedded,
            title=package_remote.EDEN_APP_TITLE,
        ))
        try:
            package_remote.verify_eden_nro(unbadged, manifest)
        except package_remote.PackageError as exc:
            require("missing Eden marker" in str(exc), "an unbadged Eden NRO must name the missing marker")
        else:
            raise AssertionError("an Eden NRO without its on-screen badge must be rejected")

        mistitled = root / "mistitled.nro"
        mistitled.write_bytes(valid_nro(with_icon=True, embedded_manifest=embedded + markers))
        try:
            package_remote.verify_eden_nro(mistitled, manifest)
        except package_remote.PackageError as exc:
            require("NACP title must be" in str(exc), "an Eden NRO wearing the Release title must be rejected")
        else:
            raise AssertionError("an Eden NRO with the Release NACP title must be rejected")


def net_companion_elf(*memory_sizes: int, machine: int = 183) -> bytes:
    header_size, entry_size = 64, 56
    count = len(memory_sizes) + 1
    header = struct.pack(
        "<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 2, machine, 1, 0,
        header_size, 0, 0, header_size, entry_size, count, 0, 0, 0,
    )
    data_offset = header_size + count * entry_size
    loads = b"".join(
        struct.pack("<IIQQQQQQ", 1, 6, data_offset, 0x100000 * index, 0, 1, size, 1)
        for index, size in enumerate(memory_sizes, start=1)
    )
    # A non-load header with a large p_memsz must contribute zero bytes.
    note = struct.pack("<IIQQQQQQ", 4, 0, 0, 0, 0, 0, 2**32, 1)
    return header + loads + note + b"\0"


def check_net_addon(root: Path, manifest: dict, nsp: Path, standard_zip: Path) -> None:
    package_dir = root / "build/packages"
    out = package_dir / "playwise-net-addon"
    addon = package_dir / f"playwise-net-addon-{manifest['playwise_version']}.zip"
    web = root / "build/lan-web/index.html.gz"
    web.parent.mkdir()
    _, gzip_bytes = build_bundle()
    require(MAX_GZIP_BYTES == 512 * 1024, "LAN gzip limit must be 512 KiB")
    require(len(gzip_bytes) <= MAX_GZIP_BYTES, "real LAN page must fit the gzip budget")
    web.write_bytes(gzip_bytes.ljust(MAX_GZIP_BYTES, b"\0"))
    manifest_path = root / "release-manifest.json"
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

    script = TOOLS / "build/package_net_addon.py"
    command = [sys.executable, str(script), "--out", str(out), "--zip", str(addon),
               "--manifest", str(manifest_path), "--net-exefs", str(nsp), "--lan-web", str(web)]
    subprocess.run(command, cwd=root, check=True)
    package_remote.verify_net_companion(manifest, package_dir=package_dir)
    first_zip = addon.read_bytes()
    os.utime(nsp, (946684800, 946684800))
    os.utime(web, (946684800, 946684800))
    subprocess.run(command, cwd=root, check=True)
    require(addon.read_bytes() == first_zip, "repackaging identical bytes must produce an identical Zip")

    nsp_name = "atmosphere/contents/4200000000BD2301/exefs.nsp"
    web_name = "switch/playwise/web/index.html.gz"
    manifest_name = "switch/playwise/net-addon-manifest.json"
    with zipfile.ZipFile(addon) as package:
        require(package.namelist() == sorted((nsp_name, web_name, manifest_name)),
                "LAN addon must contain exactly three sorted file members")
        members = {name: package.read(name) for name in package.namelist()}
    require({path.relative_to(out).as_posix(): path.read_bytes() for path in out.rglob("*") if path.is_file()}
            == members, "staged files must match the Zip")
    metadata = json.loads(members[manifest_name])
    require(metadata == {
        "schema_version": 1, "playwise_version": manifest["playwise_version"], "commit": manifest["commit"],
        "release_id": manifest["release_id"], "program_id": "0x4200000000BD2301", "default_autostart": False,
        "artifacts": {name: {"size": len(members[name]), "sha256": hashlib.sha256(members[name]).hexdigest()}
                      for name in (nsp_name, web_name)},
    }, "addon manifest must describe the verified build and both payloads")
    require(metadata["default_autostart"] is False, "addon manifest must store the JSON boolean false")

    def reject_verification(message: str) -> None:
        try:
            package_remote.verify_net_companion(manifest, package_dir=package_dir)
        except package_remote.PackageError as exc:
            require(message in str(exc), f"LAN addon: expected {message!r}, got {exc}")
        else:
            raise AssertionError(f"LAN addon accepted artifact with {message}")

    def rewrite_zip(entries: dict[str, bytes]) -> None:
        with zipfile.ZipFile(addon, "w") as package:
            for name, data in entries.items():
                package.writestr(name, data)

    rewrite_zip({**members, "switch/playwise/web/": b""})
    package_remote.verify_net_companion(manifest, package_dir=package_dir)
    addon.unlink()
    package_remote.verify_net_companion(manifest, package_dir=package_dir)
    addon.touch()
    reject_verification("missing or empty LAN addon package")
    addon.write_bytes(b"invalid ZIP")
    reject_verification("invalid LAN addon package")
    for extra, message in (
        ("atmosphere/contents/4200000000BD2301/flags/boot2.flag", "boot2.flag"),
        ("switch/playwise/remote.json", "file whitelist mismatch"),
        ("atmosphere/contents/4200000000BD2300/exefs.nsp", "file whitelist mismatch"),
        ("switch/playwise/extra/", "unexpected LAN addon directory"),
    ):
        rewrite_zip({**members, extra: b""})
        reject_verification(message)
    rewrite_zip({name: data for name, data in members.items() if name != web_name})
    reject_verification("file whitelist mismatch")
    for name in (nsp_name, web_name):
        original = members[name]
        rewrite_zip({**members, name: original[:-1] + bytes([original[-1] ^ 1])})
        reject_verification(f"packaged {name} differs")

    for key, value in (("schema_version", True), ("release_id", "stale"), ("commit", "stale"),
                       ("playwise_version", "stale"), ("program_id", "0x4200000000BD2300"),
                       ("default_autostart", True), ("default_autostart", 0)):
        rewrite_zip({**members, manifest_name: json.dumps({**metadata, key: value}).encode("utf-8")})
        reject_verification("identity or artifact digest mismatch")
    for name in (nsp_name, web_name):
        for field, value in (("size", -1), ("sha256", "0" * 64)):
            modified = json.loads(members[manifest_name])
            modified["artifacts"][name][field] = value
            rewrite_zip({**members, manifest_name: json.dumps(modified).encode("utf-8")})
            reject_verification("identity or artifact digest mismatch")

    addon.write_bytes(first_zip)
    for data, message in (
        (b"", "must be 1..524288 bytes"), (gzip_bytes.ljust(MAX_GZIP_BYTES + 1, b"\0"), "must be 1..524288 bytes"),
        (b"not gzip", "invalid LAN web gzip"), (gzip_bytes[:-1], "invalid LAN web gzip"),
        (gzip.compress(b"", mtime=0), "decompresses to an empty page"),
    ):
        web.write_bytes(data)
        reject_verification(message)
        result = subprocess.run(command, cwd=root, capture_output=True, text=True)
        require(result.returncode != 0 and message in result.stderr, f"packer must reject {message}: {result.stderr}")
        require(addon.read_bytes() == first_zip, "invalid inputs must leave the last good Zip intact")
    web.write_bytes(gzip.compress(b"<html>wrong page</html>", mtime=0))
    reject_verification("missing PlayWise LAN marker")
    web.write_bytes(members[web_name])

    nsp.write_bytes(b"")
    result = subprocess.run(command, cwd=root, capture_output=True, text=True)
    require(result.returncode != 0 and "empty net companion NSP" in result.stderr, "packer must reject empty NSP")
    nsp.write_bytes(members[nsp_name])
    package_remote.verify_net_companion(manifest)


def test_net_companion_verification() -> None:
    with tempfile.TemporaryDirectory(prefix="ptc-net-companion-") as temporary:
        root = Path(temporary)
        switch_dir = root / "build" / "switch"
        switch_dir.mkdir(parents=True)
        nsp = switch_dir / "net-exefs.nsp"
        flat = switch_dir / "playwise-net.bin"
        elf = switch_dir / package_remote.NET_COMPANION_ELF
        config = root / "net_companion" / "sysmodule.json"
        source = config.parent / "source" / "main.c"
        source.parent.mkdir(parents=True)
        minimal_cfg = """
            static const SocketInitConfig minimal_cfg = {
                .tcp_tx_buf_size = 0x4000,
                .tcp_rx_buf_size = 0x4000U,
                .sb_efficiency = 2,
                .num_bsd_sessions = 2,
                .bsd_service_type = BsdServiceType_User,
            };
        """
        source.write_text(minimal_cfg, encoding="utf-8")
        valid_config = {
            "program_id": "0x4200000000BD2301",
            "main_thread_stack_size": "0x10000",
            "service_host": [],
            "service_access": ["fsp-srv", "time:u", "spl:", "bsd:u", "nifm:u", "pctc:u"],
        }
        services = valid_config["service_access"]
        standard_zip = root / package_remote.STANDARD_PACKAGE
        manifest = write_package(standard_zip, boot2=True)
        embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")

        def reject(message: str, *, standard_package: Path | None = None) -> None:
            try:
                package_remote.verify_net_companion(manifest, standard_package=standard_package)
            except package_remote.PackageError as exc:
                require(message in str(exc), f"net companion: expected {message!r}, got {exc}")
            else:
                raise AssertionError(f"net companion accepted artifact with {message}")

        with mock.patch.object(package_remote, "ROOT", root):
            config.write_text(json.dumps(valid_config), encoding="utf-8")
            reject("missing or empty net companion NSP")
            nsp.touch()
            reject("missing or empty net companion NSP")
            nsp.write_bytes(b"NSP")
            reject("missing uncompressed sysmodule verification image")
            flat.write_bytes(embedded.replace(manifest["release_id"].encode("ascii"), b"stale"))
            reject("does not embed its generated manifest")
            for marker_kind, markers in (
                ("Release", package_remote.FORBIDDEN_RELEASE_MARKERS),
                ("secret", package_remote.FORBIDDEN_SECRET_MARKERS),
                ("Eden", package_remote.FORBIDDEN_EDEN_MARKERS),
            ):
                for marker in markers:
                    flat.write_bytes(embedded + b"\0" + marker)
                    reject(f"forbidden {marker_kind} marker")
            flat.write_bytes(embedded)

            for field, value in (
                ("program_id", "0x4200000000BD2300"),
                ("service_host", ["pctc:u"]),
                ("service_host", None),
                ("service_access", services[::-1]),
                ("service_access", services[:-1]),
                ("main_thread_stack_size", "0x10001"),
                ("main_thread_stack_size", True),
                ("main_thread_stack_size", "invalid"),
                *(("service_access", services + [service])
                  for service in ("pctl", "pctl:s", "ssl", "sfdnsres", "psc:m")),
            ):
                config.write_text(json.dumps(dict(valid_config, **{field: value})), encoding="utf-8")
                reject(field)
            config.write_text(json.dumps(valid_config), encoding="utf-8")

            reject("cannot read net companion ELF")
            elf.write_bytes(b"\x7fELF")
            reject("truncated ELF64 header")
            elf.write_bytes(net_companion_elf(1, machine=62))
            reject("expected AArch64 ELF64")
            wrong_endian = bytearray(net_companion_elf(1))
            wrong_endian[5] = 2
            elf.write_bytes(wrong_endian)
            reject("expected a little-endian ELF64 image")
            elf.write_bytes(net_companion_elf(1)[:64])
            reject("invalid ELF64 program header table")
            elf.write_bytes(net_companion_elf(1)[:-1])
            reject("invalid ELF64 PT_LOAD file range")
            elf.write_bytes(net_companion_elf())
            reject("no nonempty PT_LOAD segments")
            elf.write_bytes(net_companion_elf(0x1000, 0x1001))
            require(package_remote.net_companion_elf_memory_bytes(elf) == 0x3000,
                    "ELF memory must align each PT_LOAD independently using p_memsz")
            require(package_remote.net_companion_bsd_tmem_bytes(source) == 0x10000,
                    "net companion BSD memory must use the configured efficiency")
            source.write_text(minimal_cfg.replace(".sb_efficiency = 2", ".sb_efficiency = 3"), encoding="utf-8")
            reject("BSD transfer memory")
            source.write_text(minimal_cfg.replace(".sb_efficiency = 2", ".sb_efficiency = DEFAULT"), encoding="utf-8")
            reject("minimal_cfg.sb_efficiency")
            source.write_text(minimal_cfg.replace(".tcp_tx_buf_size = 0x4000,",
                                                  ".tcp_tx_buf_size = 1, .tcp_tx_buf_max_size = 0x3001,")
                              .replace(".tcp_rx_buf_size = 0x4000U,", ".tcp_rx_buf_size = 1,"), encoding="utf-8")
            require(package_remote.net_companion_bsd_tmem_bytes(source) == 0x8000,
                    "BSD transfer memory must round the effective buffer sum before applying efficiency")
            source.write_text(minimal_cfg, encoding="utf-8")

            # The individual budgets still fit when the total exceeds 1 MiB.
            elf.write_bytes(net_companion_elf(0xe0000, 1))
            reject("memory budget exceeded")
            elf.write_bytes(net_companion_elf(0xdffff))
            check_net_addon(root, manifest, nsp, standard_zip)
            nsp.write_bytes(b"net-sysmodule-nsp")
            web_path = root / "build/lan-web/index.html.gz"
            _, real_gzip = build_bundle()
            web_path.write_bytes(real_gzip)
            package_remote.verify_net_companion(manifest, standard_package=standard_zip)
            net_boot2 = "atmosphere/contents/4200000000BD2301/flags/boot2.flag"
            with zipfile.ZipFile(standard_zip, "a") as package:
                package.writestr(net_boot2, b"")
            reject(net_boot2, standard_package=standard_zip)
            package_remote.verify_net_companion(manifest)


def test_device_lab_zip_verification() -> None:
    manifest = {
        "schema_version": 1,
        "playwise_version": package_remote.PLAYWISE_VERSION,
        "commit": "b" * 40,
        "release_id": f"playwise-{package_remote.PLAYWISE_VERSION}+bbbbbbbbbbbb",
        "profile": "device-lab",
        "protocol_version": 1,
        "recovery_version": 1,
        "pctl_layout_version": 1,
        "build": {},
        "verified_environment": {},
    }
    embedded = json.dumps(manifest, ensure_ascii=True, separators=(",", ":")).encode("ascii")
    with tempfile.TemporaryDirectory(prefix="ptc-device-lab-package-") as tmp_dir:
        root = Path(tmp_dir)
        good = root / package_remote.DEVICE_LAB_PACKAGE
        with zipfile.ZipFile(good, "w") as package:
            package.writestr("switch/playwise-device-lab/build.json", json.dumps(manifest))
            package.writestr("switch/playwise-device-lab/playwise-device-lab.nro",
                valid_nro(with_icon=False, embedded_manifest=embedded + package_remote.DEVICE_LAB_NRO_UI_MARKER,
                    title=package_remote.DEVICE_LAB_NRO_TITLE,
                    display_version=package_remote.device_lab_nacp_version(package_remote.PLAYWISE_VERSION)))
            package.writestr("switch/.overlays/playwise-device-lab.ovl",
                valid_nro(with_icon=False, embedded_manifest=embedded +
                    package_remote.DEVICE_LAB_OVERLAY_UI_MARKER + package_remote.DEVICE_LAB_ACTIVATION_AB_MARKER,
                    title=package_remote.DEVICE_LAB_OVERLAY_TITLE,
                    display_version=package_remote.device_lab_nacp_version(package_remote.PLAYWISE_VERSION)))
            package.writestr(f"{package_remote.DEVICE_LAB_CONTENT_ROOT}/exefs.nsp", embedded)
            package.writestr(f"{package_remote.DEVICE_LAB_CONTENT_ROOT}/flags/", b"")
            package.writestr("DEVICE-LAB.txt", "任我玩 DEVICE LAB - 内部取证工具")
        package_remote.verify_device_lab_zip(good)

        missing_overlay = root / "missing-overlay.zip"
        with zipfile.ZipFile(good) as source, zipfile.ZipFile(missing_overlay, "w") as destination:
            for name in source.namelist():
                if name != "switch/.overlays/playwise-device-lab.ovl":
                    destination.writestr(name, source.read(name))
        try:
            package_remote.verify_device_lab_zip(missing_overlay)
        except package_remote.PackageError as exc:
            require("playwise-device-lab.ovl" in str(exc), "missing Lab Overlay must be identified")
        else:
            raise AssertionError("Device Lab package without its dedicated Overlay must be rejected")

        with zipfile.ZipFile(good, "a") as package:
            package.writestr(f"{package_remote.DEVICE_LAB_CONTENT_ROOT}/flags/boot2.flag", b"")
        try:
            package_remote.verify_device_lab_zip(good)
        except package_remote.PackageError as exc:
            require("must not enable boot2.flag" in str(exc), "Lab package boot flag rejection must be explicit")
        else:
            raise AssertionError("Device Lab package must remain opt-in")


def test_clean_package_safety() -> None:
    with tempfile.TemporaryDirectory(prefix="ptc-package-failure-") as tmp_dir:
        try:
            package_remote.clean_package_results(Path(tmp_dir))
        except package_remote.PackageError:
            return
    raise AssertionError("cleaning outside build/packages must be rejected")


def test_public_package_selection() -> None:
    with tempfile.TemporaryDirectory(prefix="ptc-public-packages-") as tmp_dir:
        root = Path(tmp_dir)
        standard = root / package_remote.STANDARD_PACKAGE
        complete = root / package_remote.COMPLETE_PACKAGE
        device_lab = root / package_remote.DEVICE_LAB_PACKAGE
        standard.write_bytes(b"standard")
        complete.write_bytes(b"complete")
        device_lab.write_bytes(b"device-lab")
        selected = package_remote.latest_packages(root)
        require(selected == {"playwise": standard, "complete": complete, "device_lab": device_lab},
                "build outputs must be selected by exact versioned names")

        addon = root / f"playwise-net-addon-{package_remote.PLAYWISE_VERSION}.zip"
        addon.write_bytes(b"net addon")
        require(package_remote.latest_packages(root, set(selected), net_addon_package=addon) == selected,
                "an explicitly requested addon must coexist with the full release ZIP set")
        addon.unlink()

        single_dir = root / "single"
        single_dir.mkdir()
        single_lab = single_dir / package_remote.DEVICE_LAB_PACKAGE
        single_lab.write_bytes(b"lab")
        lab_selected = package_remote.latest_packages(single_dir, target_packages={"device_lab"})
        require(lab_selected == {"device_lab": single_lab}, "single target selection must succeed")

        extra = root / "unexpected.zip"
        extra.write_bytes(b"extra")
        try:
            package_remote.latest_packages(root)
        except package_remote.PackageError as exc:
            require("exactly the standard, complete and device lab public zips" in str(exc),
                    "extra Zip must explain the output contract")
        else:
            raise AssertionError("an extra public Zip must be rejected")
        extra.unlink()
        complete.unlink()
        try:
            package_remote.latest_packages(root)
        except package_remote.PackageError as exc:
            require(package_remote.COMPLETE_PACKAGE in str(exc), "missing complete package must identify its exact name")
        else:
            raise AssertionError("a missing complete package must be rejected")


def test_parse_args_previews() -> None:
    with mock.patch.object(sys, "argv", ["package_remote.py", "--only", "previews"]):
        args = package_remote.parse_args()
        require(args.only == "previews", "parse_args must accept --only previews")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--previews"]):
        args = package_remote.parse_args()
        require(args.previews is True, "parse_args must accept --previews")


def test_parse_args_eden() -> None:
    with mock.patch.object(sys, "argv", ["package_remote.py"]):
        args = package_remote.parse_args()
        require(args.with_eden is True, "parse_args must default with_eden to True")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--no-eden"]):
        args = package_remote.parse_args()
        require(args.with_eden is False, "parse_args must accept --no-eden")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--without-eden"]):
        args = package_remote.parse_args()
        require(args.with_eden is False, "parse_args must accept --without-eden")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--with-eden"]):
        args = package_remote.parse_args()
        require(args.with_eden is True, "parse_args must accept --with-eden")


def test_parse_args_manual_verification() -> None:
    with mock.patch.object(sys, "argv", ["package_remote.py", "--clean", "--manual-device-verified"]):
        args = package_remote.parse_args()
        require((args.verified_model, args.verified_hos, args.verified_atmosphere) ==
                ("Nintendo Switch OLED", "22.5.0", "1.11.2"),
                "manual verification must use the default device environment")
    with mock.patch.object(sys, "argv", [
        "package_remote.py", "--manual-device-verified", "--verified-model", "Nintendo Switch Lite",
        "--verified-hos", "21.0.0", "--verified-atmosphere", "1.10.0",
    ]):
        args = package_remote.parse_args()
        require((args.verified_model, args.verified_hos, args.verified_atmosphere) ==
                ("Nintendo Switch Lite", "21.0.0", "1.10.0"),
                "explicit device environment must override defaults")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--verified-model", "Nintendo Switch Lite"]):
        with mock.patch.object(sys, "stderr"):
            try:
                package_remote.parse_args()
            except SystemExit as exc:
                require(exc.code == 2, "device fields without manual verification must fail")
            else:
                raise AssertionError("device fields without manual verification must fail")
    with mock.patch.object(sys, "argv", ["package_remote.py", "--manual-device-verified", "--verified-hos", " "]):
        with mock.patch.object(sys, "stderr"):
            try:
                package_remote.parse_args()
            except SystemExit as exc:
                require(exc.code == 2, "blank explicit device fields must fail")
            else:
                raise AssertionError("blank explicit device fields must fail")


def test_sync_doc_previews() -> None:
    def png(color: bytes, level: int = 9) -> bytes:
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress((b"\0" + color * 2) * 2, level)) + chunk(b"IEND", b""))
    new_child, old_child = png(b"\x10\x20\x30"), png(b"\x40\x50\x60")
    with tempfile.TemporaryDirectory() as temp_dir:
        root = Path(temp_dir)
        preview_dir = root / "build" / "ui-previews"
        doc_images_dir = root / "docs" / "images" / "usage"
        (preview_dir / "child").mkdir(parents=True)
        (preview_dir / "child" / "child-light.png").write_bytes(new_child)
        (doc_images_dir / "child").mkdir(parents=True)
        target_mod = doc_images_dir / "child" / "child-light.png"
        target_mod.write_bytes(old_child)
        with mock.patch.object(sync_doc_previews, "PREVIEW_FILES", ("child/child-light.png", "today/parent-dark.png")):
            try:
                sync_doc_previews.synchronize(preview_dir, doc_images_dir)
            except FileNotFoundError:
                pass
            else:
                raise AssertionError("a missing selected scene must fail before copying")
            require(target_mod.read_bytes() == old_child, "missing scene must not partly synchronize")
            (preview_dir / "today").mkdir()
            (preview_dir / "today" / "parent-dark.png").write_bytes(png(b"\x70\x80\x90"))
            try:
                sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True)
            except ValueError:
                pass
            else:
                raise AssertionError("stale documentation image must fail the check")
            synced = sync_doc_previews.synchronize(preview_dir, doc_images_dir)
            require(synced == 2, f"expected 2 synced images, got {synced}")
            require(target_mod.read_bytes() == new_child, "selected scene must be updated")
            require(sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True) == 0,
                    "unchanged previews must pass the freshness check")
            orphan_dir = doc_images_dir / "legacy"
            orphan_dir.mkdir()
            orphan = orphan_dir / "orphan.png"
            orphan.write_bytes(old_child)
            try:
                sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True)
            except ValueError:
                pass
            else:
                raise AssertionError("unexpected extra file must fail the check")
            pruned = sync_doc_previews.synchronize(preview_dir, doc_images_dir)
            require(pruned == 1, f"expected 1 pruned orphan, got {pruned}")
            require(not orphan.exists() and not orphan_dir.exists(),
                    "orphan file and empty directory must be removed during sync")
            require(sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True) == 0,
                    "pruned previews must pass the freshness check")
            alternate = png(b"\x10\x20\x30", level=0)
            require(alternate != new_child, "compression fixture must have different PNG bytes")
            target_mod.write_bytes(alternate)
            require(sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True) == 0,
                    "identical pixels with different compression must pass")
            require(target_mod.read_bytes() == alternate, "equal pixels must not rewrite the baseline")
            corrupt = bytearray(alternate)
            corrupt[-1] ^= 1
            target_mod.write_bytes(corrupt)
            try:
                sync_doc_previews.synchronize(preview_dir, doc_images_dir, check=True)
            except ValueError:
                pass
            else:
                raise AssertionError("a corrupt PNG must fail comparison")


def test_incremental_host_and_manifest_profiles() -> None:
    if os.name == "nt":
        print("Make incremental integration: deferred to the required devkitPro regression")
        return
    with tempfile.TemporaryDirectory(prefix="ptc-incremental-") as temporary:
        root = Path(temporary)
        for name in ("Makefile", "common/version.mk", "tools/build/stage_timer.py"):
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, path)
        inputs = {
            "tests/overlay_memory/test.cpp": '#include "common/nested/value.h"\nint main() { return VALUE; }\n',
            "common/nested/value.h": '#include "value.inc"\n',
            "common/nested/value.inc": '#define VALUE 0\n',
            "companion/overlay/vendor/libtesla/include/playwise_glyph_cache.hpp": '// fixture\n',
            "companion/overlay/vendor/libtesla/include/playwise_poll_policy.hpp": '// fixture\n',
        }
        for name, content in inputs.items():
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
        env = {key: value for key, value in os.environ.items()
               if key not in {"MAKEFLAGS", "MAKEOVERRIDES", "MFLAGS", "MAKELEVEL", "PLAYWISE_TIMING_FILE"}}
        target = "build/host/test_overlay_memory"
        def make(*arguments: str) -> subprocess.CompletedProcess[str]:
            return subprocess.run(["make", "-j2", *arguments], cwd=root, env=env,
                                  capture_output=True, text=True)
        def build(*arguments: str) -> str:
            result = make(target, *arguments)
            require(result.returncode == 0, result.stdout + result.stderr)
            return result.stdout
        def edit(name: str, content: str) -> None:
            path = root / name
            # Only the edited input is newer than the binary. Aging the binary
            # alone would let unrelated prerequisites mask a missing dependency.
            for existing in root.rglob("*"):
                if existing.is_file():
                    os.utime(existing, (1, 1))
            os.utime(root / target, (2, 2))
            path.write_text(content, encoding="utf-8")
            os.utime(path, (3, 3))
        require("test-compile" in build(), "first build compiles")
        executable = root / target
        before = executable.stat().st_mtime_ns
        require("test-compile" not in build() and executable.stat().st_mtime_ns == before,
                "unchanged inputs reuse the binary across Make invocations")
        edit("common/nested/value.inc", "#define VALUE 7\n")
        require("test-compile" in build(), "nested .inc edit invalidates cached binary")
        require(subprocess.run([str(executable)]).returncode == 7, "new included value reaches executable")
        require("test-compile" not in build(), "new input is reusable after rebuild")
        require("test-compile" in build("HOST_CFLAGS=-std=c99 -DCHANGED_FLAGS"),
                "compiler flag change invalidates the cache")
        require("test-compile" not in build("HOST_CFLAGS=-std=c99 -DCHANGED_FLAGS"),
                "same flags preserve the cache")
        require("test-compile" in build(), "restoring default flags rebuilds once")
        require("test-compile" not in build(), "restored defaults are reusable")
        edit("tests/overlay_memory/test.cpp",
             '#include <cstdio>\nint main(int, char **argv) { char out[32]; '
             'return std::snprintf(out, sizeof(out), argv[0]); }\n')
        unsafe = make(target)
        require(unsafe.returncode != 0 and "format-security" in unsafe.stderr,
                "host builds must reject text used as a format without arguments")
        edit("tests/overlay_memory/test.cpp",
             '#include <cstdio>\n#include <cstring>\nint main() { char out[32]; '
             'std::snprintf(out, sizeof(out), "%s", "100% ready"); '
             'return std::strcmp(out, "100% ready"); }\n')
        build()
        require(subprocess.run([str(executable)]).returncode == 0,
                "literal percent signs in copied text are preserved")
        edit("tests/overlay_memory/test.cpp", "int main() { return 3; }\n")
        require("test-compile" in build(), "source edits invalidate cached binary")
        require(subprocess.run([str(executable)]).returncode == 3, "source edit reaches executable")
        edit("tests/overlay_memory/test.cpp", '#include "common/nested/value.h"\nint main() { return VALUE; }\n')
        edit("common/nested/value.inc", "#error deliberate broken include\n")
        require(make(target).returncode != 0, "failed recompile must reject cached success")
        edit("common/nested/value.inc", "#define VALUE 0\n")
        build()
        (root / "common/nested/value.inc").unlink()
        require(make(target).returncode != 0, "removed include must reject cached success")
        selected = make("-n", "manifest", "eden-test-manifest", "device-lab-manifest")
        require(selected.returncode == 0, selected.stderr)
        require(selected.stdout.count("generate_release_manifest.py") == 1,
                "all profiles share one fresh identity collection")
        require(all(f"--output {profile} " in selected.stdout for profile in ("release", "eden-test", "device-lab")),
                "each selected profile retains separate outputs")
        eden = make("-n", "eden-test-manifest")
        require("--output eden-test " in eden.stdout and "--output release " not in eden.stdout,
                "Eden-only builds must not generate release metadata")
        net_makefile = root / "net_companion" / "Makefile"
        net_makefile.parent.mkdir()
        net_makefile.write_text("all:\n\t@true\n", encoding="utf-8")
        net = make("-n", "net-companion-nsp", "DEVKITA64=/test/devkitA64")
        require(net.returncode == 0, net.stdout + net.stderr)
        require("--output release build/generated/release-manifest.json build/generated/release_manifest.h"
                in net.stdout, "the standalone net target must generate the release manifest")
        require("cp net_companion/playwise-net.elf build/switch/playwise-net.elf" in net.stdout,
                "the standalone net target must copy its ELF for memory budget verification")
        require("/test/devkitA64/bin/aarch64-none-elf-objcopy -O binary "
                "build/switch/playwise-net.elf build/switch/playwise-net.bin" in net.stdout,
                "the standalone net target must export a flat image for verification")
        addon = make("-n", "net-companion-package", "DEVKITA64=/test/devkitA64")
        require(addon.returncode == 0, addon.stdout + addon.stderr)
        require("--output release build/generated/release-manifest.json build/generated/release_manifest.h"
                in addon.stdout, "the standalone addon target must generate the release manifest")
        steps = ("build_lan_web.py --output build/lan-web/index.html.gz",
                 "cp net_companion/playwise-net.nsp build/switch/net-exefs.nsp",
                 "playwise net-addon-zip -- python3 tools/build/package_net_addon.py")
        positions = [addon.stdout.find(step) for step in steps]
        require(all(position >= 0 for position in positions) and positions == sorted(positions),
                "addon packaging must run after the LAN web and NSP builds")


def test_parse_args_stripped_components() -> None:
    with mock.patch.object(sys, "argv", ["package_remote.py"]):
        args = package_remote.parse_args()
        require(args.only == "default", "default target should be 'default'")
        require(args.with_device_lab is False, "device lab must be disabled by default")
        require(args.with_net_companion is False, "net companion must be disabled by default")
        require(args.with_complete is False, "complete package must be disabled by default")
        require(args.with_previews is False, "previews must be disabled by default")
        require(args.preview_scope == "docs-zh", "preview scope defaults to Chinese documentation")
        require(args.with_eden is True, "Eden test app must be enabled by default")
        require(args.clean is False, "incremental build must be enabled by default")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--release"]):
        args = package_remote.parse_args()
        require(args.release is True, "parse_args must accept --release")
        require(args.preview_scope == "docs", "release build must default preview scope to docs")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--release", "--preview-scope", "all"]):
        args = package_remote.parse_args()
        require(args.preview_scope == "all", "explicit --preview-scope all must override release default")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--with-device-lab"]):
        args = package_remote.parse_args()
        require(args.with_device_lab is True, "parse_args must accept --with-device-lab")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--with-net-companion"]):
        args = package_remote.parse_args()
        require(args.with_net_companion is True, "parse_args must accept --with-net-companion")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--device-lab"]):
        args = package_remote.parse_args()
        require(args.with_device_lab is True, "parse_args must accept --device-lab shorthand")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--with-complete"]):
        args = package_remote.parse_args()
        require(args.with_complete is True, "parse_args must accept --with-complete")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--complete"]):
        args = package_remote.parse_args()
        require(args.with_complete is True, "parse_args must accept --complete shorthand")

    with mock.patch.object(sys, "argv", ["package_remote.py", "--with-previews"]):
        args = package_remote.parse_args()
        require(args.with_previews is True, "parse_args must accept --with-previews")


def test_eden_dependency_inventory() -> None:
    if os.name == "nt":
        print("Eden Make dependency inventory: deferred to devkitPro regression")
        return
    with tempfile.TemporaryDirectory(prefix="ptc-eden-dependencies-") as temporary:
        sdk = Path(temporary)
        pkg = sdk / "portlibs/switch/bin/aarch64-none-elf-pkg-config"
        pkg.parent.mkdir(parents=True)
        pkg.write_text("#!/bin/sh\nexit 0\n", encoding="ascii")
        pkg.chmod(0o755)
        for eden in (0, 1):
            command = ["make", "--no-print-directory", "-sf", "Makefile", "-f", "-", "dependency_inventory",
                       f"DEVKITPRO={sdk}", f"DEVKITA64={sdk}", f"EDEN_BUILD={eden}", "BUILD=__dependency_inventory__"]
            result = subprocess.run(command, cwd=ROOT / "companion/nro", text=True, capture_output=True, check=True,
                                    input="dependency_inventory:\n\t@printf '%s\\n' '$(DEPENDS)'\n")
            dependencies = set(result.stdout.split())
            require(("__dependency_inventory__/eden_runtime.d" in dependencies) == bool(eden),
                    "actual Make evaluation must include appended Eden observation dependencies")
            require(("__dependency_inventory__/sysmodule_setup.d" in dependencies) == bool(eden),
                    "Eden control-core header dependencies must follow the final object list")
            require("__dependency_inventory__/nro_online_update.d" in dependencies,
                    "later update objects retain dependency tracking")


def main() -> int:
    test_container_command()
    test_net_companion_command()
    test_net_companion_cleanup()
    test_clean_build_profiles()
    test_incremental_host_and_manifest_profiles()
    test_build_identity_detection()
    test_ssh_command()
    test_loopback_host_file_lifetime()
    test_git_newline_transport()
    test_container_ssh_key_persistence()
    test_zip_verification()
    test_eden_nro_verification()
    test_eden_dependency_inventory()
    test_net_companion_verification()
    test_device_lab_zip_verification()
    test_clean_package_safety()
    test_public_package_selection()
    test_parse_args_previews()
    test_parse_args_eden()
    test_parse_args_manual_verification()
    test_parse_args_stripped_components()
    test_sync_doc_previews()
    print("Container package helper tests passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
