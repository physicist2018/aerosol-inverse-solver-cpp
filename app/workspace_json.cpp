// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "csolve/app/workspace_json.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace csolve::app {

namespace {

const char* kindStr(csolve::ChKind k) {
  return k == csolve::ChKind::Beta ? "beta" : "alpha";
}
csolve::ChKind kindOf(const std::string& s) {
  return s == "alpha" ? csolve::ChKind::Alpha : csolve::ChKind::Beta;
}

const char* methodStr(csolve::Method m) {
  return m == csolve::Method::Spline ? "spline" : "monotone";
}
csolve::Method methodOf(const std::string& s) {
  return s == "spline" ? csolve::Method::Spline : csolve::Method::Monotone;
}

const char* solverStr(csolve::SolveBackend s) {
  switch (s) {
    case csolve::SolveBackend::Cholesky:
      return "chol";
    case csolve::SolveBackend::ColPivQR:
      return "qr";
    default:
      return "svd";
  }
}
csolve::SolveBackend solverOf(const std::string& s) {
  if (s == "chol") return csolve::SolveBackend::Cholesky;
  if (s == "qr") return csolve::SolveBackend::ColPivQR;
  return csolve::SolveBackend::Svd;
}

const char* gammaStr(csolve::GammaSelect g) {
  switch (g) {
    case csolve::GammaSelect::CV:
      return "cv";
    case csolve::GammaSelect::Err:
      return "err";
    default:
      return "fixed";
  }
}
csolve::GammaSelect gammaOf(const std::string& s) {
  if (s == "cv") return csolve::GammaSelect::CV;
  if (s == "err") return csolve::GammaSelect::Err;
  return csolve::GammaSelect::Fixed;
}

const char* modesStr(csolve::ModesKind m) {
  switch (m) {
    case csolve::ModesKind::Auto:
      return "auto";
    case csolve::ModesKind::Fit:
      return "fit";
    default:
      return "stat";
  }
}
csolve::ModesKind modesOf(const std::string& s) {
  if (s == "auto") return csolve::ModesKind::Auto;
  if (s == "fit") return csolve::ModesKind::Fit;
  return csolve::ModesKind::Stat;
}

const char* depolModeStr(csolve::DepolMode m) {
  return m == csolve::DepolMode::Rank ? "rank" : "func";
}
csolve::DepolMode depolModeOf(const std::string& s) {
  return s == "rank" ? csolve::DepolMode::Rank : csolve::DepolMode::Func;
}

const char* cbackStr(csolve::CbackConv c) {
  switch (c) {
    case csolve::CbackConv::Pi4:
      return "4pi";
    case csolve::CbackConv::DSigma:
      return "dsigma";
    default:
      return "auto";
  }
}
csolve::CbackConv cbackOf(const std::string& s) {
  if (s == "4pi") return csolve::CbackConv::Pi4;
  if (s == "dsigma") return csolve::CbackConv::DSigma;
  return csolve::CbackConv::Auto;
}

// Legacy key=value readers (settings.ini of pre-JSON builds).
std::string trim(const std::string& s) {
  const auto b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return {};
  const auto e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

bool parseBool(const std::string& s, bool fallback) {
  const std::string v = trim(s);
  if (v == "1" || v == "true" || v == "True" || v == "yes" || v == "on")
    return true;
  if (v == "0" || v == "false" || v == "False" || v == "no" || v == "off")
    return false;
  return fallback;
}

double parseNum(const std::string& s, double fallback) {
  const std::string v = trim(s);
  if (v.empty()) return fallback;
  errno = 0;
  char* end = nullptr;
  const double value = std::strtod(v.c_str(), &end);
  if (end != v.c_str() + v.size()) return fallback;
  return value;
}

int parseInt(const std::string& s, int fallback) {
  const std::string v = trim(s);
  if (v.empty()) return fallback;
  errno = 0;
  char* end = nullptr;
  const long value = std::strtol(v.c_str(), &end, 10);
  if (end != v.c_str() + v.size()) return fallback;
  return static_cast<int>(value);
}

bool split3(const std::string& text, std::string& a, std::string& b,
            std::string& c) {
  std::stringstream ss(text);
  return std::getline(ss, a, ',') && std::getline(ss, b, ',') &&
         std::getline(ss, c);
}

bool split2(const std::string& text, std::string& a, std::string& b) {
  std::stringstream ss(text);
  return std::getline(ss, a, ',') && std::getline(ss, b);
}

}  // namespace

Json argsToJson(const csolve::Args& a) {
  Json o = Json::object();
  o["data"] = a.data;
  o["type"] = a.type;
  o["tables"] = a.tables;
  o["tableExtrapolate"] = a.tableExtrapolate;
  o["tableRefWl"] = a.tableRefWl;
  o["tableCback"] = cbackStr(a.tableCback);

  o["method"] = methodStr(a.method);
  o["degree"] = a.degree;
  o["nBasis"] = a.nBasis;
  o["vBins"] = a.vBins;
  o["regOrder"] = a.regOrder;
  o["solver"] = solverStr(a.solver);

  o["r0Min"] = a.r0Min;
  o["r0Max"] = a.r0Max;
  o["nr0"] = a.nr0;
  o["r1Min"] = a.r1Min;
  o["r1Max"] = a.r1Max;
  o["nr1"] = a.nr1;
  o["minRatio"] = a.minRatio;
  o["best"] = a.best;

  o["gammaMin"] = a.gammaMin;
  o["gammaMax"] = a.gammaMax;
  o["ngamma"] = a.ngamma;
  o["gammaSelect"] = gammaStr(a.gammaSelect);
  o["gammaRel"] = a.gammaRel;

  o["nonneg"] = a.nonneg;
  o["noZeroBoundary"] = a.noZeroBoundary;
  o["noSmooth"] = a.noSmooth;
  o["smoothLam"] = a.smoothLam;
  o["rSplit"] = a.rSplit;
  o["modes"] = modesStr(a.modes);
  o["absolute"] = a.absolute;

  o["dxMax"] = a.dxMax;
  o["nrOut"] = a.nrOut;
  o["quadOrder"] = a.quadOrder;
  o["logSpan"] = a.logSpan;
  o["kernelOrder"] = a.kernelOrder;
  o["jobs"] = a.jobs;

  o["hasMReal"] = a.hasMReal;
  o["hasMImag"] = a.hasMImag;
  o["mReal"] = a.mReal;
  o["mImag"] = a.mImag;
  o["nMIm"] = a.nMIm;
  o["mImStep"] = std::isfinite(a.mImStep)
                      ? Json(a.mImStep)
                      : Json();
  o["noise"] = a.noise;
  o["seed"] = a.seed;

  o["outDir"] = a.outDir;
  o["out"] = a.out;
  o["json"] = a.json;
  o["report"] = a.report;
  o["plotFormat"] = a.plotFormat;
  o["plotFontSize"] = a.plotFontSize;
  o["plotBestLimit"] = a.plotBestLimit;
  o["noPlot"] = a.noPlot;

  o["spectra"] = a.spectra;
  o["spectrumPoints"] = a.spectrumPoints;
  o["spectrumWlMin"] = a.spectrumWlMin;
  o["spectrumWlMax"] = a.spectrumWlMax;

  o["depolRatioCons"] = a.depolRatioCons;
  o["depolRatioExplicit"] = a.depolRatioExplicit;
  o["depolRatioW"] = a.depolRatioW;
  o["depolRatioMode"] = depolModeStr(a.depolRatioMode);

  o["batch"] = a.batch;
  o["batchOutDir"] = a.batchOutDir;
  o["batchThin"] = a.batchThin;
  o["lidarRatioCons"] = a.lidarRatioCons;
  o["lidarRatioW"] = a.lidarRatioW;
  o["lidarRatioIter"] = a.lidarRatioIter;

  o["sphereFracSet"] = a.sphereFracSet;
  o["sphereFrac"] = std::isfinite(a.sphereFrac)
                        ? Json(a.sphereFrac)
                        : Json();
  o["sfracMin"] = a.sfracMin;
  o["sfracMax"] = a.sfracMax;
  o["nSfrac"] = a.nSfrac;
  return o;
}

void applyArgs(const Json& p, csolve::Args& a) {
  if (!p.isObject()) return;
  auto num = [&](const char* k, double& dst) {
    if (const Json* v = p.find(k); v && v->isNumber()) dst = v->asNumber();
  };
  auto integer = [&](const char* k, int& dst) {
    if (const Json* v = p.find(k); v && v->isNumber())
      dst = static_cast<int>(v->asNumber());
  };
  auto boolean = [&](const char* k, bool& dst) {
    if (const Json* v = p.find(k); v && v->isBool()) dst = v->asBool();
  };
  auto str = [&](const char* k, std::string& dst) {
    if (const Json* v = p.find(k); v && v->isString()) dst = v->asString();
  };

  str("data", a.data);
  str("type", a.type);
  str("tables", a.tables);
  boolean("tableExtrapolate", a.tableExtrapolate);
  num("tableRefWl", a.tableRefWl);
  if (const Json* v = p.find("tableCback"); v && v->isString())
    a.tableCback = cbackOf(v->asString());
  else if (const Json* v = p.find("tableCback4pi"); v && v->isBool())
    a.tableCback = v->asBool() ? csolve::CbackConv::Pi4
                               : csolve::CbackConv::Auto;  // legacy boolean

  if (const Json* v = p.find("method"); v && v->isString())
    a.method = methodOf(v->asString());
  integer("degree", a.degree);
  integer("nBasis", a.nBasis);
  integer("vBins", a.vBins);
  integer("regOrder", a.regOrder);
  if (const Json* v = p.find("solver"); v && v->isString())
    a.solver = solverOf(v->asString());

  num("r0Min", a.r0Min);
  num("r0Max", a.r0Max);
  integer("nr0", a.nr0);
  num("r1Min", a.r1Min);
  num("r1Max", a.r1Max);
  integer("nr1", a.nr1);
  num("minRatio", a.minRatio);
  num("best", a.best);

  num("gammaMin", a.gammaMin);
  num("gammaMax", a.gammaMax);
  integer("ngamma", a.ngamma);
  if (const Json* v = p.find("gammaSelect"); v && v->isString())
    a.gammaSelect = gammaOf(v->asString());
  num("gammaRel", a.gammaRel);

  boolean("nonneg", a.nonneg);
  boolean("noZeroBoundary", a.noZeroBoundary);
  boolean("noSmooth", a.noSmooth);
  num("smoothLam", a.smoothLam);
  num("rSplit", a.rSplit);
  if (const Json* v = p.find("modes"); v && v->isString())
    a.modes = modesOf(v->asString());
  boolean("absolute", a.absolute);

  num("dxMax", a.dxMax);
  integer("nrOut", a.nrOut);
  integer("quadOrder", a.quadOrder);
  num("logSpan", a.logSpan);
  integer("kernelOrder", a.kernelOrder);
  integer("jobs", a.jobs);

  boolean("hasMReal", a.hasMReal);
  boolean("hasMImag", a.hasMImag);
  num("mReal", a.mReal);
  num("mImag", a.mImag);
  integer("nMIm", a.nMIm);
  // mImStep semantics on apply:
  //   key missing  -> leave Args alone (older workspaces pre-dating
  //                   --nmim/--mim-step still round-trip).
  //   key present, finite number -> set to that value.
  //   key present, anything else (null / non-number / non-finite) ->
  //                   clear to NaN, so an explicit GUI 'blank field'
  //                   resets the value rather than silently leaving
  //                   the previous setting (which would surface as a
  //                   spurious 'mutually exclusive' with --nmim).
  if (const Json* v = p.find("mImStep")) {
    if (v->isNumber() && std::isfinite(v->asNumber())) {
      a.mImStep = v->asNumber();
    } else {
      a.mImStep = std::numeric_limits<double>::quiet_NaN();
    }
  }
  num("noise", a.noise);
  integer("seed", a.seed);

  str("outDir", a.outDir);
  str("out", a.out);
  str("json", a.json);
  str("report", a.report);
  str("plotFormat", a.plotFormat);
  num("plotFontSize", a.plotFontSize);
  integer("plotBestLimit", a.plotBestLimit);
  boolean("noPlot", a.noPlot);

  boolean("spectra", a.spectra);
  integer("spectrumPoints", a.spectrumPoints);
  num("spectrumWlMin", a.spectrumWlMin);
  num("spectrumWlMax", a.spectrumWlMax);

  boolean("depolRatioCons", a.depolRatioCons);
  boolean("depolRatioExplicit", a.depolRatioExplicit);
  num("depolRatioW", a.depolRatioW);
  if (const Json* v = p.find("depolRatioMode"); v && v->isString())
    a.depolRatioMode = depolModeOf(v->asString());

  str("batch", a.batch);
  str("batchOutDir", a.batchOutDir);
  num("batchThin", a.batchThin);
  boolean("lidarRatioCons", a.lidarRatioCons);
  num("lidarRatioW", a.lidarRatioW);
  integer("lidarRatioIter", a.lidarRatioIter);

  boolean("sphereFracSet", a.sphereFracSet);
  if (const Json* v = p.find("sphereFrac"); v && v->isNumber())
    a.sphereFrac = v->asNumber();
  num("sfracMin", a.sfracMin);
  num("sfracMax", a.sfracMax);
  integer("nSfrac", a.nSfrac);
}

Json measurementToJson(const csolve::MeasurementInput& in) {
  Json o = Json::object();
  Json chans = Json::array();
  for (std::size_t i = 0; i < in.channels.size(); ++i) {
    const csolve::Channel& ch = in.channels[i];
    Json c = Json::object();
    c["kind"] = kindStr(ch.kind);
    c["wlUm"] = ch.wlUm;
    c["g1"] = i < in.g1.size() ? in.g1[i] : 0.0;
    c["name"] = ch.name();
    chans.push(std::move(c));
  }
  o["channels"] = std::move(chans);

  Json dep = Json::array();
  for (std::size_t i = 0; i < in.depWl.size(); ++i) {
    Json d = Json::object();
    d["wlUm"] = in.depWl[i];
    d["val"] = i < in.depVal.size() ? in.depVal[i] : 0.0;
    dep.push(std::move(d));
  }
  o["depolarization"] = std::move(dep);

  o["hasMRe"] = in.hasMRe;
  o["mRe"] = in.mRe;
  o["hasMIm"] = in.hasMIm;
  o["mIm"] = in.mIm;
  return o;
}

csolve::MeasurementInput measurementFromJson(const Json& j) {
  csolve::MeasurementInput in;
  if (!j.isObject()) return in;
  if (const Json* chans = j.find("channels"); chans && chans->isArray()) {
    for (const Json& c : chans->items()) {
      if (!c.isObject()) continue;
      csolve::Channel ch;
      ch.kind = kindOf(c.strOr("kind", "beta"));
      ch.wlUm = c.numOr("wlUm", 0.532);
      ch.refWlUm = csolve::kTableRefWlUm;
      in.channels.push_back(ch);
      in.g1.push_back(c.numOr("g1", ch.kind == csolve::ChKind::Beta ? 1e-4 : 3e-4));
    }
  }
  if (const Json* dep = j.find("depolarization"); dep && dep->isArray()) {
    for (const Json& d : dep->items()) {
      if (!d.isObject()) continue;
      in.depWl.push_back(d.numOr("wlUm", 0.532));
      in.depVal.push_back(d.numOr("val", 0.0));
    }
  }
  in.hasMRe = j.boolOr("hasMRe", false);
  in.mRe = j.numOr("mRe", 0.0);
  in.hasMIm = j.boolOr("hasMIm", false);
  in.mIm = j.numOr("mIm", 0.0);
  return in;
}

Json batchToJson(const csolve::BatchInput& b) {
  Json o = Json::object();
  Json chans = Json::array();
  for (const csolve::BatchChannel& ch : b.ch) {
    Json c = Json::object();
    c["kind"] = kindStr(ch.kind);
    c["wlUm"] = ch.wlUm;
    c["name"] = ch.name;
    chans.push(std::move(c));
  }
  o["channels"] = std::move(chans);
  o["alt"] = numberArray(b.alt);
  o["data"] = numberArray(b.data);
  o["depWl"] = numberArray(b.depWl);
  o["dep"] = numberArray(b.dep);
  o["nAlt"] = b.nAlt;
  o["nch"] = b.nch;
  o["ndep"] = b.ndep;
  return o;
}

csolve::BatchInput batchFromJson(const Json& j) {
  csolve::BatchInput b;
  if (!j.isObject()) return b;
  if (const Json* chans = j.find("channels"); chans && chans->isArray()) {
    for (const Json& c : chans->items()) {
      if (!c.isObject()) continue;
      csolve::BatchChannel ch;
      ch.kind = kindOf(c.strOr("kind", "beta"));
      ch.wlUm = c.numOr("wlUm", 0.532);
      ch.name = c.strOr("name", "");
      b.ch.push_back(std::move(ch));
    }
  }
  auto readVec = [](const Json* v, std::vector<double>& out) {
    out.clear();
    if (!v || !v->isArray()) return;
    for (const Json& e : v->items())
      if (e.isNumber()) out.push_back(e.asNumber());
  };
  readVec(j.find("alt"), b.alt);
  readVec(j.find("data"), b.data);
  readVec(j.find("depWl"), b.depWl);
  readVec(j.find("dep"), b.dep);
  b.nch = static_cast<int>(b.ch.size());
  b.nAlt = static_cast<int>(b.alt.size());
  b.ndep = static_cast<int>(b.depWl.size());
  // Keep the flat buffers consistent with the declared dimensions.
  const std::size_t need =
      static_cast<std::size_t>(b.nAlt) * static_cast<std::size_t>(b.nch);
  if (b.data.size() < need) b.data.resize(need, 0.0);
  const std::size_t needDep =
      static_cast<std::size_t>(b.nAlt) * static_cast<std::size_t>(b.ndep);
  if (b.dep.size() < needDep) b.dep.resize(needDep, 0.0);
  return b;
}

Json workspaceToJson(const WorkspaceState& s, bool includeUi) {
  Json o = Json::object();
  o["args"] = argsToJson(s.args);
  o["measurement"] = measurementToJson(s.input);
  o["batch"] = batchToJson(s.batch);
  o["demo"] = s.demo;
  o["batchMode"] = s.batchMode;
  o["batchReport"] = s.batchReport;
  o["batchReportOdt"] = s.batchReportOdt;
  o["jsonPath"] = s.jsonPath;
  o["batchPath"] = s.batchPath;
  o["jsonRaw"] = s.jsonRaw;
  o["batchRaw"] = s.batchRaw;
  o["batchLoaded"] = s.batchLoaded;
  o["batchDirty"] = s.batchDirty;
  o["status"] = s.status;
  o["error"] = s.error;

  if (includeUi) {
    Json ui = Json::object();
    ui["distLogY"] = s.distLogY;
    ui["coefLogY"] = s.coefLogY;
    ui["showBest"] = s.showBest;
    ui["showCond"] = s.showCond;
    ui["logAutoScroll"] = s.logAutoScroll;
    ui["maxBest"] = s.maxBest;
    ui["selectedSolution"] = s.selectedSolution;
    ui["selectedAlt"] = s.selectedAlt;
    ui["selectedM"] = s.selectedM;
    o["ui"] = std::move(ui);
  }
  return o;
}

void applyWorkspaceJson(const Json& j, WorkspaceState& s) {
  if (!j.isObject()) return;
  if (const Json* v = j.find("args")) applyArgs(*v, s.args);
  if (const Json* v = j.find("measurement"))
    s.input = measurementFromJson(*v);
  if (const Json* v = j.find("batch")) s.batch = batchFromJson(*v);
  s.demo = j.boolOr("demo", s.demo);
  s.batchMode = j.boolOr("batchMode", s.batchMode);
  s.batchReport = j.boolOr("batchReport", s.batchReport);
  s.batchReportOdt = j.boolOr("batchReportOdt", s.batchReportOdt);
  s.jsonPath = j.strOr("jsonPath", s.jsonPath);
  s.batchPath = j.strOr("batchPath", s.batchPath);
  s.jsonRaw = j.boolOr("jsonRaw", s.jsonRaw);
  s.batchRaw = j.boolOr("batchRaw", s.batchRaw);
  s.batchLoaded = j.boolOr("batchLoaded", s.batchLoaded);
  // status/error/batchDirty are transient and never restored.

  if (const Json* ui = j.find("ui"); ui && ui->isObject()) {
    s.distLogY = ui->boolOr("distLogY", s.distLogY);
    s.coefLogY = ui->boolOr("coefLogY", s.coefLogY);
    s.showBest = ui->boolOr("showBest", s.showBest);
    s.showCond = ui->boolOr("showCond", s.showCond);
    s.logAutoScroll = ui->boolOr("logAutoScroll", s.logAutoScroll);
    s.maxBest = static_cast<int>(
        std::clamp(ui->numOr("maxBest", s.maxBest), 0.0, 100.0));
    s.selectedSolution =
        std::max(0, static_cast<int>(ui->numOr("selectedSolution", s.selectedSolution)));
    s.selectedAlt =
        std::max(0, static_cast<int>(ui->numOr("selectedAlt", s.selectedAlt)));
    s.selectedM =
        std::max(0, static_cast<int>(ui->numOr("selectedM", s.selectedM)));
  }
}

std::string workspaceJsonText(const WorkspaceState& s) {
  return workspaceToJson(s).dump(2);
}

bool parseWorkspaceJsonText(const std::string& text, WorkspaceState& s,
                            std::string* error) {
  try {
    const Json j = Json::parse(text);
    if (!j.isObject()) {
      if (error != nullptr) *error = "root must be an object";
      return false;
    }
    applyWorkspaceJson(j, s);
    if (error != nullptr) error->clear();
    return true;
  } catch (const std::exception& e) {
    if (error != nullptr) *error = e.what();
    return false;
  }
}

void applyWorkspaceLegacySettings(const std::string& text, WorkspaceState& s) {
  std::map<std::string, std::string> kv;
  std::string line;
  std::stringstream in(text);
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const std::size_t pos = line.find('=');
    if (pos == std::string::npos) continue;
    kv[line.substr(0, pos)] = line.substr(pos + 1);
  }

