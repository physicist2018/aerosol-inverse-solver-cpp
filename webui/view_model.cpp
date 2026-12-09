// SPDX-License-Identifier: GPL-3.0-or-later
#include "view_model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common.hpp"
#include "design.hpp"
#include "ensemble.hpp"
#include "spectra.hpp"
#include "stats.hpp"

namespace webui {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

double safeAt(const std::vector<double>& v, std::size_t i) {
  return i < v.size() ? v[i] : kNaN;
}

bool anyFinite(const std::vector<double>& v) {
  for (double x : v)
    if (std::isfinite(x)) return true;
  return false;
}

// Serialises the first `n` entries, optionally converting m^-3 -> cm^-3 and
// masking non-positive/non-finite values (log axes). Missing entries become
// NaN, which the JSON writer emits as null (a Plotly gap).
Json vecJson(const std::vector<double>& v, std::size_t n, bool perCm3,
             bool mask) {
  Json a = Json::array();
  for (std::size_t i = 0; i < n; ++i) {
    double x = i < v.size() ? v[i] : kNaN;
    if (perCm3) x /= csolve::kCm3PerM3;
    if (mask && (!(x > 0.0) || !std::isfinite(x))) x = kNaN;
    a.push(x);
  }
  return a;
}

Json modesJson(const csolve::Modes& m) {
  auto one = [](const csolve::CsMode& s) {
    Json o = Json::object();
    o["V"] = std::isfinite(s.V) ? Json(s.V / csolve::kCm3PerM3) : Json();
    o["rm"] = s.Rm;
    o["sigma"] = s.Sigma;
    o["ok"] = s.ok;
    o["method"] = s.method;
    return o;
  };
  Json o = Json::object();
  o["fine"] = one(m.fine);
  o["coarse"] = one(m.coarse);
  o["overall"] = one(m.overall);
  return o;
}

Json distributionOf(const csolve::Profile& p, const std::vector<double>& truth,
                    bool logY, bool showBest, int maxBest) {
  Json o = Json::object();
  const std::size_t n =
      std::min({p.rGrid.size(), p.nAvg.size(), p.nLow.size(), p.nHigh.size()});
  o["n"] = n;
  if (n == 0) {
    o["empty"] = true;
    return o;
  }
  o["rGrid"] = vecJson(p.rGrid, n, false, false);
  o["mean"] = vecJson(p.nAvg, n, true, logY);
  o["low"] = vecJson(p.nLow, n, true, logY);
  o["high"] = vecJson(p.nHigh, n, true, logY);
  if (p.vCum.size() >= n) o["vcum"] = vecJson(p.vCum, n, true, false);
  if (truth.size() >= n && anyFinite(truth))
    o["truth"] = vecJson(truth, n, true, logY);

  if (showBest) {
    int count = static_cast<int>(p.nBest.size());
    if (maxBest > 0) count = std::min(count, maxBest);
    Json best = Json::array();
    for (int k = 0; k < count; ++k) {
      const auto& curve = p.nBest[static_cast<std::size_t>(k)];
      if (curve.size() < n) continue;
      best.push(vecJson(curve, n, true, logY));
    }
    o["best"] = std::move(best);
  }
  o["mRe"] = p.mRe;
  o["mIm"] = p.mIm;
  return o;
}

Json coefficientsOf(const csolve::Profile& p, const std::vector<double>& g1,
                    const std::vector<std::string>& labels, bool logY) {
  const std::size_t n = std::min(g1.size(), p.gFit.size());
  Json o = Json::object();
  o["n"] = n;
  Json lab = Json::array();
  Json meas = Json::array();
  Json fit = Json::array();
  Json rows = Json::array();
  for (std::size_t i = 0; i < n; ++i) {
    const double m = g1[i];
    const double f = p.gFit[i];
    lab.push(i < labels.size() ? Json(labels[i]) : Json(std::to_string(i + 1)));
    double mm = m, ff = f;
    if (logY) {
      if (!(mm > 0.0) || !std::isfinite(mm)) mm = kNaN;
      if (!(ff > 0.0) || !std::isfinite(ff)) ff = kNaN;
    }
    meas.push(mm);
    fit.push(ff);
    Json row = Json::object();
    row["label"] = i < labels.size() ? Json(labels[i])
                                     : Json(std::to_string(i + 1));
    row["measured"] = m;
    row["fit"] = f;
    row["relErr"] = (m != 0.0) ? 100.0 * std::abs(f - m) / std::abs(m) : kNaN;
    rows.push(std::move(row));
  }
  o["labels"] = std::move(lab);
  o["measured"] = std::move(meas);
  o["fit"] = std::move(fit);
  o["rows"] = std::move(rows);
  return o;
}

Json spectraOf(const csolve::Profile& p) {
  Json o = Json::object();
  if (!p.spectra) {
    o["available"] = false;
    return o;
  }
  const csolve::Spectra& sp = *p.spectra;
  o["available"] = true;
  Json panels = Json::array();
  for (const csolve::SpectrumPanelRef& panel : csolve::spectrumPanels(sp)) {
    if (panel.set == nullptr || !panel.set->usable()) continue;
    Json pj = Json::object();
    pj["title"] = panel.title;
    pj["suffix"] = panel.suffix;
    pj["ylabel"] = panel.ylabel;
    pj["sciY"] = panel.sciY;
    const std::size_t n =
        std::min(sp.wlNm.size(), panel.set->mean.size());
    pj["wlNm"] = vecJson(sp.wlNm, n, false, false);
    pj["mean"] = vecJson(panel.set->mean, n, false, panel.sciY);
    pj["low"] = vecJson(panel.set->low, n, false, panel.sciY);
    pj["high"] = vecJson(panel.set->high, n, false, panel.sciY);
    Json meas = Json::array();
    for (const csolve::WlPoint& pt : panel.set->meas) {
      if (!std::isfinite(pt.wlNm) || !std::isfinite(pt.value)) continue;
      if (panel.sciY && !(pt.value > 0.0)) continue;
      Json q = Json::object();
      q["x"] = pt.wlNm;
      q["y"] = pt.value;
      meas.push(std::move(q));
    }
    pj["meas"] = std::move(meas);
    Json comp = Json::array();
    for (const csolve::WlPoint& pt : panel.set->computed) {
      if (!std::isfinite(pt.wlNm) || !std::isfinite(pt.value)) continue;
      if (panel.sciY && !(pt.value > 0.0)) continue;
      Json q = Json::object();
      q["x"] = pt.wlNm;
      q["y"] = pt.value;
      comp.push(std::move(q));
    }
    pj["computed"] = std::move(comp);
    panels.push(std::move(pj));
  }
  o["panels"] = std::move(panels);
  return o;
}

std::vector<std::string> batchChannelLabels(const csolve::BatchResult& b) {
  std::vector<std::string> labels;
  labels.reserve(b.input.ch.size());
  for (const auto& ch : b.input.ch) {
    if (!ch.name.empty())
      labels.push_back(ch.name);
    else
      labels.push_back(std::string(ch.kind == csolve::ChKind::Beta ? "β " : "α ") +
                       csolve::formatG6(ch.wlUm * 1e3) + " нм");
  }
  return labels;
}

}  // namespace

