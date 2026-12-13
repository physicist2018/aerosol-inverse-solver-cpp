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

#include "json_value.hpp"
#include "webui_assets.hpp"

namespace webui {

namespace {

void sendJson(httplib::Response& res, const Json& j, int status = 200) {
  res.status = status;
  res.set_content(j.dump(-1), "application/json; charset=utf-8");
}

void sendError(httplib::Response& res, const std::string& msg, int status = 400) {
  Json o = Json::object();
  o["error"] = msg;
  sendJson(res, o, status);
}

bool queryBool(const httplib::Request& req, const char* key, bool def) {
  if (!req.has_param(key)) return def;
  const std::string v = req.get_param_value(key);
  return v == "1" || v == "true" || v == "on" || v == "yes";
}

int queryInt(const httplib::Request& req, const char* key, int def) {
  if (!req.has_param(key)) return def;
  try {
    return std::stoi(req.get_param_value(key));
  } catch (...) {
    return def;
  }
}

Json parseBodyOrThrow(const std::string& body) { return Json::parse(body); }

std::string pathParam(const httplib::Request& req) {
  if (req.has_param("path")) return req.get_param_value("path");
  if (!req.body.empty()) {
    try {
      const Json b = Json::parse(req.body);
      if (b.isObject()) return b.strOr("path", "");
    } catch (...) {
    }
  }
  return {};
}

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

  // ---- state ------------------------------------------------------------
  svr.Get("/api/state", [&](const httplib::Request&, httplib::Response& res) {
    sendJson(res, session.state());
  });
  svr.Post("/api/args", [&](const httplib::Request& req,
                            httplib::Response& res) {
    try {
      const Json body = parseBodyOrThrow(req.body);
      if (!body.isObject()) {
        sendError(res, "Ожидался JSON-объект аргументов");
        return;
      }
      std::string e;
      session.patchArgs(body, e);
      if (!e.empty()) {
        sendError(res, e);
        return;
      }
      sendJson(res, session.state());
    } catch (const std::exception& ex) {
      sendError(res, ex.what());
    }
  });
  svr.Post("/api/measurement", [&](const httplib::Request& req,
                                   httplib::Response& res) {
    try {
      const Json body = parseBodyOrThrow(req.body);
      std::string e;
      session.setMeasurement(body, e);
      if (!e.empty()) {
        sendError(res, e);
        return;
      }
      sendJson(res, session.state());
    } catch (const std::exception& ex) {
      sendError(res, ex.what());
    }
  });
  svr.Post("/api/measurement/parse", [&](const httplib::Request& req,
                                         httplib::Response& res) {
    std::string e;
    session.parseMeasurementText(req.body, "веб-редактор JSON", e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, session.state());
  });
  svr.Get("/api/measurement/json", [&](const httplib::Request&,
                                       httplib::Response& res) {
    Json o = Json::object();
    o["text"] = session.measurementText();
    sendJson(res, o);
  });
  svr.Post("/api/batch", [&](const httplib::Request& req,
                             httplib::Response& res) {
    try {
      const Json body = parseBodyOrThrow(req.body);
      std::string e;
      session.setBatch(body, e);
      if (!e.empty()) {
        sendError(res, e);
        return;
      }
      sendJson(res, session.state());
    } catch (const std::exception& ex) {
      sendError(res, ex.what());
    }
  });
  svr.Post("/api/batch/parse", [&](const httplib::Request& req,
                                   httplib::Response& res) {
    std::string e;
    session.parseBatchText(req.body, "веб-редактор batch", e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, session.state());
  });
  svr.Get("/api/batch/text", [&](const httplib::Request&,
                                 httplib::Response& res) {
    Json o = Json::object();
    o["text"] = session.batchTextOut();
    sendJson(res, o);
  });
  svr.Post("/api/flags", [&](const httplib::Request& req,
                             httplib::Response& res) {
    try {
      const Json body = parseBodyOrThrow(req.body);
      std::string e;
      session.setFlags(body, e);
      if (!e.empty()) {
        sendError(res, e);
        return;
      }
      sendJson(res, session.state());
    } catch (const std::exception& ex) {
      sendError(res, ex.what());
    }
  });
  auto fileOp = [&](auto fn) {
    return [&, fn](const httplib::Request& req, httplib::Response& res) {
      const std::string path = pathParam(req);
      if (path.empty()) {
        sendError(res, "Не указан путь");
        return;
      }
      std::string e;
      fn(path, e);
      if (!e.empty()) {
        sendError(res, e);
        return;
      }
      sendJson(res, session.state());
    };
  };
  svr.Post("/api/load/measurement",
           fileOp([&](const std::string& p, std::string& e) {
             session.loadMeasurementFile(p, e);
           }));
  svr.Post("/api/save/measurement",
           fileOp([&](const std::string& p, std::string& e) {
             session.saveMeasurementFile(p, e);
           }));
  svr.Post("/api/load/batch",
           fileOp([&](const std::string& p, std::string& e) {
             session.loadBatchFile(p, e);
           }));
  svr.Post("/api/save/batch",
           fileOp([&](const std::string& p, std::string& e) {
             session.saveBatchFile(p, e);
           }));

