// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace webui {

// A file compiled into the binary by tools/embed_webui.cpp. Both pointers are
// stable for the lifetime of the process (decoded and cached lazily).
struct EmbeddedAsset {
  const std::string* bytes = nullptr;
  const std::string* mime = nullptr;
};

// True when the build embedded the web UI assets (CSOLVE_EMBED_WEBUI=ON).
bool hasEmbeddedAssets();

// Looks up an asset by its URL path relative to the UI root, e.g. "index.html",
// "app.js" or "components/LogPanel.js". A leading '/' is ignored. Returns
// nullptr when the asset is not embedded.
const EmbeddedAsset* findEmbeddedAsset(std::string_view path);

}  // namespace webui
