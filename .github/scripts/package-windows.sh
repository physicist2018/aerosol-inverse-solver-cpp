#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#
# Stage a self-contained Windows archive and prove that it starts without
# MSYS2 in PATH.
#
#   1. copy aerosol-inverse-solver-cpp.exe, aerosol-inverse-solver-cpp-gui.exe,
#      fonts/ and any --extra files; with --webui also
#      aerosol-inverse-solver-cpp-web.exe (and webui-vue/ when the assets were
#      staged to disk instead of embedded); with --webview also
#      aerosol-inverse-solver-cpp-webview.exe;
#   2. walk the PE import tables (objdump -p) of the staged binaries and copy
#      the transitive closure of non-system DLLs from the MinGW runtime;
#   3. fail loudly on any unresolved import (no silent empty copy, which is how
#      earlier archives ended up without their runtime DLLs);
#   4. run the staged CLI, web UI and WebView with PATH reduced to System32,
#      so a DLL that is only reachable through /mingw64/bin cannot mask a
#      missing file.
#
# Usage (inside an MSYS2 MINGW64 shell):
#   package-windows.sh --build <build-dir> --stage <stage-dir> \
#                      [--webui] [--webview] [--extra <file>]...
#
# Environment:
#   CSOLVE_DLL_DIRS  search dirs for runtime DLLs (default: /mingw64/bin)

set -eu

build_dir=
stage_dir=
extras=
webui=no
webview=no

while [ $# -gt 0 ]; do
  case "$1" in
    --build)
      [ $# -ge 2 ] || { echo 'error: --build needs a value' >&2; exit 2; }
      build_dir=$2
      shift 2
      ;;
    --stage)
      [ $# -ge 2 ] || { echo 'error: --stage needs a value' >&2; exit 2; }
      stage_dir=$2
      shift 2
      ;;
    --webui)
      webui=yes
      shift
      ;;
    --webview)
      webview=yes
      shift
      ;;
    --extra)
      [ $# -ge 2 ] || { echo 'error: --extra needs a value' >&2; exit 2; }
      extras="$extras $2"
      shift 2
      ;;
    -h|--help)
      sed -n '5,24p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *)
      echo "error: unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

if [ -z "$build_dir" ] || [ -z "$stage_dir" ]; then
  echo 'error: both --build and --stage are required' >&2
  exit 2
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for tool in objdump cygpath awk; do
  if ! command -v "$tool" > /dev/null 2>&1; then
    echo "error: required tool not found: $tool" >&2
    exit 1
  fi
done

queue="$work/queue"
seen="$work/seen"

lower() {
  printf '%s' "$1" | tr 'A-Z' 'a-z'
}

# index_dir <out-file> <dir>... — one "lowercase-name<TAB>path" line per file,
# so lookups cost a single awk run instead of rescanning the directory.
index_dir() {
  _out=$1
  shift
  : > "$_out"
  for _dir in "$@"; do
    [ -d "$_dir" ] || continue
    for _file in "$_dir"/*; do
      [ -f "$_file" ] || continue
      printf '%s\t%s\n' "$(lower "${_file##*/}")" "$_file" >> "$_out"
    done
  done
}

# lookup <index> <name> — prints the matching path (case-insensitive).
lookup() {
  awk -F '\t' -v want="$(lower "$2")" '$1 == want { print $2; exit }' "$1"
}

# Print the DLL names imported by a PE binary, one per line.
imports_of() {
  objdump -p "$1" 2>/dev/null |
    sed -n 's/^[[:space:]]*DLL Name:[[:space:]]*//p' |
    tr -d '\r'
}

# --- stage binaries ------------------------------------------------------

if [ ! -f "$build_dir/aerosol-inverse-solver-cpp.exe" ]; then
  echo "error: $build_dir/aerosol-inverse-solver-cpp.exe not found" >&2
  exit 1
fi

# aerosol-inverse-solver-cpp-gui.exe is optional: it exists only when the GUI was built.
mkdir -p "$stage_dir"
cp -f "$build_dir/aerosol-inverse-solver-cpp.exe" "$stage_dir/"
if [ -f "$build_dir/gui/aerosol-inverse-solver-cpp-gui.exe" ]; then
  cp -f "$build_dir/gui/aerosol-inverse-solver-cpp-gui.exe" "$stage_dir/"
fi
if [ -d "$build_dir/gui/fonts" ]; then
  cp -R "$build_dir/gui/fonts" "$stage_dir/"
fi
for extra in $extras; do
  [ -f "$extra" ] || { echo "error: --extra $extra not found" >&2; exit 1; }
  cp -f "$extra" "$stage_dir/"
done

