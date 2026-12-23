#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
"""Enforces the layer boundaries of the refactored codebase (plan §6.3).

Layers, in dependency order:

    core  -> (nothing)
    data  -> core
    render-> core
    app   -> core, data, render
    cli   -> app
    gui   -> app          (view layer; sees the public app API)
    webui -> app          (view layer; sees the public app API)

For every source file of a layer the script scans its `#include "..."` lines
and checks that every quoted header is public to that layer. A header is
public to a layer when it is owned by a layer the layer may depend on (its
own headers are always fine). Layer membership is decided by directory:
`src/` headers are split into core/data/render by file, `app/`, `cli/`,
`gui/`, `webui/` own their whole directories.

Additional rules (plan §6.3):
  * core must not include <filesystem>/<fstream>, plot/report/json headers;
  * core, data and render must not depend on app/gui/webui headers;
  * app must not include ImGui/ImPlot/httplib/webview headers;
  * gui/webui must not reach into src/ internals other than through the
    public model headers their layer allows (enforced by the ownership map).

Run from the repository root (or anywhere; paths are derived from this file):

    python3 tools/check_layers.py

Exit code 0 when the layering holds, 1 with a report otherwise.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# --- header ownership -----------------------------------------------------
# Headers in src/ that belong to the core model (no I/O, no rendering).
CORE_HEADERS = {
    "args.hpp", "basis.hpp", "batch.hpp", "common.hpp", "console.hpp",
    "depol.hpp", "design.hpp", "ensemble.hpp", "inverse.hpp", "kernels.hpp",
    "linalg.hpp", "measurement.hpp", "mixture.hpp", "monotone.hpp",
    "parallel.hpp", "prepare.hpp", "profile.hpp", "progress.hpp",
    "run_reporter.hpp", "service.hpp", "smoothing.hpp", "spline.hpp",
    "stats.hpp", "tables.hpp", "types.hpp",
    # batch_thin/batch_lidar/batch_metrics are batch domain math (core);
    # batch_write is the text-format writer (data).
    "batch_thin.hpp", "batch_lidar.hpp", "batch_metrics.hpp",
}
DATA_HEADERS = {
    "batch_io.hpp", "batch_write.hpp", "embedded.hpp", "embedded_detail.hpp",
    "json.hpp", "json_value.hpp",
}
RENDER_HEADERS = {
    "batch_report.hpp", "plot.hpp", "plot_internal.hpp", "report.hpp",
    "report_doc.hpp",
}


def owner_of(path: Path) -> str | None:
    """Layer that owns a file path, or None when the file is not tracked."""
    rel = path.as_posix()
    if not path.is_absolute():
        rel = path.as_posix()
    else:
        try:
            rel = path.relative_to(ROOT).as_posix()
        except ValueError:
            return None
    if rel.startswith("src/"):
        name = path.name
        if name in CORE_HEADERS:
            return "core"
        if name in DATA_HEADERS:
            return "data"
        if name in RENDER_HEADERS:
            return "render"
        return None
    for prefix, layer in (("app/", "app"), ("cli/", "cli"),
                          ("gui/", "gui"), ("webui/", "webui"),
                          ("tests/", "tests")):
        if rel.startswith(prefix):
            return layer
    return None


# layer -> layers it may include headers from (plus its own)
ALLOWED = {
    "core": {"core"},
    "data": {"core", "data"},
    "render": {"core", "render"},
    "app": {"core", "data", "render", "app"},
    "cli": {"core", "data", "render", "app", "cli"},
    "gui": {"core", "data", "render", "app", "gui"},
    "webui": {"core", "data", "render", "app", "webui"},
    # tests deliberately reach into every layer, incl. gui/settings.cpp's
    # settings format (the legacy key=value migration is pinned there).
    "tests": {"core", "data", "render", "app", "cli", "gui", "webui",
              "tests"},
}

# Additional hard bans: (layer, forbidden include name or <header>, note)
EXTRA_BANS = [
    ("core", "<filesystem>", "core must stay filesystem-free"),
    ("core", "<fstream>", "core must stay filesystem-free"),
    ("core", "json.hpp", "core must not parse/write JSON"),
    ("core", "plot.hpp", "core must not render"),
    ("core", "plot_internal.hpp", "core must not render"),
    ("core", "report.hpp", "core must not render"),
    ("core", "report_doc.hpp", "core must not render"),
    ("core", "embedded.hpp", "core must not know the embedded table blob"),
    ("app", "<imgui.h>", "app must stay UI-framework free"),
    ("app", "<implot.h>", "app must stay UI-framework free"),
    ("app", "<httplib.h>", "app must stay UI-framework free"),
    ("app", "<webview.h>", "app must stay UI-framework free"),
]

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+([<"])([^>"]+)[>"]')


def scan_file(path: Path, layer: str) -> list[str]:
    problems = []
    text = path.read_text(encoding="utf-8", errors="replace")
    rel = path.relative_to(ROOT).as_posix()
    for lineno, line in enumerate(text.splitlines(), 1):
        m = INCLUDE_RE.match(line)
        if not m:
            continue
        delim, inc = m.group(1), m.group(2)
        bare = inc.rsplit("/", 1)[-1]
        # Hard bans first (they also cover system includes).
        for ban_layer, banned, note in EXTRA_BANS:
            if layer == ban_layer and (inc == banned[1:-1] or
                                       f"<{inc}>" == banned):
                problems.append(f"{rel}:{lineno}: includes {banned} - {note}")
        if delim == "<":
            continue
        # Quoted include: must resolve to a header owned by an allowed layer.
        inc_owner = None
        if "/" not in inc:
            inc_owner = owner_of(Path("src") / inc)
            if inc_owner is None:
                for sub in ("app", "cli", "gui", "webui", "tests"):
                    if (ROOT / sub / inc).exists():
                        inc_owner = sub
                        break
        if inc_owner is None:
            continue  # not a first-party header (or generated) - skip
        if inc_owner not in ALLOWED[layer]:
            problems.append(
                f"{rel}:{lineno}: includes \"{inc}\" owned by layer "
                f"'{inc_owner}', which '{layer}' must not depend on")
    return problems


def main() -> int:
    problems: list[str] = []
    scanned = 0
    for layer in ALLOWED:
        dirs = {"core": ["src"], "data": ["src"], "render": ["src"],
                "app": ["app"], "cli": ["cli"], "gui": ["gui"],
                "webui": ["webui"], "tests": ["tests"]}[layer]
        for d in dirs:
            base = ROOT / d
            if not base.is_dir():
                continue
            for path in sorted(base.rglob("*")):
                if path.suffix not in (".hpp", ".h", ".cpp", ".cc", ".mm"):
                    continue
                if owner_of(path) != layer:
                    continue
                scanned += 1
                problems.extend(scan_file(path, layer))
    if problems:
        print(f"check_layers: {len(problems)} violation(s) found:")
        for p in problems:
            print("  " + p)
        return 1
    print(f"check_layers: ok ({scanned} files scanned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())