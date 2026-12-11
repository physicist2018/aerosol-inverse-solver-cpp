// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher.hpp"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace webui {

namespace fs = std::filesystem;

namespace {

std::vector<fs::path> candidateRoots(const char* argv0) {
  std::vector<fs::path> bases;
  std::error_code ec;
  if (argv0 != nullptr && *argv0 != '\0') {
    const fs::path exe = fs::absolute(fs::path(argv0), ec);
    if (!ec) {
      const fs::path dir = exe.parent_path();
      bases.push_back(dir);
      // macOS bundle layout: Foo.app/Contents/MacOS/foo -> Contents/Resources.
      if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents")
        bases.push_back(dir.parent_path() / "Resources");
      // Also tolerate a Resources directory next to the executable.
      bases.push_back(dir / ".." / "Resources");
    }
  }
  bases.push_back(fs::current_path(ec));
  return bases;
}

}  // namespace

std::string executableDirectory(const char* argv0) {
  if (argv0 == nullptr || *argv0 == '\0') return {};
  std::error_code ec;
  const fs::path p(argv0);
  if (!p.has_parent_path()) return {};
  return fs::absolute(p, ec).parent_path().string();
}

std::string resolveStaticDir(const std::string& ui, const std::string& explicitDir,
                             const char* argv0) {
  if (!explicitDir.empty()) return explicitDir;

  std::vector<std::string> subs;
  if (ui == "legacy")
    subs = {"webui", "webui/static", "static", "."};
  else
    subs = {"webui-vue", "webui-vue/static", "webui", "static", "."};

  std::error_code ec;
  for (const fs::path& base : candidateRoots(argv0)) {
    for (const std::string& sub : subs) {
      const fs::path dir = (base / sub).lexically_normal();
      if (fs::exists(dir / "index.html", ec)) return dir.string();
    }
  }
  return {};
}

std::string makeUrl(const std::string& host, int port) {
  return "http://" + host + ":" + std::to_string(port) + "/";
}

void fixWorkingDirectoryForGuiLaunch() {
#if defined(__APPLE__)
  std::error_code ec;
  const fs::path cwd = fs::current_path(ec);
  if (!ec && cwd == fs::path("/")) {
    if (const char* home = std::getenv("HOME");
        home != nullptr && *home != '\0')
      fs::current_path(home, ec);
  }
#endif
}

}  // namespace webui