if [ "$webui" = yes ]; then
  web_exe="$build_dir/webui/aerosol-inverse-solver-cpp-web.exe"
  [ -f "$web_exe" ] || { echo "error: --webui requested but $web_exe not found" >&2; exit 1; }
  cp -f "$web_exe" "$stage_dir/"
  asset_dir=webui-vue
  src="$build_dir/webui/$asset_dir"
  if [ -f "$src/index.html" ]; then
    # Assets staged on disk (CSOLVE_EMBED_WEBUI=OFF): ship the directory too.
    rm -rf "$stage_dir/$asset_dir"
    cp -R "$src" "$stage_dir/"
    [ -f "$stage_dir/$asset_dir/plotly.min.js" ] \
      || { echo "error: $stage_dir/$asset_dir/plotly.min.js not found" >&2; exit 1; }
    [ -f "$stage_dir/$asset_dir/vue.esm-browser.prod.js" ] \
      || { echo "error: $stage_dir/$asset_dir/vue.esm-browser.prod.js not found" >&2; exit 1; }
  else
    # Default build: assets are embedded in the executables, nothing to copy.
    echo '  web UI assets embedded in the executable; no webui-vue/ to stage'
  fi
fi

if [ "$webview" = yes ]; then
  webview_exe="$build_dir/webui/aerosol-inverse-solver-cpp-webview.exe"
  [ -f "$webview_exe" ] || { echo "error: --webview requested but $webview_exe not found" >&2; exit 1; }
  cp -f "$webview_exe" "$stage_dir/"
fi

# --- resolve the DLL closure --------------------------------------------

runtime_dirs=${CSOLVE_DLL_DIRS:-/mingw64/bin}
sys_root=$(cygpath -u "${SYSTEMROOT:-C:\\Windows}")
sys32="$sys_root/System32"

index_dir "$work/runtime.idx" $runtime_dirs
index_dir "$work/system.idx" "$sys32" "$sys_root"

: > "$queue"
: > "$seen"

for exe in "$stage_dir"/*.exe; do
  imports_of "$exe" >> "$queue"
done

echo 'resolving DLL dependencies:'
missing=
while :; do
  name=
  while IFS= read -r candidate; do
    if [ -n "$candidate" ] && ! grep -qxF "$candidate" "$seen"; then
      name=$candidate
      break
    fi
  done < "$queue"
  [ -n "$name" ] || break
  printf '%s\n' "$name" >> "$seen"

  if src=$(lookup "$work/runtime.idx" "$name") && [ -n "$src" ]; then
    cp -f "$src" "$stage_dir/"
    imports_of "$src" >> "$queue"
    printf '  + %s\n' "${src##*/}"
  elif [ -n "$(lookup "$work/system.idx" "$name")" ]; then
    printf '  = %s (system)\n' "$name"
  else
    printf '  ! %s (not found)\n' "$name"
    missing="$missing $name"
  fi
done

if [ -n "$missing" ]; then
  echo "error: unresolved DLL imports:$missing" >&2
  echo "       searched: $runtime_dirs" >&2
  exit 1
fi

# --- verify the result starts cleanly -----------------------------------

echo 'staged files:'
ls -l "$stage_dir"

echo 'verifying staged CLI with PATH restricted to System32:'
version_output=
version_output=$(cd "$stage_dir" && env PATH="$sys32" ./aerosol-inverse-solver-cpp.exe --version) || {
  echo 'error: staged aerosol-inverse-solver-cpp.exe failed to start (missing DLL or bad binary)' >&2
  exit 1
}
case "$version_output" in
  aerosol-inverse-solver-cpp*) printf '  %s\n' "$version_output" ;;
  *)
    echo "error: unexpected aerosol-inverse-solver-cpp.exe --version output: $version_output" >&2
    exit 1
    ;;
esac

if [ "$webui" = yes ]; then
  echo 'verifying staged web UI with PATH restricted to System32:'
  web_help=$(cd "$stage_dir" && env PATH="$sys32" ./aerosol-inverse-solver-cpp-web.exe --help) || {
    echo 'error: staged aerosol-inverse-solver-cpp-web.exe failed to start (missing DLL or bad binary)' >&2
    exit 1
  }
  case "$web_help" in
    *aerosol-inverse-solver-cpp-web*) echo '  ok' ;;
    *)
      echo "error: unexpected aerosol-inverse-solver-cpp-web.exe --help output: $web_help" >&2
      exit 1
      ;;
  esac
fi

if [ "$webview" = yes ]; then
  echo 'verifying staged WebView with PATH restricted to System32:'
  webview_help=$(cd "$stage_dir" && env PATH="$sys32" ./aerosol-inverse-solver-cpp-webview.exe --help) || {
    echo 'error: staged aerosol-inverse-solver-cpp-webview.exe failed to start (missing DLL or bad binary)' >&2
    exit 1
  }
  case "$webview_help" in
    *aerosol-inverse-solver-cpp-webview*) echo '  ok' ;;
    *)
      echo "error: unexpected aerosol-inverse-solver-cpp-webview.exe --help output: $webview_help" >&2
      exit 1
      ;;
  esac
fi

echo 'windows staging complete.'
