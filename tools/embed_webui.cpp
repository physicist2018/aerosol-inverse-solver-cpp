// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// Build-time generator: packs the Vue web UI sources (and the vendored Plotly /
// Vue runtimes) into base64 chunks that are compiled into the binary, so both
// csolve-web and csolve-webview work without a webui-vue/ directory next to the
// executable. No external dependencies.
//
// The base64 payload is split into fixed-size chunks so no single C++ string
// literal exceeds the 65535-character limit imposed by MSVC. The consumer
// (webui/webui_assets.cpp) decodes and caches the chunks on first use.
//
// Usage:
//   csolve_embed_webui --root <webui/vue> --out <generated/embedded_webui_data.hpp>
//                      [--extra <url-path>=<file> ...]
//
// --extra adds a file that does not live under --root (e.g. the Plotly and Vue
// runtimes downloaded at configure time). Assets found under --root win over an
// --extra entry with the same URL path.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kChunkSize = 12000;  // multiple of 4; MSVC-safe

bool readFile(const fs::path& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

std::string mimeFor(const std::string& path) {
  const std::size_t dot = path.find_last_of('.');
  std::string ext;
  if (dot != std::string::npos) {
    ext = path.substr(dot + 1);
    for (char& c : ext)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (ext == "html" || ext == "htm") return "text/html; charset=utf-8";
  if (ext == "js" || ext == "mjs") return "text/javascript; charset=utf-8";
  if (ext == "css") return "text/css; charset=utf-8";
  if (ext == "json" || ext == "map") return "application/json; charset=utf-8";
  if (ext == "svg") return "image/svg+xml";
  if (ext == "png") return "image/png";
  if (ext == "ico") return "image/x-icon";
  if (ext == "wasm") return "application/wasm";
  if (ext == "txt") return "text/plain; charset=utf-8";
  return "application/octet-stream";
}

std::string base64Encode(std::string_view in) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((in.size() + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 3 <= in.size()) {
    const std::uint32_t n = (static_cast<std::uint8_t>(in[i]) << 16) |
                            (static_cast<std::uint8_t>(in[i + 1]) << 8) |
                            static_cast<std::uint8_t>(in[i + 2]);
    out.push_back(kAlphabet[(n >> 18) & 0x3F]);
    out.push_back(kAlphabet[(n >> 12) & 0x3F]);
    out.push_back(kAlphabet[(n >> 6) & 0x3F]);
    out.push_back(kAlphabet[n & 0x3F]);
    i += 3;
  }
  const std::size_t rem = in.size() - i;
  if (rem == 1) {
    const std::uint32_t n = static_cast<std::uint8_t>(in[i]) << 16;
    out.push_back(kAlphabet[(n >> 18) & 0x3F]);
    out.push_back(kAlphabet[(n >> 12) & 0x3F]);
    out.push_back('=');
    out.push_back('=');
  } else if (rem == 2) {
    const std::uint32_t n = (static_cast<std::uint8_t>(in[i]) << 16) |
                            (static_cast<std::uint8_t>(in[i + 1]) << 8);
    out.push_back(kAlphabet[(n >> 18) & 0x3F]);
    out.push_back(kAlphabet[(n >> 12) & 0x3F]);
    out.push_back(kAlphabet[(n >> 6) & 0x3F]);
    out.push_back('=');
  }
  return out;
}

// base64 text only uses the A-Z a-z 0-9 + / = alphabet, none of which need
// escaping in a C++ string literal, but paths still go through this helper.
std::string cppString(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 2);
  out.push_back('"');
  for (char c : s) {
    if (c == '"' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  out.push_back('"');
  return out;
}

int usage() {
  std::cerr
      << "usage: csolve_embed_webui --root DIR --out FILE "
         "[--extra url-path=FILE ...]\n";
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
  fs::path out;
  std::vector<std::pair<std::string, fs::path>> extras;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--root" && i + 1 < argc) {
      root = argv[++i];
    } else if (a == "--out" && i + 1 < argc) {
      out = argv[++i];
    } else if (a == "--extra" && i + 1 < argc) {
      const std::string spec = argv[++i];
      const std::size_t eq = spec.find('=');
      if (eq == std::string::npos) {
        std::cerr << "csolve_embed_webui: --extra expects url-path=FILE, got: "
                  << spec << "\n";
        return usage();
      }
      extras.emplace_back(spec.substr(0, eq), fs::path(spec.substr(eq + 1)));
    } else {
      std::cerr << "csolve_embed_webui: unknown argument: " << a << "\n";
      return usage();
    }
  }

  if (root.empty() || out.empty()) return usage();

  std::error_code ec;
  if (!fs::is_directory(root, ec)) {
    std::cerr << "csolve_embed_webui: --root is not a directory: " << root
              << "\n";
    return 1;
  }

  // URL path -> file contents. A std::map keeps the generated table sorted and
  // reproducible across builds.
  std::map<std::string, std::string> files;
  for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
    if (ec) break;
    if (!entry.is_regular_file()) continue;
    const std::string name = entry.path().filename().string();
    if (name.empty() || name.front() == '.' || name == "package.json") continue;

    std::string rel = fs::relative(entry.path(), root, ec).generic_string();
    if (ec) {
      ec.clear();
      continue;
    }
    std::string data;
    if (!readFile(entry.path(), data)) {
      std::cerr << "csolve_embed_webui: cannot read " << entry.path() << "\n";
      return 1;
    }
    files[rel] = std::move(data);
  }

  for (const auto& [url, path] : extras) {
    std::string data;
    if (!readFile(path, data)) {
      std::cerr << "csolve_embed_webui: warning: --extra file missing, "
                   "skipping: "
                << path << "\n";
      continue;
    }
    files.emplace(url, std::move(data));  // --root asset wins on conflict
  }

  std::vector<std::pair<std::string, std::size_t>> chunks;  // literal, size
  std::vector<std::string> assets;                          // table entries
  for (const auto& [rel, data] : files) {
    const std::string b64 = base64Encode(data);
    const std::size_t firstChunk = chunks.size();
    std::size_t chunkCount = 0;
    for (std::size_t off = 0; off < b64.size(); off += kChunkSize) {
      const std::size_t n = std::min(kChunkSize, b64.size() - off);
      chunks.emplace_back(cppString(std::string_view(b64).substr(off, n)), n);
      ++chunkCount;
    }
    assets.push_back("  {" + cppString(rel) + ", " + cppString(mimeFor(rel)) +
                     ", " + std::to_string(firstChunk) + ", " +
                     std::to_string(chunkCount) + "},");
  }

  std::ofstream o(out, std::ios::binary);
  if (!o) {
    std::cerr << "csolve_embed_webui: cannot write " << out << "\n";
    return 1;
  }

  o << "// Generated by tools/embed_webui.cpp. Do not edit by hand.\n"
    << "#pragma once\n\n"
    << "#include <array>\n"
    << "#include <cstddef>\n\n"
    << "namespace webui::embedded_detail {\n\n"
    << "struct Chunk {\n"
    << "  const char* data;\n"
    << "  std::size_t size;\n"
    << "};\n\n"
    << "struct Asset {\n"
    << "  const char* path;\n"
    << "  const char* mime;\n"
    << "  std::size_t firstChunk;\n"
    << "  std::size_t chunkCount;\n"
    << "};\n\n"
    << "inline constexpr std::array<Chunk, " << chunks.size()
    << "> kChunks = {{\n";
  for (const auto& [literal, size] : chunks)
    o << "  {" << literal << ", " << size << "},\n";
  o << "}};\n\n"
    << "inline constexpr std::array<Asset, " << assets.size()
    << "> kAssets = {{\n";
  for (const std::string& line : assets) o << line << "\n";
  o << "}};\n\n"
    << "}  // namespace webui::embedded_detail\n";

  return o ? 0 : 1;
  } catch (const std::exception& e) {
    std::cerr << "csolve_embed_webui: " << e.what() << "\n";
    return 1;
  }
}
