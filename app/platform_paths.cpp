// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/platform_paths.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace csolve::app {

namespace {

// Directory of the running executable; last-resort fallback for the
// configuration directory when no per-user location is available.
fs::path executableDir() {
#if defined(_WIN32)
  std::wstring buf(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n =
        GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0) return {};
    if (n < buf.size()) {
      buf.resize(n);
      return fs::path(buf).parent_path();
    }
    buf.resize(buf.size() * 2);
  }
#elif defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buf(size, '\0');
  if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
  buf.resize(size);
  std::error_code ec;
  const fs::path resolved = fs::canonical(fs::path(buf), ec);
  return (ec ? fs::path(buf) : resolved).parent_path();
#elif defined(__linux__)
  std::error_code ec;
  const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
  return ec ? fs::path{} : exe.parent_path();
#else
  return {};
#endif
}

#if defined(__APPLE__)
// Per-user configuration: the bundle itself may be read-only
// (Gatekeeper translocation) or installed system-wide.
fs::path appSupportDir() {
  if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0')
    return fs::path(home) / "Library" / "Application Support" / "csolve-gui";
  return {};
}
#endif

}  // namespace

std::string pathToUtf8(const fs::path& p) {
#if defined(__cpp_lib_char8_t)
  const auto u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
  return p.u8string();
#endif
}

fs::path pathFromUtf8(const std::string& s) {
#if defined(__cpp_lib_char8_t)
  return fs::path(
      std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#else
  return fs::path(s);
#endif
}

fs::path configDir() {
  if (const char* override = std::getenv("CSOLVE_GUI_CONFIG");
      override != nullptr && *override != '\0')
    return fs::path(override);
#if defined(__APPLE__)
  const fs::path support = appSupportDir();
  if (!support.empty()) return support;
#elif defined(_WIN32)
  if (const char* appdata = std::getenv("APPDATA");
      appdata != nullptr && *appdata != '\0')
    return fs::path(appdata) / "csolve-gui";
#elif defined(__linux__)
  if (const char* xdg = std::getenv("XDG_CONFIG_HOME");
      xdg != nullptr && *xdg != '\0')
    return fs::path(xdg) / "csolve-gui";
  if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0')
    return fs::path(home) / ".config" / "csolve-gui";
#endif
  // Portable fallback: keep the configuration next to the executable.
  const fs::path exe = executableDir();
  if (!exe.empty()) return exe;
  std::error_code ec;
  const fs::path cwd = fs::current_path(ec);
  return ec ? fs::path(".") : cwd;
}

fs::path workspaceJsonPath() { return configDir() / "workspace.json"; }

fs::path settingsPath() { return configDir() / "settings.ini"; }

std::string readTextFile(const std::string& path) {
  std::ifstream in(pathFromUtf8(path), std::ios::binary);
  if (!in) throw std::runtime_error("failed to open file: " + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void writeTextFile(const std::string& path, const std::string& text) {
  // Write to a temporary file and rename, so a crash or disk-full cannot
  // corrupt an existing document.
  const fs::path finalPath = pathFromUtf8(path);
  fs::path tmpPath = finalPath;
  tmpPath += ".tmp";
  std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("failed to open file for writing: " + path);
  out << text;
  out.close();
  if (!out) {
    std::error_code ec;
    fs::remove(tmpPath, ec);
    throw std::runtime_error("failed to write file: " + path);
  }
  std::error_code ec;
  fs::rename(tmpPath, finalPath, ec);
  if (ec) {
    std::error_code ecRemove;
    fs::remove(tmpPath, ecRemove);
    throw std::runtime_error("failed to replace file: " + path + ": " +
                             ec.message());
  }
}

}  // namespace csolve::app