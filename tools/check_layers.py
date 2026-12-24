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

  * `src/` and `include/csolve/<layer>/` own the model headers (core, data,
    render). Both spellings resolve to the same layer.
  * `app/`, `cli/`, `gui/`, `webui/`, `tests/` own their whole directories.

Additional rules (plan §6.3):
  * core must not include <filesystem>/<fstream>, plot/report/json headers;
  * core, data and render must not depend on app/cli/gui/webui headers;
  * app must not include ImGui/ImPlot/httplib/webview headers;
  * cli/gui/webui/tests may only reach into the include/csolve/ surface or
    into their own directory; bare `#include "foo.hpp"` resolving to src/
    is rejected (the front-end must spell the public layer prefix).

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
    "crc32.hpp", "depol.hpp", "design.hpp", "ensemble.hpp", "inverse.hpp",
    "kernels.hpp", "linalg.hpp", "measurement.hpp", "mixture.hpp",
    "monotone.hpp", "parallel.hpp", "pch.hpp", "prepare.hpp", "profile.hpp",
    "progress.hpp", "run_reporter.hpp", "service.hpp", "smoothing.hpp",
    "spectra.hpp", "spline.hpp", "stats.hpp", "strutil.hpp", "tables.hpp",
    "types.hpp",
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


def layer_for_header(name: str) -> str | None:
    """Layer that owns a header basename, or None when not a model header."""
    if name in CORE_HEADERS:
        return "core"
    if name in DATA_HEADERS:
        return "data"
    if name in RENDER_HEADERS:
        return "render"
    return None


def owner_of(path: Path) -> str | None:
    """Layer that owns a file path, or None when the file is not tracked.

    `include/csolve/<layer>/<name>.hpp` resolves to `<layer>`; the matching
    `src/<name>.hpp` resolves to the same layer.
    """
    try:
        rel = path.relative_to(ROOT).as_posix()
    except ValueError:
        return None
    if rel.startswith("include/csolve/"):
        parts = rel.split("/")
        # include/csolve/<layer>/...
        if len(parts) >= 3 and parts[2] in ("core", "data", "render", "app"):
            return parts[2]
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


def resolve_quoted(inc: str, layer: str) -> tuple[str | None, str]:
    """Return (layer, note) for a `#include "..."` directive.

    Resolves:
      * csolve/<layer>/<name>.hpp   -> the public shim, owned by <layer>;
      * <name>.hpp                 -> either a src/ model header, an app/
        layer-internal header (app/, cli/, gui/, webui/, tests/), or unknown.

    Layer-internal headers of the *same* layer as the includer are always
    fine and are reported as such — that's how webui/json_value.hpp is
    distinguished from the model header of the same name.
    """
    if inc.startswith("csolve/"):
        parts = inc.split("/")
        if len(parts) >= 3 and parts[1] in ("core", "data", "render", "app"):
            return parts[1], "csolve shim"
        return None, "csolve shim with unknown layer"
    bare = inc.rsplit("/", 1)[-1]
    layer_of_internal = layer_for_header(bare)
    # First-party internal header in the includer's own directory wins over
    # the same-named model header. (webui/json_value.hpp is local to webui
    # even though the data layer also has json_value.hpp.)
    for sub in ("app", "cli", "gui", "webui", "tests"):
        if (ROOT / sub / bare).exists():
            return sub, f"{sub}/ local header"
    if layer_of_internal is not None:
        return layer_of_internal, "src/ model header"
    return None, "unknown"


def scan_file(path: Path, layer: str) -> list[str]:
    problems = []
    text = path.read_text(encoding="utf-8", errors="replace")
    rel = path.relative_to(ROOT).as_posix()
    for lineno, line in enumerate(text.splitlines(), 1):
        m = INCLUDE_RE.match(line)
        if not m:
            continue
        delim, inc = m.group(1), m.group(2)
        # Hard bans first (they also cover system includes).
        for ban_layer, banned, note in EXTRA_BANS:
            if layer == ban_layer and (inc == banned[1:-1] or
                                       f"<{inc}>" == banned):
                problems.append(f"{rel}:{lineno}: includes {banned} - {note}")
        if delim == "<":
            continue
        inc_owner, _kind = resolve_quoted(inc, layer)
        if inc_owner is None:
            continue  # not a first-party header (or generated) - skip
        if inc_owner not in ALLOWED[layer]:
            problems.append(
                f"{rel}:{lineno}: includes \"{inc}\" owned by layer "
                f"'{inc_owner}', which '{layer}' must not depend on")
        # Front-end / tests must reach model headers through the csolve/
        # shim, not directly through src/<name>.hpp.
        if layer in {"cli", "gui", "webui", "tests"} and \
                inc_owner in {"core", "data", "render", "app"} and \
                not inc.startswith("csolve/"):
            problems.append(
                f"{rel}:{lineno}: includes \"{inc}\" via the src/ path; "
                f"front-end code must spell \"csolve/<layer>/{inc}\"")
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