  // ---- run --------------------------------------------------------------
  svr.Post("/api/run", [&](const httplib::Request& req,
                           httplib::Response& res) {
    bool batch = req.has_param("mode")
                     ? req.get_param_value("mode") == "batch"
                     : false;
    if (!req.has_param("mode") && !req.body.empty()) {
      try {
        const Json b = Json::parse(req.body);
        if (b.isObject()) batch = b.boolOr("batch", batch);
      } catch (...) {
      }
    }
    std::string e;
    session.startRun(batch, e);
    if (!e.empty()) {
      sendError(res, e, 409);
      return;
    }
    sendJson(res, session.status());
  });
  svr.Post("/api/cancel", [&](const httplib::Request&, httplib::Response& res) {
    session.cancel();
    Json o = Json::object();
    o["ok"] = true;
    sendJson(res, o);
  });
  svr.Get("/api/status", [&](const httplib::Request&, httplib::Response& res) {
    sendJson(res, session.status());
  });
  svr.Get("/api/log", [&](const httplib::Request& req, httplib::Response& res) {
    std::size_t since = 0;
    if (req.has_param("since")) {
      try {
        since = static_cast<std::size_t>(
            std::stoull(req.get_param_value("since")));
      } catch (...) {
        since = 0;
      }
    }
    sendJson(res, session.log(since));
  });
  svr.Post("/api/log/clear", [&](const httplib::Request&,
                                  httplib::Response& res) {
    session.clearLog();
    Json o = Json::object();
    o["ok"] = true;
    sendJson(res, o);
  });

  // ---- single-run result views -----------------------------------------
  auto resultView = [&](auto fn) {
    return [&, fn](const httplib::Request& req, httplib::Response& res) {
      std::string e;
      Json j = fn(req, e);
      if (!e.empty()) {
        sendError(res, e, 404);
        return;
      }
      sendJson(res, j);
    };
  };

  svr.Get("/api/result/distribution", resultView([&](const httplib::Request& req,
                                                      std::string& e) {
            return session.distribution(queryBool(req, "logY", false),
                                        queryBool(req, "showBest", true),
                                        queryInt(req, "maxBest", 20), e);
          }));
  svr.Get("/api/result/coefficients", resultView([&](const httplib::Request& req,
                                                     std::string& e) {
            return session.coefficients(queryBool(req, "logY", true), e);
          }));
  svr.Get("/api/result/moments", resultView([&](const httplib::Request&,
                                                std::string& e) {
            return session.moments(e);
          }));
  svr.Get("/api/result/depol", resultView([&](const httplib::Request&,
                                              std::string& e) {
            return session.depol(e);
          }));
  svr.Get("/api/result/spectra", resultView([&](const httplib::Request&,
                                                std::string& e) {
            return session.spectra(e);
          }));
  svr.Get("/api/result/ensemble", resultView([&](const httplib::Request&,
                                                 std::string& e) {
            return session.ensemble(e);
          }));
  svr.Get("/api/result/ensemble/curve",
          resultView([&](const httplib::Request& req, std::string& e) {
            return session.ensembleCurve(queryInt(req, "i", 0), e);
          }));
  svr.Get("/api/result/diagnostics/models",
          resultView([&](const httplib::Request&, std::string& e) {
            return session.diagnosticsModels(e);
          }));
  svr.Get("/api/result/diagnostics",
          resultView([&](const httplib::Request& req, std::string& e) {
            return session.diagnostics(queryInt(req, "m", 0),
                                       queryBool(req, "cond", true), e);
          }));

  // ---- batch views ------------------------------------------------------
  svr.Get("/api/batch/table", resultView([&](const httplib::Request&,
                                             std::string& e) {
            return session.batchTable(e);
          }));
  svr.Get("/api/batch/altitude",
          resultView([&](const httplib::Request& req, std::string& e) {
            return session.batchAltitude(
                queryInt(req, "i", 0), queryBool(req, "logY", false),
                queryBool(req, "coefLogY", true), queryBool(req, "showBest", true),
                queryInt(req, "maxBest", 20), e);
          }));
  svr.Get("/api/batch/summary", resultView([&](const httplib::Request&,
                                               std::string& e) {
            return session.batchSummary(e);
          }));

  // ---- exports ----------------------------------------------------------
  svr.Post("/api/export/json", [&](const httplib::Request& req,
                                   httplib::Response& res) {
    const std::string path = pathParam(req);
    if (path.empty()) {
      sendError(res, "Не указан путь");
      return;
    }
    std::string e;
    Json j = session.exportJson(path, e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, j);
  });
  svr.Post("/api/export/plots", [&](const httplib::Request& req,
                                    httplib::Response& res) {
    const std::string path = pathParam(req);
    if (path.empty()) {
      sendError(res, "Не указан путь");
      return;
    }
    std::string e;
    Json j = session.exportPlots(path, e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, j);
  });
  svr.Post("/api/export/report", [&](const httplib::Request& req,
                                     httplib::Response& res) {
    const std::string path = pathParam(req);
    if (path.empty()) {
      sendError(res, "Не указан путь");
      return;
    }
    std::string e;
    Json j = session.exportReport(path, e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, j);
  });
  svr.Post("/api/export/batch-report", [&](const httplib::Request& req,
                                           httplib::Response& res) {
    std::string e;
    Json j = session.exportBatchReport(pathParam(req), e);
    if (!e.empty()) {
      sendError(res, e);
      return;
    }
    sendJson(res, j);
  });

  svr.Get("/api/about", [](const httplib::Request&, httplib::Response& res) {
    Json o = Json::object();
    o["title"] = "Aerosol Inverse Solver — восстановление распределения частиц";
    o["author"] = "к.ф.-м.н. Шмирко К.А. <kshmirko@dvo.ru>";
    o["institute"] = "ИАПУ ДВО РАН";
    o["note"] = "Web UI: cpp-httplib + Plotly; ядро: csolve_core.";
    sendJson(res, o);
  });
  svr.Get("/api/healthz", [](const httplib::Request&, httplib::Response& res) {
    Json o = Json::object();
    o["ok"] = true;
    sendJson(res, o);
  });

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
