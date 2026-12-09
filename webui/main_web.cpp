// SPDX-License-Identifier: GPL-3.0-or-later
//
// csolve-web: single-user browser front-end for csolve. Serves the Plotly UI
// and a small JSON API over the same csolve_core engine as the desktop app.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "json_value.hpp"
#include "session.hpp"
#include "server.hpp"

namespace fs = std::filesystem;

namespace {

struct Options {
  std::string host = "127.0.0.1";
  int port = 8765;
  std::string ui = "vue";  // "vue" | "legacy"
  std::string staticDir;
  bool open = false;
  bool selftest = false;
};

std::string parentOf(const char* argv0) {
  if (argv0 == nullptr || *argv0 == '\0') return {};
  std::error_code ec;
  const fs::path p(argv0);
  if (!p.has_parent_path()) return {};
  return fs::absolute(p, ec).parent_path().string();
}

std::string resolveStatic(const Options& opts, const char* argv0) {
  if (!opts.staticDir.empty()) return opts.staticDir;
  std::vector<fs::path> bases;
  const std::string parent = parentOf(argv0);
  if (!parent.empty()) bases.emplace_back(parent);
  std::error_code ec;
  bases.push_back(fs::current_path(ec));
  std::vector<std::string> subs;
  if (opts.ui == "legacy")
    subs = {"webui", "webui/static", "static", "."};
  else
    subs = {"webui-vue", "webui-vue/static", "webui", "static", "."};
  for (const fs::path& base : bases) {
    for (const std::string& sub : subs) {
      const fs::path dir = base / sub;
      if (fs::exists(dir / "index.html", ec)) return dir.string();
    }
  }
  return {};
}

void openBrowser(const std::string& url) {
#if defined(_WIN32)
  std::system(("start \"\" \"" + url + "\"").c_str());
#elif defined(__APPLE__)
  std::system(("open \"" + url + "\" >/dev/null 2>&1 &").c_str());
#else
  std::system(("xdg-open \"" + url + "\" >/dev/null 2>&1 &").c_str());
#endif
}

int selfTest() {
  webui::Session session;
  std::string err;
  webui::Json flags = webui::Json::object();
  flags["demo"] = true;
  flags["batchMode"] = false;
  session.setFlags(flags, err);
  webui::Json patch = webui::Json::object();
  std::error_code ec;
  patch["outDir"] = fs::temp_directory_path(ec).string();
  session.patchArgs(patch, err);

  session.startRun(false, err);
  if (!err.empty()) {
    std::fprintf(stderr, "selftest: start failed: %s\n", err.c_str());
    return 1;
  }
  using namespace std::chrono_literals;
  for (int i = 0; i < 600; ++i) {
    std::this_thread::sleep_for(200ms);
    const webui::Json st = session.status();
    if (!st.boolOr("running", true)) break;
  }
  const webui::Json st = session.status();
  bool ok = st.boolOr("hasSingle", false) && st.strOr("error", "").empty();
  const webui::Json state = session.state();
  ok = ok && state.has("args") && state.has("measurement");
  std::string derr;
  const webui::Json dist = session.distribution(false, true, 20, derr);
  ok = ok && derr.empty() && dist.numOr("n", 0) > 0;
  const webui::Json mom = session.moments(derr);
  ok = ok && derr.empty() && mom.has("moments");
  std::printf("selftest: %s\n", ok ? "ok" : "FAILED");
  return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  Options opts;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--port" && i + 1 < argc)
      opts.port = std::atoi(argv[++i]);
    else if (a == "--host" && i + 1 < argc)
      opts.host = argv[++i];
    else if (a == "--static-dir" && i + 1 < argc)
      opts.staticDir = argv[++i];
    else if (a.rfind("--ui=", 0) == 0)
      opts.ui = a.substr(5);
    else if (a == "--ui" && i + 1 < argc)
      opts.ui = argv[++i];
    else if (a == "--open")
      opts.open = true;
    else if (a == "--selftest")
      opts.selftest = true;
    else if (a == "--help" || a == "-h") {
      std::printf(
          "aerosol-inverse-solver-cpp-web [--ui vue|legacy] [--host 127.0.0.1] [--port 8765]\n"
          "           [--static-dir DIR] [--open] [--selftest]\n");
      return 0;
    }
  }

  if (opts.selftest) return selfTest();

  if (opts.ui != "vue" && opts.ui != "legacy") {
    std::fprintf(stderr,
                 "aerosol-inverse-solver-cpp-web: unknown --ui '%s' (expected vue|legacy)\n",
                 opts.ui.c_str());
    return 2;
  }

  opts.staticDir = resolveStatic(opts, argc > 0 ? argv[0] : nullptr);
  std::fprintf(stderr, "ui: %s\n", opts.ui.c_str());
  if (opts.staticDir.empty())
    std::fprintf(stderr,
                 "warning: web UI assets not found; API only. Use --ui or --static-dir.\n");
  else
    std::fprintf(stderr, "static: %s\n", opts.staticDir.c_str());

  const std::string url =
      "http://" + opts.host + ":" + std::to_string(opts.port) + "/";
  if (opts.open) {
    std::thread([url] {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      openBrowser(url);
    }).detach();
  }

  webui::Session session;
  webui::ServerOptions so;
  so.host = opts.host;
  so.port = opts.port;
  so.staticDir = opts.staticDir;
  std::string err;
  if (!webui::runServer(session, so, err)) {
    std::fprintf(stderr, "aerosol-inverse-solver-cpp-web: %s\n", err.c_str());
    return 1;
  }
  return 0;
}