Json distributionJson(const csolve::RunResult& r, bool logY, bool showBest,
                      int maxBest) {
  return distributionOf(r.profile, r.nTrue, logY, showBest, maxBest);
}

Json coefficientsJson(const csolve::RunResult& r, bool logY) {
  std::vector<std::string> labels;
  labels.reserve(r.channels.size());
  for (const csolve::Channel& ch : r.channels) labels.push_back(ch.name());
  return coefficientsOf(r.profile, r.g1, labels, logY);
}

Json momentsJson(const csolve::RunResult& r) {
  const csolve::Profile& p = r.profile;
  const csolve::Moments& m = p.moments;
  Json o = Json::object();
  Json s = Json::object();
  s["N"] = m.NCm3;
  s["volMean"] = m.VolMeanUm3;
  s["volConc"] = m.VolConcUm3PerCm3;
  s["reff"] = m.REffUm;
  s["rcovMin"] = m.RCovMinUm;
  s["rcovMax"] = m.RCovMaxUm;
  s["covFrac"] = m.CovFrac;
  s["mRe"] = p.mRe;
  s["mIm"] = p.mIm;
  o["moments"] = std::move(s);
  o["modes"] = modesJson(p.modes);
  o["sfracMix"] = p.sfracMix;
  o["sfracNum"] = std::isfinite(p.sfracNum) ? Json(p.sfracNum) : Json();
  o["sfracNumLow"] = std::isfinite(p.sfracNumLow) ? Json(p.sfracNumLow) : Json();
  o["sfracNumHigh"] =
      std::isfinite(p.sfracNumHigh) ? Json(p.sfracNumHigh) : Json();
  return o;
}