  auto has = [&](const char* key) { return kv.find(key) != kv.end(); };
  auto get = [&](const char* key, const std::string& fallback) {
    const auto it = kv.find(key);
    return it == kv.end() ? fallback : it->second;
  };
  auto getB = [&](const char* key, bool fallback) {
    return has(key) ? parseBool(get(key, ""), fallback) : fallback;
  };
  auto getI = [&](const char* key, int fallback) {
    return has(key) ? parseInt(get(key, ""), fallback) : fallback;
  };
  auto getD = [&](const char* key, double fallback) {
    return has(key) ? parseNum(get(key, ""), fallback) : fallback;
  };
  auto getS = [&](const char* key, const std::string& fallback) {
    return get(key, fallback);
  };

  csolve::Args& a = s.args;
  a.data = getS("data", a.data);
  a.tables = getS("tables", a.tables);
  a.type = getS("type", a.type);
  a.tableExtrapolate = getB("table_extrapolate", a.tableExtrapolate);
  a.tableRefWl = getD("table_ref_wl", a.tableRefWl);
  if (has("table_cback")) {
    a.tableCback = static_cast<csolve::CbackConv>(
        std::clamp(getI("table_cback", static_cast<int>(a.tableCback)), 0, 2));
  } else if (has("table_cback4pi")) {
    // Legacy boolean key: true pinned the 4pi convention explicitly, false
    // was the implicit default and becomes Auto (the per-family default).
    a.tableCback = getB("table_cback4pi", false) ? csolve::CbackConv::Pi4
                                                 : csolve::CbackConv::Auto;
  }

