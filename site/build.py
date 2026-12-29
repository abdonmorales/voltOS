#!/usr/bin/env python3
"""Fill index.html.in with the values in site.json and write the site.

Usage: build.py [OUTPUT_DIR]   (default: out/site)

The product name, repository and release live in site.json; the logo is
logo.svg, and favicon.svg for browser tabs.  Change them there, not in the page.
"""
import html
import json
import pathlib
import re
import shutil
import sys

src = pathlib.Path(__file__).resolve().parent
out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "out/site")

values = json.loads((src / "site.json").read_text(encoding="utf-8"))


def fill(match):
    key = match.group(1)
    if key not in values:
        sys.exit(f"index.html.in uses {{{{{key}}}}}, which site.json lacks")
    return html.escape(values[key])


page = re.sub(r"\{\{(\w+)\}\}", fill,
              (src / "index.html.in").read_text(encoding="utf-8"))

out.mkdir(parents=True, exist_ok=True)
(out / "index.html").write_text(page, encoding="utf-8")
for name in ("logo.svg", "favicon.svg"):
    shutil.copy(src / name, out / name)
