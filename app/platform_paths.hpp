// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Platform-specific locations and file helpers shared by every front-end
// (desktop GUI, browser UI, WASM bridge). The per-user configuration
// directory is resolved here once; GUI-only paths (imgui.ini) build on it.

#include <cstddef>
#include <filesystem>
#include <string>

namespace csolve::app {

// Per-user configuration directory:
//   macOS  ~/Library/Application Support/csolve-gui
//   Windows %APPDATA%/csolve-gui
//   Linux  $XDG_CONFIG_HOME/csolve-gui or ~/.config/csolve-gui
// CSOLVE_GUI_CONFIG overrides it (useful for tests/portable installs; the
// WASM bridge points it at an IDBFS mount).
std::filesystem::path configDir();
// The workspace document written by every front-end (plan §3.7, JSON schema
// shared with the web API state).
std::filesystem::path workspaceJsonPath();
// Legacy key=value settings of pre-JSON builds (settings.ini). Read-only
// fallback for migration; new saves go to workspaceJsonPath().
std::filesystem::path settingsPath();

// UTF-8 <-> std::filesystem::path conversions (paths may contain non-ASCII
// characters on Windows).
std::string pathToUtf8(const std::filesystem::path& p);
std::filesystem::path pathFromUtf8(const std::string& s);

// Whole-file text I/O. `writeTextFile` writes through a temporary file and
// renames it, so a crash or disk-full cannot corrupt an existing document.
std::string readTextFile(const std::string& path);
void writeTextFile(const std::string& path, const std::string& text);

}  // namespace csolve::app