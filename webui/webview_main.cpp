// SPDX-License-Identifier: GPL-3.0-or-later
//
// csolve-webview: native desktop window (WKWebView / WebView2 / WebKitGTK)
// that displays the same Vue/Plotly UI served by csolve-web. The HTTP server
// runs in a background thread on a free loopback port.

#include <cstdio>
#include <cstdlib>
#include <string>

#include "launcher.hpp"
#include "selftest.hpp"
#include "server.hpp"
#include "session.hpp"
#include "webview_glue.hpp"

#if defined(_WIN32)
#include <stdlib.h>  // __argc / __argv for WinMain
#include <windows.h>
#endif

namespace {

struct Options {
  std::string host = "127.0.0.1";
  int port = 0;  // 0 = pick a free port
  std::string ui = "vue";
  std::string staticDir;
  bool selftest = false;
};

void printHelp() {
  std::printf(
      "aerosol-inverse-solver-cpp-webview [--ui vue|legacy] [--host 127.0.0.1]\n"
      "           [--port 0] [--static-dir DIR] [--selftest]\n");
}

std::string errorPage(const std::string& message) {
  return "<!doctype html><html><head><meta charset=\"utf-8\">"
         "<title>Aerosol Inverse Solver</title></head>"
         "<body style=\"font-family:system-ui,sans-serif;padding:2rem\">"
         "<h1>Aerosol Inverse Solver</h1>"
         "<p style=\"color:#b00020\">Не удалось запустить локальный сервер.</p>"
         "<pre style=\"white-space:pre-wrap\">" +
         message +
         "</pre></body></html>";
}

int run(int argc, char** argv) {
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
    else if (a == "--selftest")
      opts.selftest = true;
    else if (a == "--help" || a == "-h") {
      printHelp();
      return 0;
    }
  }

  if (opts.ui != "vue" && opts.ui != "legacy") {
    std::fprintf(stderr,
                 "aerosol-inverse-solver-cpp-webview: unknown --ui '%s' "
                 "(expected vue|legacy)\n",
                 opts.ui.c_str());
    return 2;
  }

  if (opts.selftest) return webui::runServerSelfTest();

  webui::fixWorkingDirectoryForGuiLaunch();

  const std::string staticDir =
      webui::resolveStaticDir(opts.ui, opts.staticDir, argc > 0 ? argv[0] : nullptr);
  if (staticDir.empty())
    std::fprintf(stderr,
                 "warning: web UI assets not found; API only. "
                 "Use --ui or --static-dir.\n");

  webui::Session session;
  webui::ServerOptions so;
  so.host = opts.host;
  so.port = opts.port;
  so.staticDir = staticDir;
  std::string err;
  webui::ServerHandle handle = webui::startServer(session, so, err);

  const std::string url = handle.valid() ? webui::makeUrl(opts.host, handle.port())
                                         : std::string();
  const std::string fallback = handle.valid() ? std::string() : errorPage(err);

  const int rc = webview_glue::run(handle.valid() ? url.c_str() : nullptr,
                                   fallback.empty() ? nullptr
                                                    : fallback.c_str());
  handle.stop();
  return rc;
}

}  // namespace

#if defined(_WIN32)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  return run(__argc, __argv);
}
#else
int main(int argc, char** argv) { return run(argc, argv); }
#endif