  const int method = getI("method", static_cast<int>(a.method));
  a.method = method == 1 ? csolve::Method::Spline : csolve::Method::Monotone;
  a.degree = getI("degree", a.degree);
  a.nBasis = getI("n_basis", a.nBasis);
  a.vBins = getI("v_bins", a.vBins);
  a.regOrder = getI("reg_order", a.regOrder);
  a.solver = static_cast<csolve::SolveBackend>(
      std::clamp(getI("solver", static_cast<int>(a.solver)), 0, 2));

  a.r0Min = getD("r0_min", a.r0Min);
  a.r0Max = getD("r0_max", a.r0Max);
  a.nr0 = getI("nr0", a.nr0);
  a.r1Min = getD("r1_min", a.r1Min);
  a.r1Max = getD("r1_max", a.r1Max);
  a.nr1 = getI("nr1", a.nr1);
  a.minRatio = getD("min_ratio", a.minRatio);
  a.best = getD("best", a.best);

  a.gammaMin = getD("gamma_min", a.gammaMin);
  a.gammaMax = getD("gamma_max", a.gammaMax);
  a.ngamma = getI("ngamma", a.ngamma);
  a.gammaSelect = static_cast<csolve::GammaSelect>(std::clamp(
      getI("gamma_select", static_cast<int>(a.gammaSelect)), 0, 2));
  a.gammaRel = getD("gamma_rel", a.gammaRel);