Json depolJson(const csolve::RunResult& r) {
  const csolve::Profile& p = r.profile;
  Json o = Json::object();
  std::vector<double> calcWl;
  calcWl.reserve(p.deltaLwl.size());
  for (double x : p.deltaLwl) calcWl.push_back(x * 1e3);
  std::vector<double> measWl;
  measWl.reserve(r.depWl.size());
  for (double x : r.depWl) measWl.push_back(x * 1e3);
  const std::size_t nc = std::min(calcWl.size(), p.deltaL.size());
  const std::size_t nm = std::min(measWl.size(), r.depVal.size());
  o["nCalc"] = nc;
  o["nMeas"] = nm;
  o["calcWl"] = vecJson(calcWl, nc, false, false);
  o["calc"] = vecJson(p.deltaL, nc, false, false);
  o["measWl"] = vecJson(measWl, nm, false, false);
  o["meas"] = vecJson(r.depVal, nm, false, false);
  return o;
}

Json spectraJson(const csolve::RunResult& r) { return spectraOf(r.profile); }

Json ensembleJson(const csolve::RunResult& r) {
  const csolve::Solutions& s = r.sols;
  // Show only the "best" solutions - the same subset the profile averages
  // (Profile::nBestCount, the first err-sorted solutions), not all of them.
  int shown = r.profile.nBestCount;
  if (shown <= 0 || shown > s.n) shown = s.n;
  Json o = Json::object();
  o["n"] = s.n;
  o["shown"] = shown;
  o["nW"] = r.design.nW;
  o["nM"] = r.design.nM;
  Json rows = Json::array();
  for (int i = 0; i < shown; ++i) {
    const csolve::Solution& sol = s.sol[static_cast<std::size_t>(i)];
    Json row = Json::object();
    row["i"] = i;
    row["mRe"] = sol.mRe;
    row["mIm"] = sol.mIm;
    row["r0"] = sol.r0;
    row["r1"] = sol.r1;
    row["degree"] = sol.degree;
    row["bins"] = sol.bins;
    row["gamma"] = sol.gamma;
    row["err"] = sol.err;
    row["sfrac"] = std::isfinite(sol.sfrac) ? Json(sol.sfrac) : Json();
    rows.push(std::move(row));
  }
  o["rows"] = std::move(rows);
  return o;
}

Json ensembleCurveJson(const csolve::RunResult& r, int index) {
  Json o = Json::object();
  const csolve::Solutions& s = r.sols;
  if (s.n == 0) {
    o["error"] = "Нет решений";
    return o;
  }
  int shown = r.profile.nBestCount;
  if (shown <= 0 || shown > s.n) shown = s.n;
  if (index < 0) index = 0;
  if (index >= shown) index = shown - 1;
  const csolve::Solution& sol = s.sol[static_cast<std::size_t>(index)];
  if (sol.geomIndex < 0 ||
      sol.geomIndex >= static_cast<int>(r.design.geom.size())) {
    o["error"] = "Нет геометрии решения";
    return o;
  }
  const csolve::Geom& g = r.design.geom[static_cast<std::size_t>(sol.geomIndex)];
  const int n = r.profile.nr;
  std::vector<double> curve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i)
    curve[static_cast<std::size_t>(i)] =
        csolve::distAt(sol, g,
                       r.profile.rGrid[static_cast<std::size_t>(i)]) /
        csolve::kCm3PerM3;
  o["index"] = index;
  o["r0"] = sol.r0;
  o["r1"] = sol.r1;
  o["gamma"] = sol.gamma;
  o["err"] = sol.err;
  o["rGrid"] = vecJson(r.profile.rGrid, static_cast<std::size_t>(n), false, false);
  o["mean"] = vecJson(r.profile.nAvg, static_cast<std::size_t>(n), true, false);
  o["curve"] = numberArray(curve);
  return o;
}

