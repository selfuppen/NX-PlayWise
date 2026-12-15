#!/usr/bin/env python3
from __future__ import annotations

import argparse
import gzip
from html.parser import HTMLParser
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "tools" / "ptc_frontend" / "lan"
DEFAULT_OUTPUT = ROOT / "build" / "generated" / "web" / "index.html.gz"
MAX_GZIP_BYTES = 512 * 1024
IMPORTS = re.compile(r'^import\s+\{[^{}]*\}\s+from\s+["\'][^"\']+["\'];[ \t]*\n', re.M)


class PageAudit(HTMLParser):
    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        if tag in {"link", "base", "iframe", "object", "embed"}:
            raise ValueError(f"unsupported HTML element <{tag}>")
        for name, value in attrs:
            if name.startswith("on") or name in {"src", "srcset", "href", "action", "formaction", "style"}:
                raise ValueError(f"unsupported HTML attribute {name}")
            if name == "type" and value == "module":
                raise ValueError("module scripts are not supported")


def render_page() -> bytes:
    page = (SOURCE / "index.html").read_text(encoding="utf-8")
    css = (SOURCE / "styles.css").read_text(encoding="utf-8").rstrip()
    scripts = []
    for filename in ("crypto.js", "i18n.js", "rules_preview.js", "landscape.js", "planner.js", "app.js"):
        source = (SOURCE / filename).read_text(encoding="utf-8")
        source = re.sub(r"^export\s+", "", IMPORTS.sub("", source), flags=re.M)
        if re.search(r"^\s*(?:import|export)\b|\bimport\s*\(", source, re.M) or "</script" in source.lower():
            raise ValueError(f"unsupported script syntax in {filename}")
        scripts.append(source.rstrip())
    for marker, tag, content in (("LAN_STYLE", "style", css), ("LAN_SCRIPT", "script", "\n\n".join(scripts))):
        placeholder = f"<!-- {marker} -->"
        if page.count(placeholder) != 1:
            raise ValueError(f"expected one {placeholder}")
        page = page.replace(placeholder, f"<{tag}>\n{content}\n</{tag}>")
    if re.search(r"https?://|\b(?:innerHTML|outerHTML|insertAdjacentHTML)\b|\bdocument\s*\.\s*write\b|"
                 r"\bcrypto\s*\.\s*subtle\b|\beval\s*\(|\bnew\s+Function\b|"
                 r"@import|\burl\s*\(|\x00", page, re.I):
        raise ValueError("LAN page contains an external URL or unsupported executable content")
    audit = PageAudit()
    audit.feed(page)
    audit.close()
    return page.encode("utf-8")


def build_bundle() -> tuple[bytes, bytes]:
    html = render_page()
    compressed = gzip.compress(html, mtime=0, compresslevel=9)
    if len(compressed) > MAX_GZIP_BYTES:
        raise ValueError(f"LAN page exceeds gzip budget: {len(compressed)} > {MAX_GZIP_BYTES}")
    return html, compressed


def main() -> int:
    parser = argparse.ArgumentParser(description="Build or check the deterministic PlayWise LAN page")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="gzip output path")
    parser.add_argument("--html-output", type=Path, help="optional uncompressed HTML output path")
    parser.add_argument("--check", action="store_true", help="compare existing outputs without writing")
    args = parser.parse_args()
    if args.html_output and args.output.resolve() == args.html_output.resolve():
        parser.error("gzip and HTML outputs must be different files")
    try:
        html, compressed = build_bundle()
        for path, content in ((args.output, compressed), (args.html_output, html)):
            if path is None:
                continue
            if args.check:
                if path.read_bytes() != content:
                    raise ValueError(f"{path} differs from the generated LAN page")
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"LAN page: {len(compressed)} / {MAX_GZIP_BYTES} bytes gzip")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