  a.nonneg = getB("nonneg", a.nonneg);
  a.noZeroBoundary = getB("no_zero_boundary", a.noZeroBoundary);
  a.noSmooth = getB("no_smooth", a.noSmooth);
  a.smoothLam = getD("smooth_lam", a.smoothLam);
  a.rSplit = getD("r_split", a.rSplit);
  a.modes = static_cast<csolve::ModesKind>(std::clamp(
      getI("modes", static_cast<int>(a.modes)), 0, 2));
  a.absolute = getB("absolute", a.absolute);

  a.dxMax = getD("dx_max", a.dxMax);
  a.nrOut = getI("nr_out", a.nrOut);
  a.quadOrder = getI("quad_order", a.quadOrder);
  a.logSpan = getD("log_span", a.logSpan);
  a.kernelOrder = getI("kernel_order", a.kernelOrder);
  a.jobs = getI("jobs", a.jobs);

  a.hasMReal = getB("has_m_real", a.hasMReal);
  a.mReal = getD("m_real", a.mReal);
  a.hasMImag = getB("has_m_imag", a.hasMImag);
  a.mImag = getD("m_imag", a.mImag);
  a.noise = getD("noise", a.noise);
  a.seed = getI("seed", a.seed);

  a.outDir = getS("out_dir", a.outDir);
  a.out = getS("out", a.out);
  a.json = getS("json", a.json);
  a.report = getS("report", a.report);
  a.plotFormat = getS("plot_format", a.plotFormat);
  a.plotFontSize = getD("plot_font_size", a.plotFontSize);
  a.plotBestLimit = getI("plot_best_limit", a.plotBestLimit);
  a.noPlot = getB("no_plot", a.noPlot);

