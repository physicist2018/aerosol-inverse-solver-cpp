// SPDX-License-Identifier: GPL-3.0-or-later
#include "webui_assets.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#if defined(CSOLVE_EMBED_WEBUI) && CSOLVE_EMBED_WEBUI
#include "embedded_webui_data.hpp"
#endif

namespace webui {

#if defined(CSOLVE_EMBED_WEBUI) && CSOLVE_EMBED_WEBUI

namespace {

int base64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

// Decodes one base64 chunk. Padding ('=') is ignored; each chunk is a whole
// number of 4-character groups, so decoding them independently is safe.
std::string decodeChunk(std::string_view in) {
  std::string out;
  out.reserve((in.size() / 4) * 3);
  std::uint32_t buf = 0;
  int bits = 0;
  for (char c : in) {
    if (c == '=') break;
    const int v = base64Value(c);
    if (v < 0) throw std::runtime_error("embedded webui: invalid base64");
    buf = (buf << 6) | static_cast<std::uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<char>((buf >> bits) & 0xFF));
    }
  }
  return out;
}

struct CachedAsset {
  EmbeddedAsset view;
  std::string bytes;
  std::string mime;
};

std::mutex& cacheMutex() {
  static std::mutex mutex;
  return mutex;
}

std::vector<std::unique_ptr<CachedAsset>>& cache() {
  static std::vector<std::unique_ptr<CachedAsset>> entries(
      embedded_detail::kAssets.size());
  return entries;
}

std::size_t indexOf(std::string_view path) {
  const auto& assets = embedded_detail::kAssets;
  for (std::size_t i = 0; i < assets.size(); ++i)
    if (std::string_view(assets[i].path) == path) return i;
  return assets.size();
}

const CachedAsset* load(std::size_t index) {
  const auto& assets = embedded_detail::kAssets;
  std::lock_guard<std::mutex> lock(cacheMutex());
  std::unique_ptr<CachedAsset>& slot = cache()[index];
  if (!slot) {
    auto asset = std::make_unique<CachedAsset>();
    asset->mime = assets[index].mime;
    for (std::size_t i = 0; i < assets[index].chunkCount; ++i) {
      const embedded_detail::Chunk& chunk =
          embedded_detail::kChunks[assets[index].firstChunk + i];
      asset->bytes += decodeChunk(std::string_view(chunk.data, chunk.size));
    }
    asset->view.bytes = &asset->bytes;
    asset->view.mime = &asset->mime;
    slot = std::move(asset);
  }
  return slot.get();
}

}  // namespace

bool hasEmbeddedAssets() { return !embedded_detail::kAssets.empty(); }

const EmbeddedAsset* findEmbeddedAsset(std::string_view path) {
  if (!path.empty() && path.front() == '/') path.remove_prefix(1);
  const std::size_t index = indexOf(path);
  if (index >= embedded_detail::kAssets.size()) return nullptr;
  return &load(index)->view;
}

#else  // !CSOLVE_EMBED_WEBUI

bool hasEmbeddedAssets() { return false; }

const EmbeddedAsset* findEmbeddedAsset(std::string_view) { return nullptr; }

#endif

}  // namespace webui
