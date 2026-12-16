#!/usr/bin/env python3
from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import run_lan_browser as runner


class BrowserRunnerTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.report = Path(directory.name) / "results" / "browser.json"

    def invoke(self, *args: str) -> tuple[int, str]:
        output = io.StringIO()
        with redirect_stdout(output), redirect_stderr(output):
            code = runner.main([*args, "--report", str(self.report)])
        return code, output.getvalue()

    def read_report(self) -> dict:
        return json.loads(self.report.read_text(encoding="utf-8"))

    def test_default_smoke_and_optional_node_modules(self) -> None:
        with patch.object(runner, "check_browser", return_value=None) as check, \
             patch.object(runner, "run_preview", return_value=0) as preview, \
             patch.object(runner, "run_c_host") as host:
            code, _ = self.invoke("modules")
        self.assertEqual(code, 0)
        self.assertEqual(check.call_args.args[0][-1], str(Path("modules").resolve()))
        self.assertEqual(preview.call_args.args[1], "smoke")
        host.assert_not_called()
        report = self.read_report()
        self.assertEqual(report["schema_version"], 1)
        self.assertEqual(report["status"], "passed")
        self.assertEqual(report["suites"][0]["status"], "passed")
        self.assertEqual(report["suites"][0]["exit_code"], 0)
        self.assertGreaterEqual(report["suites"][0]["duration_seconds"], 0)

    def test_visual_suite_launches_preview_with_visual_driver_flag(self) -> None:
        driver = Path(runner.__file__).with_name("lan_browser.mjs")
        command = ["node", str(driver)]
        with patch.object(runner, "check_browser", return_value=None), \
             patch.object(runner, "run_preview", wraps=runner.run_preview) as preview, \
             patch("tools.build.build_lan_web.build_bundle", return_value=(None, "")), \
             patch("tools.build.lan_preview.Preview") as fixture, \
             patch("tools.build.lan_preview.PreviewServer"), \
             patch.object(runner, "Thread"), \
             patch.object(runner.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as process, \
             redirect_stdout(io.StringIO()):
            fixture.return_value.secret = "fixture-secret"
            code = runner.main(["--suite", "visual"])
        self.assertEqual(code, 0)
        preview.assert_called_once_with(command, "visual")
        process.assert_called_once()
        self.assertEqual(process.call_args.args[0], [*command, "--visual"])
        self.assertEqual(json.loads(process.call_args.kwargs["input"])["suite"], "visual")

    def test_visual_driver_disables_partial_software_raster(self) -> None:
        source = Path(runner.__file__).with_name("lan_browser.mjs").read_text(encoding="utf-8")
        self.assertRegex(source, r'const\s+visualMode\s*=\s*args\.at\(-1\)\s*===\s*"--visual"')
        self.assertRegex(
            source,
            r'chromium\.launch\(\{[^}]*\bargs:\s*visualMode\s*\?\s*'
            r'\[\s*"--disable-gpu"\s*,\s*"--disable-partial-raster"\s*\]\s*:\s*\[\s*\]',
            "Visual Chrome must disable GPU and partial raster while other suites use default launch args",
        )

    def test_all_expands_once_with_first_occurrence_order(self) -> None:
        with patch.object(runner, "check_browser", return_value=None), \
             patch.object(runner, "run_preview", return_value=0) as preview, \
             patch.object(runner, "run_c_host", return_value=0) as host:
            code, _ = self.invoke("--suite", "rules", "--suite", "all", "--suite", "rules", "--suite", "c-host")
        self.assertEqual(code, 0)
        order = ["rules", "smoke", "faults", "concurrency", "visual", "c-host"]
        self.assertEqual([call.args[1] for call in preview.call_args_list], order[:-1])
        host.assert_called_once()
        self.assertEqual([entry["suite"] for entry in self.read_report()["suites"]], order)

    def test_failed_suite_blocks_following_suites_and_does_not_record_errors(self) -> None:
        private = "http://127.0.0.1:60001/#remote_secret=0123456789abcdef"
        with patch.object(runner, "check_browser", return_value=None), \
             patch.object(runner, "run_preview", side_effect=[0, RuntimeError(private)]) as preview, \
             patch.object(runner, "run_c_host") as host:
            code, output = self.invoke("--suite", "all")
        self.assertEqual(code, 1)
        self.assertEqual(preview.call_count, 2)
        host.assert_not_called()
        raw = self.report.read_text(encoding="utf-8")
        for marker in (private, "remote_secret", "0123456789abcdef"):
            self.assertNotIn(marker, raw + output)
        report = json.loads(raw)
        self.assertEqual(report["status"], "failed")
        self.assertEqual([entry["status"] for entry in report["suites"]], ["passed", "failed", *["blocked"] * 4])
        self.assertEqual(report["suites"][1]["reason"], "runner_error")
        self.assertEqual(report["suites"][-1]["reason"], "previous_suite_failed")

    def test_missing_browser_prerequisite_blocks_before_starting_any_fixture(self) -> None:
        with patch.object(runner.shutil, "which", return_value=None), \
             patch.object(runner.subprocess, "run") as process, \
             patch.object(runner, "run_suite") as suite:
            code, output = self.invoke("--suite", "all")
        self.assertEqual(code, 1)
        process.assert_not_called()
        suite.assert_not_called()
        report = self.read_report()
        self.assertEqual(report["browser_check"]["reason"], "node_missing")
        self.assertTrue(all(entry["status"] == "blocked" for entry in report["suites"]))
        self.assertIn("Node.js", output)

    def test_playwright_and_chrome_prerequisite_exit_codes(self) -> None:
        for code, reason in ((2, "playwright_unavailable"), (3, "chrome_unavailable")):
            with self.subTest(code=code), patch.object(runner.shutil, "which", return_value="node"), \
                 patch.object(runner.subprocess, "run", return_value=subprocess.CompletedProcess([], code)):
                self.assertEqual(runner.check_browser(["node", "driver.mjs"]), reason)

    def test_missing_host_executable_is_a_suite_failure(self) -> None:
        with patch.object(runner, "check_browser", return_value=None), \
             patch.object(runner, "run_c_host", side_effect=FileNotFoundError("private path")):
            code, output = self.invoke("--suite", "c-host")
        self.assertEqual(code, 1)
        self.assertIn("existing executable Host binary", output)
        self.assertNotIn("private path", output)
        self.assertEqual(self.read_report()["suites"][0]["reason"], "c_host_unavailable")

    def test_existing_report_is_not_overwritten_and_blocks_launch(self) -> None:
        self.report.parent.mkdir()
        self.report.write_bytes(b"original evidence")
        with patch.object(runner, "check_browser") as check:
            code, _ = self.invoke()
        self.assertEqual(code, 1)
        check.assert_not_called()
        self.assertEqual(self.report.read_bytes(), b"original evidence")


if __name__ == "__main__":
    unittest.main()
