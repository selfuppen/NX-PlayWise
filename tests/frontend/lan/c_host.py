"""Run the C Host browser suite locally or through loopback devkitPro SSH."""
from __future__ import annotations

import argparse
from collections.abc import Iterator
from contextlib import contextmanager, nullcontext
import json
import os
from pathlib import Path
import queue
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile
from threading import Thread
import time
from urllib.parse import urlencode

from .c_host_fixture import DEVICE, HOST_SERVER, PASS, REMOTE_SECRET, ROOT


FIXTURE = "tests/frontend/lan/c_host_fixture.py"
LOOPBACK = "127.0.0.1"


def ssh_profile(args: argparse.Namespace, directory: Path) -> list[str]:
    executable = "ssh"
    if os.name == "nt":
        system_root = os.environ.get("SystemRoot")
        native_ssh = Path(system_root) / "System32" / "OpenSSH" / "ssh.exe" if system_root else None
        if native_ssh and native_ssh.is_file():
            executable = str(native_ssh)
    if shutil.which(executable) is None:
        raise FileNotFoundError("OpenSSH is required for the C Host loopback profile")
    config = directory / "ssh_config"
    known_hosts = (directory / "known_hosts").as_posix()
    config.write_text(f'UserKnownHostsFile "{known_hosts}"\n', encoding="utf-8")
    command = [
        executable, "-F", str(config), "-T", "-p", str(args.port), "-l", args.user,
        "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", "-o", "ServerAliveInterval=5",
        "-o", "ServerAliveCountMax=2", "-o", "StrictHostKeyChecking=accept-new",
    ]
    if args.identity:
        if not args.identity.is_file():
            raise FileNotFoundError("The supplied C Host SSH identity does not exist")
        command.extend(["-o", "IdentitiesOnly=yes", "-i", str(args.identity.absolute())])
    return command


def read_line(process: subprocess.Popen[bytes], limit: int, timeout: int) -> bytes:
    assert process.stdout is not None
    stream = process.stdout
    ready: queue.Queue[bytes] = queue.Queue()
    # Windows select cannot wait on subprocess stdout pipes.
    Thread(target=lambda: ready.put(stream.readline(limit)), daemon=True).start()
    try:
        return ready.get(timeout=timeout).rstrip(b"\r\n")
    except queue.Empty as error:
        raise TimeoutError("Timed out waiting for a C Host test control message") from error


@contextmanager
def running_fixture(command: list[str]) -> Iterator[tuple[subprocess.Popen[bytes], int]]:
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        assert process.stdout is not None and process.stdin is not None
        try:
            reply = read_line(process, 64, 20)
            if reply == b"MISSING_HOST" or not reply:
                raise FileNotFoundError("The C Host fixture is unavailable")
            match = re.fullmatch(rb"READY (\d+)", reply)
            if not match or not 0 < int(match[1]) <= 65535:
                raise RuntimeError("C Host fixture did not announce a valid port")
            yield process, int(match[1])
        finally:
            if not process.stdin.closed:
                process.stdin.close()
            try:
                process.wait(timeout=8)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


@contextmanager
def forwarded_port(ssh: list[str], remote_port: int) -> Iterator[int]:
    with socket.socket() as reservation:
        reservation.bind((LOOPBACK, 0))
        local_port = reservation.getsockname()[1]
    forward = f"{LOOPBACK}:{local_port}:{LOOPBACK}:{remote_port}"
    with subprocess.Popen([*ssh, "-N", "-o", "ExitOnForwardFailure=yes", "-L", forward, LOOPBACK],
                          stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL) as process:
        try:
            deadline = time.monotonic() + 12
            while True:
                if process.poll() is not None:
                    raise RuntimeError(f"SSH loopback forwarding exited with code {process.returncode}")
                try:
                    with socket.create_connection((LOOPBACK, local_port), timeout=0.25):
                        break
                except OSError:
                    if time.monotonic() >= deadline:
                        raise TimeoutError("Timed out starting the SSH loopback forward")
                    time.sleep(0.05)
            yield local_port
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def run_browser(command: list[str], config: dict[str, str | dict[str, str]],
                fixture: subprocess.Popen[bytes]) -> tuple[int, bytes]:
    assert fixture.stdin is not None
    with subprocess.Popen([*command, "--c-host"], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as browser:
        assert browser.stdin is not None
        try:
            browser.stdin.write(json.dumps(config).encode() + b"\n")
            browser.stdin.flush()
            for _ in range(2):
                message = read_line(browser, 64, 35)
                if not message:
                    return browser.wait(timeout=5) or 1, b""
                if message != b"ARM":
                    raise RuntimeError("Unexpected C Host browser control message")
                fixture.stdin.write(b"ARM\n")
                fixture.stdin.flush()
                if read_line(fixture, 64, 10) != b"ARMED":
                    raise RuntimeError("C Host fixture did not arm the pending request")
                browser.stdin.write(b"ARMED\n")
                browser.stdin.flush()
            evidence, _ = browser.communicate(timeout=75)
            return browser.returncode, evidence
        finally:
            if browser.poll() is None:
                if not browser.stdin.closed:
                    browser.stdin.close()
                try:
                    browser.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    browser.kill()
                    browser.wait()


def run(command: list[str], args: argparse.Namespace) -> int:
    use_ssh = args.ssh or os.name == "nt"
    host_keys = tempfile.TemporaryDirectory(prefix="playwise-lan-ssh-") if use_ssh else nullcontext()
    with host_keys as directory:
        if use_ssh:
            ssh = ssh_profile(args, Path(directory))
            fixture = shlex.join(["python3", "-X", "utf8", str(args.container_path / FIXTURE)])
            fixture_command = [*ssh, LOOPBACK, fixture]
        else:
            if not HOST_SERVER.is_file() or not os.access(HOST_SERVER, os.X_OK):
                raise FileNotFoundError("An existing executable C Host binary is required")
            fixture_command = [sys.executable, "-X", "utf8", str(ROOT / FIXTURE)]
        with running_fixture(fixture_command) as (process, port):
            tunnel = forwarded_port(ssh, port) if use_ssh else nullcontext(port)
            with tunnel as browser_port:
                fragment = urlencode({"device_id": DEVICE, "remote_secret": REMOTE_SECRET})
                config = {"suite": "c-host", "device": DEVICE,
                          "links": {"host": f"http://{LOOPBACK}:{browser_port}/#{fragment}"}}
                exit_code, evidence = run_browser(command, config, process)
                if exit_code:
                    return exit_code
                # Report success after checking the browser's request IDs on disk and shutting down Host.
                report, _ = process.communicate(input=evidence, timeout=12)
                if process.returncode or report.decode("utf-8").strip() != PASS:
                    raise RuntimeError("C Host fixture did not confirm disk assertions and cleanup")
    print(PASS, flush=True)
    return 0
