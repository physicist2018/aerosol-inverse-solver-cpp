// SPDX-License-Identifier: GPL-3.0-or-later
#include "state_json.hpp"

#include <cmath>
#include <string>

#include "common.hpp"

namespace webui {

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

}  // namespace

Json argsToJson(const csolve::Args& a) {
  Json o = Json::object();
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
  o["noise"] = a.noise;
  o["seed"] = a.seed;

  o["outDir"] = a.outDir;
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
  num("noise", a.noise);
  integer("seed", a.seed);

  str("outDir", a.outDir);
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

}  // namespace webui
