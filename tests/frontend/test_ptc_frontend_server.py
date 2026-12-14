#!/usr/bin/env python3
from __future__ import annotations

import argparse
from collections.abc import Sequence
from http.server import ThreadingHTTPServer
import json
from pathlib import Path
import shutil
import subprocess
import sys
import threading
from urllib.error import HTTPError
from urllib.request import Request, urlopen


ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
STATIC_ROOT = TOOLS / "ptc_frontend"
sys.path.insert(0, str(ROOT))

from tools.ptc_frontend_server import Handler, STATIC_ASSETS  # noqa: E402
from tools.build.build_ptc_standalone import render_standalone  # noqa: E402


def assert_equal(actual, expected, label: str) -> None:
    if actual != expected:
        raise AssertionError(f"{label}: expected {expected!r}, got {actual!r}")


def assert_true(value, label: str) -> None:
    if not value:
        raise AssertionError(f"{label}: expected truthy value")


def request(url: str, *, method: str = "GET") -> tuple[int, dict[str, str], bytes]:
    req = Request(url, data=b"{}" if method == "POST" else None, method=method)
    try:
        with urlopen(req, timeout=5) as response:
            return response.status, {key.lower(): value for key, value in response.headers.items()}, response.read()
    except HTTPError as exc:
        return exc.code, {key.lower(): value for key, value in exc.headers.items()}, exc.read()


def test_static_assets_and_copy() -> None:
    index = (STATIC_ROOT / "index.html").read_text(encoding="utf-8")
    app = (STATIC_ROOT / "app.js").read_text(encoding="utf-8")
    token = (STATIC_ROOT / "token.js").read_text(encoding="utf-8")
    storage = (STATIC_ROOT / "storage.js").read_text(encoding="utf-8")
    pairing = (STATIC_ROOT / "pairing.js").read_text(encoding="utf-8")
    i18n = (STATIC_ROOT / "i18n.js").read_text(encoding="utf-8")
    worker = (STATIC_ROOT / "sw.js").read_text(encoding="utf-8")
    manifest = json.loads((STATIC_ROOT / "manifest.webmanifest").read_text(encoding="utf-8"))
    standalone = (STATIC_ROOT / "playwise-offline.html").read_text(encoding="utf-8")

    for path, (filename, _) in STATIC_ASSETS.items():
        assert_true((STATIC_ROOT / filename).is_file(), f"asset for {path}")
    assert_true("/api/token" not in index + app + worker, "removed token API is not referenced")
    runtime = app + token + storage + pairing + i18n + worker
    assert_true("https://" not in runtime, "no external HTTPS runtime dependency")
    assert_true("http://" not in index + runtime, "no external HTTP dependency")
    assert_equal(index.count("https://"), 3, "only the three approved HTTPS links")
    assert_true('href="https://github.com/selfuppen"' in index, "author GitHub link")
    assert_true('href="https://github.com/selfuppen/NX-PlayWise"' in index, "project source link")
    assert_true('href="https://gitee.com/selfuppen/nx-playwise"' in index, "project Gitee mirror link")
    assert_equal(index.count('target="_blank" rel="noopener noreferrer"'), 3, "external link isolation")
    assert_true("playwise-public-demo-secret-0001" in index, "public demo secret is explicit")
    assert_true("device_id" in app + pairing and "grant_secret" in app + pairing, "fragment pairing fields")
    assert_true("history.replaceState" in app, "fragment is cleared after parsing")
    assert_true("importFile" in index + app, "configuration file import")
    assert_true("langToggle" in index and "data-i18n" in index, "i18n language toggle and attributes")
    assert_true("headerDeviceBtn" in index and "pairingDrawer" in index, "compact host pill and pairing bottom drawer")
    assert_true(index.index('id="result"') < index.index('id="generator"'), "result ticket sits above the workbench")
    assert_true("Generate a Playtime Code" in i18n, "English translation presence")
    assert_true("生成 8 位数字加时码" in index, "v2 generation copy")
    assert_true("常见排错指南" in index and "紧急停用已开启" in index, "PWA troubleshooting guide")
    assert_true("任我玩" in index and "PlayWise" in index, "bilingual product name")
    assert_true("Play Wise. Play More." in index, "brand slogan")
    assert_true("密钥留在此设备" in index, "bounded local-generation privacy copy")
    assert_true("used_token" not in index and "加时码已使用" in index, "collision recovery copy")
    assert_true("cryptoApi.subtle" in token, "Web Crypto HMAC implementation")
    assert_true("getRandomValues" in token and "Math.random" not in token, "cryptographic random nonce")
    assert_true("hmacSha256" in token, "standalone HMAC fallback")
    assert_true("10514680" in token, "fixed vector self-test")
    assert_true("ptc.frontend.config.v1" in storage, "versioned config storage key")
    assert_true("ptc.frontend.nonces.v1" in storage, "versioned nonce storage key")
    assert_true("ptc.frontend.lang.v1" in storage, "versioned language storage key")
    assert_true("navigator.serviceWorker.register" in app, "service worker registration")
    assert_true("caches.open" in worker and "localStorage" not in worker, "worker caches only assets")
    assert_true('"./playwise-offline.html"' in worker, "offline download is available from the PWA cache")
    assert_equal(manifest["display"], "standalone", "PWA display mode")
    assert_equal(manifest["start_url"], "./", "portable PWA start URL")
    assert_equal(manifest["name"], "任我玩 · PlayWise", "PWA product name")
    assert_true("STATIC_URLS.has(url.href)" in worker, "worker caches only the static allowlist")
    assert_true(any("maskable" in icon["purpose"] for icon in manifest["icons"]), "maskable icon")
    assert_equal(standalone, render_standalone(), "committed standalone artifact")
    assert_true('data-standalone="true"' in standalone, "standalone runtime marker")
    assert_true("单文件离线版" in standalone and "parent-import.json" in standalone, "standalone guidance")
    for label, page in (("online", index), ("offline", standalone)):
        assert_true("配置文件不随安装包提供" in page, f"{label} export prerequisite")
        assert_true("按 A“导出配置文件”并验证家长密码" in page, f"{label} Switch export action")
        assert_true("/switch/playwise/parent-import.json" in page, f"{label} SD card path")
    assert_true("connect-src 'none'" in standalone, "standalone blocks network requests")
    assert_true("script-src 'sha256-" in standalone and "style-src 'sha256-" in standalone, "hashed inline CSP")
    for external_asset in ["./app.js", "./token.js", "./storage.js", "./pairing.js", "./i18n.js", "./styles.css", "./sw.js", "./manifest.webmanifest"]:
        assert_true(external_asset not in standalone, f"standalone omits {external_asset}")
    assert_true('<script src=' not in standalone and 'type="module"' not in standalone, "standalone script is inline classic JS")