Json diagnosticsModelsJson(const csolve::RunResult& r) {
  const csolve::Design& d = r.design;
  Json a = Json::array();
  for (int i = 0; i < d.nM; ++i) {
    Json m = Json::object();
    m["index"] = i;
    m["mRe"] = d.mRe[static_cast<std::size_t>(i)];
    m["mIm"] = d.mIm[static_cast<std::size_t>(i)];
    a.push(std::move(m));
  }
  return a;
}

Json diagnosticsJson(const csolve::RunResult& r, int m, bool showCond) {
  const csolve::Design& d = r.design;
  Json o = Json::object();
  if (d.nM == 0 || d.nW == 0) {
    o["empty"] = true;
    return o;
  }
  if (m < 0) m = 0;
  if (m >= d.nM) m = d.nM - 1;

  const std::set<double> r0set(d.r0.begin(), d.r0.end());
  const std::set<double> r1set(d.r1.begin(), d.r1.end());
  const std::vector<double> r0s(r0set.begin(), r0set.end());
  const std::vector<double> r1s(r1set.begin(), r1set.end());
  const int n0 = static_cast<int>(r0s.size());
  const int n1 = static_cast<int>(r1s.size());
  if (n0 == 0 || n1 == 0) {
    o["empty"] = true;
    return o;
  }
  std::map<double, int> r0idx, r1idx;
  for (int i = 0; i < n0; ++i) r0idx[r0s[static_cast<std::size_t>(i)]] = i;
  for (int i = 0; i < n1; ++i) r1idx[r1s[static_cast<std::size_t>(i)]] = i;

  std::vector<double> grid(static_cast<std::size_t>(n0 * n1), kNaN);
  for (int w = 0; w < d.nW; ++w) {
    const double r0 = d.r0[static_cast<std::size_t>(w)];
    const double r1 = d.r1[static_cast<std::size_t>(w)];
    const auto i0 = r0idx.find(r0);
    const auto i1 = r1idx.find(r1);
    if (i0 == r0idx.end() || i1 == r1idx.end()) continue;
    const double v =
        showCond ? d.cond[static_cast<std::size_t>(m * d.nW + w)]
                 : d.s0[static_cast<std::size_t>(m * d.nW + w)];
    double plotv = v;
    if (showCond)
      plotv = (v > 0.0 && std::isfinite(v)) ? std::log10(v) : kNaN;
    grid[static_cast<std::size_t>(i1->second * n0 + i0->second)] = plotv;
  }

  double lo = std::numeric_limits<double>::infinity();
  double hi = -std::numeric_limits<double>::infinity();
  for (double v : grid) {
    if (!std::isfinite(v)) continue;
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  }
  if (!(hi >= lo)) {
    o["empty"] = true;
    return o;
  }
  o["m"] = m;
  o["showCond"] = showCond;
  o["r0"] = numberArray(r0s);
  o["r1"] = numberArray(r1s);
  o["z"] = numberArray(grid);
  o["lo"] = lo;
  o["hi"] = hi;
  return o;
}

Json batchTableJson(const csolve::BatchResult& b) {
  Json o = Json::object();
  o["nAlt"] = b.nAlt;
  if (b.nAlt <= 0) return o;
  const bool withSfrac = static_cast<int>(b.sfVolMean.size()) == b.nAlt;
  o["withSfrac"] = withSfrac;
  Json rows = Json::array();
  for (int i = 0; i < b.nAlt; ++i) {
    const std::size_t k = static_cast<std::size_t>(i);
    Json row = Json::object();
    row["alt"] = safeAt(b.alt, k);
    row["errPct"] = safeAt(b.err, k) * 100.0;
    row["V"] = safeAt(b.V, k);
    row["Vc"] = safeAt(b.Vc, k);
    row["Vf"] = safeAt(b.Vf, k);
    row["Nc"] = safeAt(b.Nc, k);
    row["reff"] = safeAt(b.reff, k);
    row["mRe"] = safeAt(b.mRe, k);
    row["mIm"] = safeAt(b.mIm, k);
    if (withSfrac) row["sfrac"] = safeAt(b.sfVolMean, k);
    rows.push(std::move(row));
  }
  o["rows"] = std::move(rows);
  return o;
}