  a.spectra = getB("spectra", a.spectra);
  a.spectrumPoints = getI("spectrum_points", a.spectrumPoints);
  a.spectrumWlMin = getD("spectrum_wl_min", a.spectrumWlMin);
  a.spectrumWlMax = getD("spectrum_wl_max", a.spectrumWlMax);

  a.depolRatioCons = getB("depol_ratio_cons", a.depolRatioCons);
  a.depolRatioExplicit = getB("depol_ratio_explicit", a.depolRatioExplicit);
  a.depolRatioW = getD("depol_ratio_w", a.depolRatioW);
  a.depolRatioMode = static_cast<csolve::DepolMode>(std::clamp(
      getI("depol_ratio_mode", static_cast<int>(a.depolRatioMode)), 0, 1));

  a.batch = getS("batch", a.batch);
  a.batchOutDir = getS("batch_out_dir", a.batchOutDir);
  a.batchThin = getD("batch_thin", a.batchThin);
  a.lidarRatioCons = getB("lidar_ratio_cons", a.lidarRatioCons);
  a.lidarRatioW = getD("lidar_ratio_w", a.lidarRatioW);
  a.lidarRatioIter = getI("lidar_ratio_iter", a.lidarRatioIter);

  a.sphereFrac = getD("sphere_frac", a.sphereFrac);
  a.sphereFracSet = getB("sphere_frac_set", a.sphereFracSet);
  a.sfracMin = getD("sfrac_min", a.sfracMin);
  a.sfracMax = getD("sfrac_max", a.sfracMax);
  a.nSfrac = getI("n_sfrac", a.nSfrac);