def test_http_surface() -> None:
    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": .01}, daemon=True)
    thread.start()
    base_url = f"http://127.0.0.1:{server.server_port}"
    try:
        for path, (_, expected_type) in STATIC_ASSETS.items():
            status, headers, body = request(base_url + path)
            assert_equal(status, 200, f"GET {path}")
            assert_true(body, f"body for {path}")
            assert_equal(headers["content-type"], expected_type, f"MIME for {path}")
            assert_equal(headers["x-content-type-options"], "nosniff", f"nosniff for {path}")
            assert_equal(headers["referrer-policy"], "no-referrer", f"referrer policy for {path}")
            assert_true("default-src 'self'" in headers["content-security-policy"], f"CSP for {path}")

        _, _, download_page = request(base_url + "/download-offline.html")
        assert_true(
            b'href="./playwise-offline.html" download="playwise-offline.html"' in download_page,
            "QR landing page offers a same-origin download with the standalone filename",
        )
        _, _, downloaded_html = request(base_url + "/playwise-offline.html")
        assert_true(
            downloaded_html == (STATIC_ROOT / "playwise-offline.html").read_bytes(),
            "download target serves the verified standalone HTML bytes",
        )

        status, _, body = request(base_url + "/styles.css", method="HEAD")
        assert_equal(status, 200, "HEAD asset status")
        assert_equal(body, b"", "HEAD has no body")

        for path in ["/missing", "/../grant_code.py", "/%2e%2e/grant_code.py", "/api/token"]:
            status, _, _ = request(base_url + path)
            assert_equal(status, 404, f"GET rejects {path}")

        status, _, _ = request(base_url + "/api/token", method="POST")
        assert_equal(status, 404, "removed POST token API")
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=2)


def test_javascript_modules() -> None:
    node = shutil.which("node")
    if node is None:
        print("SKIP: Node.js is unavailable for the offline frontend modules")
        return
    runner = ROOT / "tests" / "frontend" / "test_ptc_frontend_modules.mjs"
    result = subprocess.run([node, str(runner)], cwd=ROOT, encoding="utf-8", capture_output=True, timeout=30)
    if result.returncode != 0:
        raise AssertionError(f"JavaScript frontend tests failed:\n{result.stdout}\n{result.stderr}")
    assert_true("PTC frontend JavaScript tests passed" in result.stdout, "JavaScript test completion")
    print("PASS: PTC frontend JavaScript modules")


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Test the static frontend and its JavaScript modules.")
    parser.add_argument("--node-only", action="store_true", help="run the JavaScript modules")
    args = parser.parse_args(argv)
    test_javascript_modules()
    if not args.node_only:
        test_static_assets_and_copy()
        test_http_surface()
        print("PTC static frontend tests passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
