// SPDX-License-Identifier: GPL-3.0-or-later
#include "server.hpp"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include <httplib.h>

#include "api_dispatch.hpp"
#include "webui_assets.hpp"

namespace webui {

namespace {

bool readWhole(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

// Content type for the --static-dir fallback (embedded assets carry their own).
std::string contentTypeForPath(const std::string& path) {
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

}  // namespace

namespace {

void configureServer(httplib::Server& svr, Session& session,
                     const ServerOptions& opts) {
  svr.set_payload_max_length(64ull * 1024ull * 1024ull);

  // ---- JSON API ---------------------------------------------------------
  // All /api/* routes live in the transport-neutral dispatcher
  // (api_dispatch.cpp); the WASM bridge calls the same function.
  auto apiHandler = [&](const httplib::Request& req, httplib::Response& res) {
    ApiRequest areq;
    areq.method = req.method;
    const std::string& target = req.target;
    const std::size_t qpos = target.find('?');
    if (qpos == std::string::npos) {
      areq.path = target;
    } else {
      areq.path = target.substr(0, qpos);
      areq.query = target.substr(qpos + 1);
    }
    areq.body = req.body;

    ApiResponse ares;
    if (!dispatchApi(session, areq, ares)) {
      res.status = 404;
      res.set_content("{\"error\":\"not found\"}",
                      "application/json; charset=utf-8");
      return;
    }
    res.status = ares.status;
    res.set_content(ares.body, ares.contentType.c_str());
  };
  // Registered before the static catch-all so /api/* is never served from it.
  svr.Get(R"(/api/.*)", apiHandler);
  svr.Post(R"(/api/.*)", apiHandler);

  // ---- static files -----------------------------------------------------
  // Embedded assets always win; --static-dir is a fallback for extra files
  // (useful during development). Registered last so /api/* routes match first.
  const bool haveEmbedded = hasEmbeddedAssets();
  if (haveEmbedded || !opts.staticDir.empty()) {
    svr.Get(R"(/.*)", [&, haveEmbedded](const httplib::Request& req,
                                        httplib::Response& res) {
      std::string rel = req.path;
      if (rel.empty() || rel == "/")
        rel = "index.html";
      else if (rel.front() == '/')
        rel.erase(rel.begin());

      // A WebView can keep the previous bundle between launches; local assets
      // are cheap to re-read, so never let it serve a stale UI.
      res.set_header("Cache-Control", "no-store");

      if (haveEmbedded) {
        if (const EmbeddedAsset* asset = findEmbeddedAsset(rel)) {
          res.set_content(asset->bytes->data(), asset->bytes->size(),
                          asset->mime->c_str());
          return;
        }
      }
      if (!opts.staticDir.empty()) {
        std::string body;
        if (readWhole(opts.staticDir + "/" + rel, body)) {
          res.set_content(body, contentTypeForPath(rel).c_str());
          return;
        }
      }
      res.status = 404;
      res.set_content("Not found", "text/plain; charset=utf-8");
    });
  }

}

}  // namespace

struct ServerHandle::Impl {
  // `opts` must outlive `svr`: the route handlers capture a reference to it.
  ServerOptions opts;
  httplib::Server svr;
  std::thread thread;
  int actualPort = 0;
  std::atomic<bool> stopped{false};

  ~Impl() { stop(); }

  void stop() {
    if (stopped.exchange(true)) return;
    svr.stop();
    if (thread.joinable()) thread.join();
  }

  void wait() {
    if (thread.joinable()) thread.join();
  }
};

ServerHandle::ServerHandle(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}
ServerHandle::~ServerHandle() = default;
ServerHandle::ServerHandle(ServerHandle&&) noexcept = default;
ServerHandle& ServerHandle::operator=(ServerHandle&&) noexcept = default;

bool ServerHandle::valid() const noexcept {
  return impl_ != nullptr && impl_->actualPort > 0;
}

int ServerHandle::port() const noexcept {
  return impl_ != nullptr ? impl_->actualPort : 0;
}

void ServerHandle::stop() {
  if (impl_ != nullptr) impl_->stop();
}

void ServerHandle::wait() {
  if (impl_ != nullptr) impl_->wait();
}

ServerHandle startServer(Session& session, const ServerOptions& opts,
                         std::string& err) {
  auto impl = std::make_unique<ServerHandle::Impl>();
  impl->opts = opts;

  int port = -1;
  if (opts.port <= 0) {
    port = impl->svr.bind_to_any_port(opts.host);
    if (port < 0) {
      err = "не удалось занять " + opts.host + ":0";
      return {};
    }
  } else {
    if (!impl->svr.bind_to_port(opts.host, opts.port)) {
      err = "не удалось занять " + opts.host + ":" +
            std::to_string(opts.port);
      return {};
    }
    port = opts.port;
  }
  impl->actualPort = port;

  configureServer(impl->svr, session, impl->opts);
  impl->thread = std::thread([svr = &impl->svr] { svr->listen_after_bind(); });
  impl->svr.wait_until_ready();
  if (!impl->svr.is_running()) {
    err = "не удалось запустить сервер на " + opts.host + ":" +
          std::to_string(port);
    impl->stop();
    return {};
  }
  std::fprintf(stderr, "aerosol-inverse-solver-cpp-web: http://%s:%d\n",
               opts.host.c_str(), port);
  return ServerHandle(std::move(impl));
}

bool runServer(Session& session, const ServerOptions& opts, std::string& err) {
  ServerHandle handle = startServer(session, opts, err);
  if (!handle.valid()) return false;
  handle.wait();
  return true;
}

}  // namespace webui
