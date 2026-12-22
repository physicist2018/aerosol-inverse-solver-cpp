#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compares two artifact directories produced by the same CLI/demo runs
# (Phase 0 baseline of the core/UI refactoring). Text, JSON and SVG outputs
# must match exactly; timestamps and absolute output paths inside logs are
# normalized before the diff.
#
# Usage:
#   tools/compare_artifacts.sh BASELINE_DIR CURRENT_DIR [NAME_FILTER]
#
# NAME_FILTER is an optional filename pattern (e.g. "result.json") to compare
# a single artifact. Exits non-zero and prints the diffs on mismatch.

set -eu

if [ "$#" -lt 2 ]; then
  echo "usage: $0 BASELINE_DIR CURRENT_DIR [NAME_FILTER]" >&2
  exit 2
fi

base=$1
cur=$2
filter=${3:-}

if [ ! -d "$base" ] || [ ! -d "$cur" ]; then
  echo "error: both arguments must be existing directories" >&2
  exit 2
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Strips absolute run-specific paths and timestamps so two runs of the same
# scenario into different directories compare equal.
normalize() {
  sed -E \
    -e "s#$base#<OUT>#g" \
    -e "s#$cur#<OUT>#g" \
    -e 's#(Дата|date|Date)[: ]+[0-9]{4}-[0-9]{2}-[0-9]{2}[ T0-9:.]*#<DATE>#g' \
    -e 's#[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(\.[0-9]+)?(Z|[+-][0-9]{2}:[0-9]{2})?#<DATE>#g' \
    -e 's#(w:date|w:rsidR|w:rsidRPr|w:rsidDel|w:rsidP)="[^"]*"##g' \
    "$1"
}

status=0
found=0
for f in "$base"/*; do
  name=$(basename "$f")
  [ -f "$f" ] || continue
  if [ -n "$filter" ] && [ "$name" != "$filter" ]; then
    continue
  fi
  if [ ! -f "$cur/$name" ]; then
    echo "MISSING in current: $name"
    status=1
    continue
  fi
  found=$((found + 1))
  case "$name" in
    *.docx|*.odt)
      # OOXML/ODF zip containers embed build timestamps and absolute paths;
      # unpack and compare the normalized payloads instead of raw bytes.
      rm -rf "$tmp/da" "$tmp/db"
      mkdir -p "$tmp/da" "$tmp/db"
      unzip -qq -o "$f" -d "$tmp/da" 2>/dev/null || true
      unzip -qq -o "$cur/$name" -d "$tmp/db" 2>/dev/null || true
      (cd "$tmp/da" && find . -type f | sort) > "$tmp/fa"
      (cd "$tmp/db" && find . -type f | sort) > "$tmp/fb"
      diff -u "$tmp/fa" "$tmp/fb" > "$tmp/d" || {
        echo "DIFFERS (entry list): $name"; cat "$tmp/d"; status=1; }
      while IFS= read -r entry; do
        [ -f "$tmp/db/$entry" ] || continue
        normalize "$tmp/da/$entry" > "$tmp/a"
        normalize "$tmp/db/$entry" > "$tmp/b"
        diff -u "$tmp/a" "$tmp/b" > "$tmp/d" || {
          echo "DIFFERS: $name::$entry"; cat "$tmp/d"; status=1; }
      done < "$tmp/fa"
      ;;
    *.png|*.jpg|*.icns|*.ico)
      # Plain binary images: compare byte-for-byte.
      cmp -s "$f" "$cur/$name" || { echo "DIFFERS (binary): $name"; status=1; }
      ;;
    *.svg)
      # SVG embeds absolute paths/timestamps in <dc:date> and captions.
      normalize "$f" > "$tmp/a"
      normalize "$cur/$name" > "$tmp/b"
      diff -u "$tmp/a" "$tmp/b" > "$tmp/d" || { echo "DIFFERS: $name"; cat "$tmp/d"; status=1; }
      ;;
    *)
      normalize "$f" > "$tmp/a"
      normalize "$cur/$name" > "$tmp/b"
      diff -u "$tmp/a" "$tmp/b" > "$tmp/d" || { echo "DIFFERS: $name"; cat "$tmp/d"; status=1; }
      ;;
  esac
done

if [ -n "$filter" ] && [ "$found" -eq 0 ]; then
  echo "error: artifact '$filter' not found in $base" >&2
  exit 2
fi

if [ "$status" -eq 0 ]; then
  echo "OK: $found artifact(s) match between $base and $cur"
fi
exit "$status"