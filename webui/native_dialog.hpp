// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>

namespace webui {

enum class FileKind { Batch, Measurement };

// Shows the platform open-file dialog. Returns the selected path or nullopt.
std::optional<std::string> openFileDialog(FileKind kind);

// Shows the platform save dialog and writes UTF-8 `text` to the selected path.
// Returns the path on success, nullopt on cancel or write failure.
std::optional<std::string> saveTextDialog(FileKind kind,
                                          const std::string& defaultName,
                                          const std::string& text);

}  // namespace webui