Json batchAltitudeJson(const csolve::BatchResult& b, int index, bool distLogY,
                       bool coefLogY, bool showBest, int maxBest) {
  Json o = Json::object();
  if (index < 0 || index >= static_cast<int>(b.profiles.size())) {
    o["error"] = "Выберите высоту в таблице";
    return o;
  }
  const csolve::BatchProfileResult& bp =
      b.profiles[static_cast<std::size_t>(index)];
  o["index"] = index;
  o["alt"] = bp.alt;
  o["distribution"] =
      distributionOf(bp.profile, {}, distLogY, showBest, maxBest);
  o["coefficients"] =
      coefficientsOf(bp.profile, bp.g1, batchChannelLabels(b), coefLogY);
  o["spectra"] = spectraOf(bp.profile);
  return o;
}

Json batchSummaryJson(const csolve::BatchResult& b) {
  Json o = Json::object();
  o["nAlt"] = b.nAlt;
  o["alt"] = numberArray(b.alt);
  std::vector<double> errPct(static_cast<std::size_t>(std::max(b.nAlt, 0)));
  for (int i = 0; i < b.nAlt; ++i)
    errPct[static_cast<std::size_t>(i)] =
        safeAt(b.err, static_cast<std::size_t>(i)) * 100.0;
  o["errPct"] = numberArray(errPct);
  o["V"] = numberArray(b.V);
  o["Vc"] = numberArray(b.Vc);
  o["Vf"] = numberArray(b.Vf);
  o["rmf"] = numberArray(b.rmf);
  o["rmc"] = numberArray(b.rmc);
  o["reff"] = numberArray(b.reff);
  o["Nc"] = numberArray(b.Nc);
  o["sigmaF"] = numberArray(b.sgf);
  o["sigmaC"] = numberArray(b.sgc);
  o["sigmaO"] = numberArray(b.sgo);

  Json sSeries = Json::array();
  if (b.nl > 0 &&
      b.S.size() >= static_cast<std::size_t>(b.nl * b.nAlt)) {
    const int kmax = std::min(b.nl, 8);
    for (int k = 0; k < kmax; ++k) {
      std::vector<double> col(static_cast<std::size_t>(b.nAlt));
      for (int i = 0; i < b.nAlt; ++i)
        col[static_cast<std::size_t>(i)] =
            b.S[static_cast<std::size_t>(k * b.nAlt + i)];
      Json s = Json::object();
      const std::string wl =
          k < static_cast<int>(b.commonWlNm.size())
              ? csolve::formatG6(b.commonWlNm[static_cast<std::size_t>(k)])
              : std::to_string(k + 1);
      s["name"] = "S(" + wl + " нм)";
      s["values"] = numberArray(col);
      sSeries.push(std::move(s));
    }
  }
  o["S"] = std::move(sSeries);

  Json dpol = Json::array();
  for (std::size_t k = 0; k < b.dpol.size(); ++k) {
    Json s = Json::object();
    const std::string wl = k < b.dpolWl.size()
                               ? csolve::formatG6(b.dpolWl[k] * 1e3)
                               : std::to_string(k + 1);
    s["name"] = "δ расч " + wl + " нм";
    s["values"] = numberArray(b.dpol[k]);
    dpol.push(std::move(s));
  }
  for (std::size_t k = 0; k < b.dpolMeas.size(); ++k) {
    Json s = Json::object();
    const std::string wl = k < b.dpolMeasWl.size()
                               ? csolve::formatG6(b.dpolMeasWl[k] * 1e3)
                               : std::to_string(k + 1);
    s["name"] = "δ изм " + wl + " нм";
    s["values"] = numberArray(b.dpolMeas[k]);
    dpol.push(std::move(s));
  }
  o["dpol"] = std::move(dpol);

  if (static_cast<int>(b.sfVolMean.size()) == b.nAlt) {
    Json sf = Json::object();
    sf["mean"] = numberArray(b.sfVolMean);
    sf["low"] = numberArray(b.sfVolLow);
    sf["high"] = numberArray(b.sfVolHigh);
    o["sfrac"] = std::move(sf);
  }
  return o;
}

}  // namespace webui
