// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace webui {

// Directory containing the running executable (empty when unknown).
std::string executableDirectory(const char* argv0);

// Finds the UI assets (index.html, plotly/vue runtimes). Checks the executable
// directory, the macOS bundle's Contents/Resources and the current directory.
// `explicitDir` wins when non-empty.
std::string resolveStaticDir(const std::string& ui, const std::string& explicitDir,
                             const char* argv0);

// Builds the canonical local URL, e.g. http://127.0.0.1:8765/.
std::string makeUrl(const std::string& host, int port);

// Finder launches GUI bundles with the working directory set to "/", where
// result files cannot be created. Use the home directory instead. No-op on
// non-Apple platforms.
void fixWorkingDirectoryForGuiLaunch();

}  // namespace webui
