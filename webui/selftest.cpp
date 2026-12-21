// SPDX-License-Identifier: GPL-3.0-or-later
#include "selftest.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include <httplib.h>

#include "json_value.hpp"
#include "server.hpp"
#include "session.hpp"
#include "webui_assets.hpp"

namespace webui {

namespace fs = std::filesystem;

int runSessionSelfTest() {
  Session session(false);
  std::string err;
  Json flags = Json::object();
  flags["demo"] = true;
  flags["batchMode"] = false;
  session.setFlags(flags, err);
  Json patch = Json::object();
  std::error_code ec;
  patch["outDir"] = fs::temp_directory_path(ec).string();
  session.patchArgs(patch, err);

  // Keep the smoke test bounded and deterministic regardless of saved settings
  // or default Args (which may favour heavier scans).
  Json demoArgs = Json::object();
  demoArgs["type"] = "agglomerate";
  demoArgs["nr0"] = 2;
  demoArgs["nr1"] = 2;
  demoArgs["ngamma"] = 1;
  demoArgs["best"] = 0.05;
  demoArgs["nrOut"] = 5;
  demoArgs["spectra"] = false;
  demoArgs["noPlot"] = true;
  session.patchArgs(demoArgs, err);

  session.startRun(false, err);
  if (!err.empty()) {
    std::fprintf(stderr, "selftest: start failed: %s\n", err.c_str());
    return 1;
  }
  using namespace std::chrono_literals;
  for (int i = 0; i < 600; ++i) {
    std::this_thread::sleep_for(200ms);
    const Json st = session.status();
    if (!st.boolOr("running", true)) break;
  }
  const Json st = session.status();
  bool ok = st.boolOr("hasSingle", false) && st.strOr("error", "").empty();
  ok = ok && st.numOr("threads", 0) >= 1.0;
  ok = ok && st.numOr("activeWorkers", -1) >= 0.0;
  const Json state = session.state();
  ok = ok && state.has("args") && state.has("measurement");
  std::string derr;
  const Json dist = session.distribution(false, true, 20, derr);
  ok = ok && derr.empty() && dist.numOr("n", 0) > 0;
  const Json mom = session.moments(derr);
  ok = ok && derr.empty() && mom.has("moments");
  std::printf("selftest: %s\n", ok ? "ok" : "FAILED");
  return ok ? 0 : 1;
}

int runServerSelfTest() {
  Session session(false);
  ServerOptions opts;
  opts.host = "127.0.0.1";
  opts.port = 0;

  std::string err;
  ServerHandle handle = startServer(session, opts, err);
  if (!handle.valid()) {
    std::fprintf(stderr, "selftest: server start failed: %s\n", err.c_str());
    return 1;
  }

  bool ok = true;
  {
    httplib::Client cli(opts.host, handle.port());
    cli.set_connection_timeout(5, 0);
    cli.set_read_timeout(5, 0);

    const auto health = cli.Get("/api/healthz");
    ok = ok && health && health->status == 200 &&
         health->body.find("\"ok\"") != std::string::npos;

    const auto state = cli.Get("/api/state");
    ok = ok && state && state->status == 200 &&
         state->body.find("\"args\"") != std::string::npos;

    // Dispatcher contract checks (api_dispatch.cpp): known routes, validation
    // errors and unknown paths.
    const auto about = cli.Get("/api/about");
    ok = ok && about && about->status == 200 &&
         about->body.find("\"title\"") != std::string::npos;

    const auto log = cli.Get("/api/log?since=0");
    ok = ok && log && log->status == 200 &&
         log->body.find("\"lines\"") != std::string::npos;

    const auto unknownApi = cli.Get("/api/no-such-route");
    ok = ok && unknownApi && unknownApi->status == 404;

    const auto badArgs = cli.Post("/api/args", "[1,2,3]", "application/json");
    ok = ok && badArgs && badArgs->status == 400 &&
         badArgs->body.find("\"error\"") != std::string::npos;

    const auto goodArgs =
        cli.Post("/api/args", "{\"nr0\":2}", "application/json");
    ok = ok && goodArgs && goodArgs->status == 200 &&
         goodArgs->body.find("\"args\"") != std::string::npos;

    if (hasEmbeddedAssets()) {
      const auto root = cli.Get("/");
      ok = ok && root && root->status == 200 &&
           root->body.find("<!doctype html") != std::string::npos;

      const auto app = cli.Get("/app.js");
      ok = ok && app && app->status == 200 &&
           !app->get_header_value("Content-Type").empty();

      const auto missing = cli.Get("/no-such-asset.xyz");
      ok = ok && missing && missing->status == 404;
    }
  }

  handle.stop();
  std::printf("selftest: %s\n", ok ? "ok" : "FAILED");
  return ok ? 0 : 1;
}

}  // namespace webui
