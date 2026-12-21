// SPDX-License-Identifier: GPL-3.0-or-later
// WASM bridge for the browser-only build: exposes the same JSON API as the
// HTTP server (api_dispatch.cpp) to JavaScript through Embind.

#include <emscripten/bind.h>

#include <cstdlib>
#include <memory>
#include <string>

#include "api_dispatch.hpp"
#include "session.hpp"

namespace {

std::unique_ptr<webui::Session>& slot() {
  static std::unique_ptr<webui::Session> s;
  return s;
}

webui::Session& session() {
  auto& s = slot();
  if (!s) s = std::make_unique<webui::Session>(true);
  return *s;
}

struct ApiResult {
  int status = 200;
  std::string contentType;
  std::string body;
};

// Sets the directory where the session persists its state (web-state.json).
// Must be called before the first API call; in the browser it points into the
// IDBFS mount (see wasm/persist.js). The Session is created lazily on the
// first call, which is what lets JS mount the filesystem first.
void setConfigDir(const std::string& dir) {
  setenv("CSOLVE_GUI_CONFIG", dir.c_str(), 1);
}

ApiResult call(const std::string& method, const std::string& path,
               const std::string& query, const std::string& body) {
  webui::ApiRequest req;
  req.method = method;
  req.path = path;
  req.query = query;
  req.body = body;

  webui::ApiResponse res;
  ApiResult out;
  if (!webui::dispatchApi(session(), req, res)) {
    out.status = 404;
    out.contentType = "application/json; charset=utf-8";
    out.body = "{\"error\":\"not found\"}";
    return out;
  }
  out.status = res.status;
  out.contentType = res.contentType;
  out.body = res.body;
  // There is no clean shutdown in the browser: write the state after
  // mutations so the JS side can flush the filesystem to IndexedDB
  // (Module.csolvePersistSync).
  if (method == "POST") session().saveStateNow();
  return out;
}

}  // namespace

EMSCRIPTEN_BINDINGS(csolve_web) {
  emscripten::value_object<ApiResult>("ApiResult")
      .field("status", &ApiResult::status)
      .field("contentType", &ApiResult::contentType)
      .field("body", &ApiResult::body);
  emscripten::function("setConfigDir", &setConfigDir);
  emscripten::function("call", &call);
}
