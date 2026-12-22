#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Captures the reference artifact set used to guard behavior across the
# core/UI refactoring (Phase 0 baseline). Runs the CLI demo scenario and a
# batch scenario into the output directory; compare two such directories with
# tools/compare_artifacts.sh.
#
# Usage:
#   tools/capture_artifacts.sh BINARY OUT_DIR [BATCH_FILE]
#
#   BINARY     path to aerosol-inverse-solver-cpp
#   OUT_DIR    directory to fill (created/recreated)
#   BATCH_FILE optional batch input (default: build/batch_demo.txt)

set -eu

if [ "$#" -lt 2 ]; then
  echo "usage: $0 BINARY OUT_DIR [BATCH_FILE]" >&2
  exit 2
fi

bin=$1
out=$2
batch=${3:-build/batch_demo.txt}

if [ ! -x "$bin" ] && [ ! -f "$bin" ]; then
  echo "error: binary not found: $bin" >&2
  exit 2
fi

rm -rf "$out"
mkdir -p "$out/cli" "$out/batch1" "$out/batch2"

# Single (demo) run: JSON + SVG + .docx report + console text.
"$bin" --out-dir "$out/cli" --json result.json --out result.svg --report report.docx \
  > "$out/cli/console.txt" 2> "$out/cli/console.err"

# Batch run at --jobs 1 and --jobs 4: the outputs must be identical apart from
# the output directory names (determinism invariant).
"$bin" --batch "$batch" --batch-out-dir "$out/batch1" --jobs 1 \
  > "$out/batch1/console.txt" 2>&1
"$bin" --batch "$batch" --batch-out-dir "$out/batch2" --jobs 4 \
  > "$out/batch2/console.txt" 2>&1

echo "captured artifacts in $out"