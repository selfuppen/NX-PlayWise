#!/usr/bin/env python3
"""Run deterministic production-resource gates and retain machine-readable metrics."""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
from statistics import median
import subprocess
import sys


def validate_nro(metrics: dict, scenes: dict) -> None:
    for field, expected in (("pixel_comparisons", 768), ("clip_comparisons", 17 * 3 * 6 * 8),
                            ("language_cache_clears", 2)):
        if type(metrics.get(field)) is not int or metrics[field] != expected:
            raise ValueError(f"invalid NRO {field}")
    if type(metrics.get("language_bitmap_peak_bytes")) is not int or metrics["language_bitmap_peak_bytes"] <= 0:
        raise ValueError("invalid language bitmap peak")
    expected_scenes = {"panel", "dense_segments", "focus_move", "theme_switch", "dialog_toggle"}
    if not isinstance(scenes, dict) or set(scenes) != expected_scenes:
        raise ValueError("invalid NRO benchmark scenes")
    for name, scene in scenes.items():
        if not isinstance(scene, dict):
            raise ValueError(f"invalid NRO benchmark {name}")
        for key in ("warmups", "redraws", "bitmap_peak_bytes", "cache_clears"):
            if type(scene.get(key)) is not int or scene[key] < (0 if key == "cache_clears" else 1):
                raise ValueError(f"invalid {name}.{key}")
        samples = scene.get("samples_ns")
        if scene["warmups"] != 8 or scene["redraws"] != 100 or not isinstance(samples, list) or len(samples) != 100:
            raise ValueError(f"invalid {name} sample count")
        if any(type(sample) is not int or sample <= 0 for sample in samples):
            raise ValueError(f"invalid {name} CPU time")
        # Nearest-rank P95, with the median between the two central samples.
        for key, ns in (("median_ms", median(samples)), ("p95_ms", sorted(samples)[94])):
            value = scene.get(key)
            if type(value) is not float or not math.isfinite(value) or value <= 0 or value != ns / 1_000_000:
                raise ValueError(f"invalid {name}.{key}")


def main() -> int:
    directory = Path(sys.argv[1])
    font = Path(sys.argv[2])
    report: dict = {"schema_version": 1, "executables": {}, "metrics": {}}
    failed = False
    for name in ("backend", "nro", "overlay"):
        binary = directory / f"resource_{name}"
        command = [str(binary)] + ([str(font)] if name != "backend" else [])
        result = subprocess.run(command, text=True, capture_output=True, check=False)
        if result.stderr:
            print(result.stderr, file=sys.stderr, end="")
        if result.returncode:
            print(result.stdout, end="")
            failed = True
            continue
        metrics = json.loads(result.stdout)
        if (type(metrics.get("schema_version")) is not int or metrics["schema_version"] != 1 or
                type(metrics.get("failures")) is not int or metrics["failures"] != 0):
            raise ValueError(f"invalid {name} metrics")
        if name == "nro":
            # The v1 offline summary accepts only scalar metrics and five-element
            # shadow series. Preserve the full per-frame series in the same report.
            scenes = metrics.pop("benchmarks", {})
            validate_nro(metrics, scenes)
            report["nro_benchmarks"] = scenes
            for scene, values in scenes.items():
                for key in ("median_ms", "p95_ms", "bitmap_peak_bytes", "cache_clears", "redraws"):
                    metrics[f"{scene}_{key}"] = values[key]
        report["metrics"][name] = metrics
        report["executables"][name] = hashlib.sha256(binary.read_bytes()).hexdigest()
    if failed:
        return 1
    report["font_sha256"] = hashlib.sha256(font.read_bytes()).hexdigest()
    report["compilers"] = {
        name: subprocess.check_output([name, "--version"], text=True).splitlines()[0]
        for name in ("gcc", "g++")
    }
    path = directory / "runtime-resources.json"
    path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    restored = json.loads(path.read_text(encoding="utf-8"))
    if restored != report:
        raise ValueError("resource metrics failed JSON roundtrip")
    validate_nro(restored["metrics"]["nro"], restored["nro_benchmarks"])
    print("PASS: runtime resources: parsed cache, one-pass calendars, identical shadow pixels and linear text wrapping")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