  s.demo = getB("demo", s.demo);
  s.batchMode = getB("batch_mode", s.batchMode);
  s.batchReport = getB("batch_report", s.batchReport);
  s.batchReportOdt = getB("batch_report_odt", s.batchReportOdt);
  s.jsonPath = getS("json_path", s.jsonPath);
  s.batchPath = getS("batch_path", s.batchPath);
  s.distLogY = getB("dist_log_y", s.distLogY);
  s.coefLogY = getB("coef_log_y", s.coefLogY);
  s.showBest = getB("show_best", s.showBest);
  s.showCond = getB("show_cond", s.showCond);
  s.logAutoScroll = getB("log_auto_scroll", s.logAutoScroll);
  s.maxBest = std::clamp(getI("max_best", s.maxBest), 0, 100);
  s.selectedSolution = std::max(0, getI("selected_solution", 0));
  s.selectedAlt = std::max(0, getI("selected_alt", 0));
  s.selectedM = std::max(0, getI("selected_m", 0));

  s.input = csolve::MeasurementInput{};
  s.input.hasMRe = getB("input_has_m_re", false);
  s.input.mRe = getD("input_m_re", 0.0);
  s.input.hasMIm = getB("input_has_m_imag", false);
  s.input.mIm = getD("input_m_imag", 0.0);
  const int channels = std::clamp(getI("input_channels", 0), 0,
                                  csolve::kMaxChannels);
  for (int i = 0; i < channels; ++i) {
    const std::string key = "input_channel_" + std::to_string(i);
    std::string kind, wl, g1;
    if (!split3(get(key.c_str(), ""), kind, wl, g1)) continue;
    csolve::Channel ch;
    ch.kind = parseInt(kind, 0) == 0 ? csolve::ChKind::Alpha
                                     : csolve::ChKind::Beta;
    ch.wlUm = parseNum(wl, 0.0);
    ch.refWlUm = csolve::kTableRefWlUm;
    ch.cbackScale = 1.0;
    s.input.channels.push_back(ch);
    s.input.g1.push_back(parseNum(g1, 0.0));
  }
  const int dep = std::clamp(getI("input_dep", 0), 0, 64);
  for (int i = 0; i < dep; ++i) {
    const std::string key = "input_dep_" + std::to_string(i);
    std::string wl, value;
    if (!split2(get(key.c_str(), ""), wl, value)) continue;
    s.input.depWl.push_back(parseNum(wl, 0.0));
    s.input.depVal.push_back(parseNum(value, 0.0));
  }
}

}  // namespace csolve::app