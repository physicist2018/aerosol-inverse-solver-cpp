// SPDX-License-Identifier: GPL-3.0-or-later
//
// csolve-web: single-user browser front-end for csolve. Serves the Plotly UI
// and a small JSON API over the same csolve_core engine as the desktop app.

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "json_value.hpp"
#include "launcher.hpp"
#include "selftest.hpp"
#include "session.hpp"
#include "server.hpp"

namespace {

struct Options {
  std::string host = "127.0.0.1";
  int port = 8765;
  std::string ui = "vue";  // "vue" | "legacy"
  std::string staticDir;
  bool open = false;
  bool selftest = false;
};

std::string resolveStatic(const Options& opts, const char* argv0) {
  return webui::resolveStaticDir(opts.ui, opts.staticDir, argv0);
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

int selfTest() { return webui::runSessionSelfTest(); }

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

  const std::string url = webui::makeUrl(opts.host, opts.port);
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
