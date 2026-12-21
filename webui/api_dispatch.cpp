// SPDX-License-Identifier: GPL-3.0-or-later
#include "api_dispatch.hpp"

#include <cctype>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json_value.hpp"
#include "session.hpp"

namespace webui {

namespace {

std::string urlDecode(std::string_view in) {
  const auto hexVal = [](char h) -> int {
    if (h >= '0' && h <= '9') return h - '0';
    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
    return -1;
  };
  std::string out;
  out.reserve(in.size());
  for (std::size_t i = 0; i < in.size(); ++i) {
    const char c = in[i];
    if (c == '+') {
      out.push_back(' ');
      continue;
    }
    if (c == '%' && i + 2 < in.size()) {
      const int hi = hexVal(in[i + 1]);
      const int lo = hexVal(in[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(c);
  }
  return out;
}

// Decoded query parameters, first value wins (like httplib's get_param_value).
class Query {
 public:
  explicit Query(const std::string& raw) {
    std::size_t i = 0;
    while (i < raw.size()) {
      std::size_t amp = raw.find('&', i);
      if (amp == std::string::npos) amp = raw.size();
      const std::string_view part(raw.data() + i, amp - i);
      const std::size_t eq = part.find('=');
      std::string key = urlDecode(part.substr(
          0, eq == std::string_view::npos ? part.size() : eq));
      std::string val = eq == std::string_view::npos
                            ? std::string()
                            : urlDecode(part.substr(eq + 1));
      if (!key.empty()) items_.emplace_back(std::move(key), std::move(val));
      i = amp + 1;
    }
  }

  [[nodiscard]] bool has(const char* key) const {
    for (const auto& kv : items_)
      if (kv.first == key) return true;
    return false;
  }

  [[nodiscard]] std::string get(const char* key,
                                const std::string& def = {}) const {
    for (const auto& kv : items_)
      if (kv.first == key) return kv.second;
    return def;
  }

  [[nodiscard]] bool boolOr(const char* key, bool def) const {
    if (!has(key)) return def;
    const std::string v = get(key);
    return v == "1" || v == "true" || v == "on" || v == "yes";
  }

  [[nodiscard]] int intOr(const char* key, int def) const {
    if (!has(key)) return def;
    try {
      return std::stoi(get(key));
    } catch (...) {
      return def;
    }
  }

 private:
  std::vector<std::pair<std::string, std::string>> items_;
};

void setJson(ApiResponse& res, const Json& j, int status = 200) {
  res.handled = true;
  res.status = status;
  res.contentType = "application/json; charset=utf-8";
  res.body = j.dump(-1);
}

void setError(ApiResponse& res, const std::string& msg, int status = 400) {
  Json o = Json::object();
  o["error"] = msg;
  setJson(res, o, status);
}

Json parseBodyOrThrow(const std::string& body) { return Json::parse(body); }

std::string pathParam(const ApiRequest& req, const Query& q) {
  if (q.has("path")) return q.get("path");
  if (!req.body.empty()) {
    try {
      const Json b = Json::parse(req.body);
      if (b.isObject()) return b.strOr("path", "");
    } catch (...) {
    }
  }
  return {};
}

}  // namespace

bool dispatchApi(Session& session, const ApiRequest& req, ApiResponse& res) {
  const std::string& p = req.path;
  const bool isGet = req.method == "GET";
  const bool isPost = req.method == "POST";
  const Query q(req.query);

  // ---- state ------------------------------------------------------------
  if (isGet && p == "/api/state") {
    setJson(res, session.state());
    return true;
  }
  if (isPost && (p == "/api/args" || p == "/api/measurement" ||
                 p == "/api/batch" || p == "/api/flags")) {
    try {
      const Json body = parseBodyOrThrow(req.body);
      if (p == "/api/args" && !body.isObject()) {
        setError(res, "Ожидался JSON-объект аргументов");
        return true;
      }
      std::string e;
      if (p == "/api/args")
        session.patchArgs(body, e);
      else if (p == "/api/measurement")
        session.setMeasurement(body, e);
      else if (p == "/api/batch")
        session.setBatch(body, e);
      else
        session.setFlags(body, e);
      if (!e.empty()) {
        setError(res, e);
        return true;
      }
      setJson(res, session.state());
    } catch (const std::exception& ex) {
      setError(res, ex.what());
    }
    return true;
  }
  if (isPost && p == "/api/measurement/parse") {
    std::string e;
    session.parseMeasurementText(req.body, "веб-редактор JSON", e);
    if (!e.empty())
      setError(res, e);
    else
      setJson(res, session.state());
    return true;
  }
  if (isGet && p == "/api/measurement/json") {
    Json o = Json::object();
    o["text"] = session.measurementText();
    setJson(res, o);
    return true;
  }
  if (isPost && p == "/api/batch/parse") {
    std::string e;
    session.parseBatchText(req.body, "веб-редактор batch", e);
    if (!e.empty())
      setError(res, e);
    else
      setJson(res, session.state());
    return true;
  }
  if (isGet && p == "/api/batch/text") {
    Json o = Json::object();
    o["text"] = session.batchTextOut();
    setJson(res, o);
    return true;
  }
  if (isPost && (p == "/api/load/measurement" || p == "/api/save/measurement" ||
                 p == "/api/load/batch" || p == "/api/save/batch")) {
    const std::string path = pathParam(req, q);
    if (path.empty()) {
      setError(res, "Не указан путь");
      return true;
    }
    std::string e;
    if (p == "/api/load/measurement")
      session.loadMeasurementFile(path, e);
    else if (p == "/api/save/measurement")
      session.saveMeasurementFile(path, e);
    else if (p == "/api/load/batch")
      session.loadBatchFile(path, e);
    else
      session.saveBatchFile(path, e);
    if (!e.empty())
      setError(res, e);
    else
      setJson(res, session.state());
    return true;
  }

  // ---- run --------------------------------------------------------------
  if (isPost && p == "/api/run") {
    bool batch = q.has("mode") && q.get("mode") == "batch";
    if (!q.has("mode") && !req.body.empty()) {
      try {
        const Json b = Json::parse(req.body);
        if (b.isObject()) batch = b.boolOr("batch", batch);
      } catch (...) {
      }
    }
    std::string e;
    session.startRun(batch, e);
    if (!e.empty())
      setError(res, e, 409);
    else
      setJson(res, session.status());
    return true;
  }
  if (isPost && p == "/api/cancel") {
    session.cancel();
    Json o = Json::object();
    o["ok"] = true;
    setJson(res, o);
    return true;
  }
  if (isGet && p == "/api/status") {
    setJson(res, session.status());
    return true;
  }
  if (isGet && p == "/api/log") {
    std::size_t since = 0;
    if (q.has("since")) {
      try {
        since = static_cast<std::size_t>(std::stoull(q.get("since")));
      } catch (...) {
        since = 0;
      }
    }
    setJson(res, session.log(since));
    return true;
  }
  if (isPost && p == "/api/log/clear") {
    session.clearLog();
    Json o = Json::object();
    o["ok"] = true;
    setJson(res, o);
    return true;
  }

  // ---- single-run result views -----------------------------------------
  if (isGet && (p == "/api/result/distribution" || p == "/api/result/coefficients" ||
                p == "/api/result/moments" || p == "/api/result/depol" ||
                p == "/api/result/spectra" || p == "/api/result/ensemble" ||
                p == "/api/result/ensemble/curve" ||
                p == "/api/result/diagnostics/models" ||
                p == "/api/result/diagnostics")) {
    std::string e;
    Json j;
    if (p == "/api/result/distribution")
      j = session.distribution(q.boolOr("logY", false), q.boolOr("showBest", true),
                               q.intOr("maxBest", 20), e);
    else if (p == "/api/result/coefficients")
      j = session.coefficients(q.boolOr("logY", true), e);
    else if (p == "/api/result/moments")
      j = session.moments(e);
    else if (p == "/api/result/depol")
      j = session.depol(e);
    else if (p == "/api/result/spectra")
      j = session.spectra(e);
    else if (p == "/api/result/ensemble")
      j = session.ensemble(e);
    else if (p == "/api/result/ensemble/curve")
      j = session.ensembleCurve(q.intOr("i", 0), e);
    else if (p == "/api/result/diagnostics/models")
      j = session.diagnosticsModels(e);
    else
      j = session.diagnostics(q.intOr("m", 0), q.boolOr("cond", true), e);
    if (!e.empty())
      setError(res, e, 404);
    else
      setJson(res, j);
    return true;
  }

  // ---- batch views ------------------------------------------------------
  if (isGet && (p == "/api/batch/table" || p == "/api/batch/altitude" ||
                p == "/api/batch/summary")) {
    std::string e;
    Json j;
    if (p == "/api/batch/table")
      j = session.batchTable(e);
    else if (p == "/api/batch/altitude")
      j = session.batchAltitude(q.intOr("i", 0), q.boolOr("logY", false),
                                q.boolOr("coefLogY", true),
                                q.boolOr("showBest", true),
                                q.intOr("maxBest", 20), e);
    else
      j = session.batchSummary(e);
    if (!e.empty())
      setError(res, e, 404);
    else
      setJson(res, j);
    return true;
  }

  // ---- exports ----------------------------------------------------------
  if (isPost && (p == "/api/export/json" || p == "/api/export/plots" ||
                 p == "/api/export/report" || p == "/api/export/batch-report")) {
    const std::string path = pathParam(req, q);
    if (path.empty() && p != "/api/export/batch-report") {
      setError(res, "Не указан путь");
      return true;
    }
    std::string e;
    Json j;
    if (p == "/api/export/json")
      j = session.exportJson(path, e);
    else if (p == "/api/export/plots")
      j = session.exportPlots(path, e);
    else if (p == "/api/export/report")
      j = session.exportReport(path, e);
    else
      j = session.exportBatchReport(path, e);
    if (!e.empty())
      setError(res, e);
    else
      setJson(res, j);
    return true;
  }

  if (isGet && p == "/api/about") {
    Json o = Json::object();
    o["title"] = "Aerosol Inverse Solver — восстановление распределения частиц";
    o["author"] = "к.ф.-м.н. Шмирко К.А. <kshmirko@dvo.ru>";
    o["institute"] = "ИАПУ ДВО РАН";
    o["note"] = "Web UI: cpp-httplib + Plotly; ядро: csolve_core.";
    setJson(res, o);
    return true;
  }
  if (isGet && p == "/api/healthz") {
    Json o = Json::object();
    o["ok"] = true;
    setJson(res, o);
    return true;
  }

  return false;
}

}  // namespace webui
