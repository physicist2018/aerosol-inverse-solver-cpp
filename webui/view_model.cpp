// SPDX-License-Identifier: GPL-3.0-or-later
#include "view_model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "csolve/core/common.hpp"
#include "csolve/core/design.hpp"
#include "csolve/core/ensemble.hpp"
#include "csolve/core/spectra.hpp"
#include "csolve/core/stats.hpp"
#include "csolve/app/view_models.hpp"

namespace webui {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

double safeAt(const std::vector<double>& v, std::size_t i) {
  return i < v.size() ? v[i] : kNaN;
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
  const csolve::app::view::DistributionView v =
      csolve::app::view::distributionOf(p, truth, logY, showBest, maxBest);
  Json o = Json::object();
  o["n"] = v.n;
  if (v.empty) {
    o["empty"] = true;
    return o;
  }
  o["rGrid"] = vecJson(v.rGrid, v.rGrid.size(), false, false);
  o["mean"] = vecJson(v.mean, v.mean.size(), false, false);
  o["low"] = vecJson(v.meanLow, v.meanLow.size(), false, false);
  o["high"] = vecJson(v.meanHigh, v.meanHigh.size(), false, false);
  if (v.vCum.size() >= static_cast<std::size_t>(v.n))
    o["vcum"] = vecJson(v.vCum, v.vCum.size(), false, false);
  if (!v.truth.empty())
    o["truth"] = vecJson(v.truth, v.truth.size(), false, false);

  if (showBest && v.bestCount > 0) {
    Json best = Json::array();
    for (const auto& curve : v.bestCurves) {
      if (curve.empty()) continue;
      best.push(vecJson(curve, curve.size(), false, false));
    }
    o["best"] = std::move(best);
  }
  o["mRe"] = v.mRe;
  o["mIm"] = v.mIm;
  return o;
}

Json coefficientsOf(const csolve::Profile& p, const std::vector<double>& g1,
                    const std::vector<std::string>& labels, bool logY) {
  const csolve::app::view::CoefficientsView v =
      csolve::app::view::coefficientsOf(p, g1, labels, logY);
  Json o = Json::object();
  const std::size_t n = v.labels.size();
  o["n"] = n;
  Json lab = Json::array();
  Json meas = Json::array();
  Json fit = Json::array();
  Json rows = Json::array();
  for (std::size_t i = 0; i < n; ++i) {
    const double m = g1[i];
    const double f = p.gFit[i];
    double mm = m, ff = f;
    if (logY) {
      if (!(m > 0.0) || !std::isfinite(m)) mm = kNaN;
      if (!(f > 0.0) || !std::isfinite(f)) ff = kNaN;
    }
    lab.push(v.labels[i]);
    meas.push(mm);
    fit.push(ff);
    Json row = Json::object();
    row["i"] = static_cast<double>(i);
    row["label"] = v.labels[i];
    row["measured"] = mm;
    row["fitted"] = ff;
    row["residual"] = v.residuals[i];
    rows.push(std::move(row));
  }
  o["labels"] = std::move(lab);
  o["measured"] = std::move(meas);
  o["fitted"] = std::move(fit);
  o["rows"] = std::move(rows);
  return o;
}

Json spectraOf(const csolve::Profile& p) {
  Json o = Json::object();
  if (!p.spectra) {
    o["empty"] = true;
    return o;
  }
  const csolve::Spectra& sp = *p.spectra;
  Json panels = Json::array();
  for (const csolve::SpectrumPanelRef& panel : csolve::spectrumPanels(sp)) {
    if (panel.set == nullptr || !panel.set->usable()) continue;
    Json pj = Json::object();
    pj["title"] = panel.title;
    pj["ylabel"] = panel.ylabel;
    pj["sciY"] = panel.sciY;
    const std::size_t n =
        std::min(sp.wlNm.size(), panel.set->mean.size());
    pj["wl"] = vecJson(sp.wlNm, n, false, false);
    Json q;
    {
      Json m = Json::array();
      for (std::size_t i = 0; i < n; ++i) {
        double x = panel.set->mean[i];
        if (panel.sciY && (!(x > 0.0) || !std::isfinite(x))) x = kNaN;
        m.push(x);
      }
      q["mean"] = std::move(m);
    }
    {
      Json l = Json::array();
      for (std::size_t i = 0; i < n; ++i) {
        double x = panel.set->low[i];
        if (panel.sciY && (!(x > 0.0) || !std::isfinite(x))) x = kNaN;
        l.push(x);
      }
      q["low"] = std::move(l);
    }
    {
      Json h = Json::array();
      for (std::size_t i = 0; i < n; ++i) {
        double x = panel.set->high[i];
        if (panel.sciY && (!(x > 0.0) || !std::isfinite(x))) x = kNaN;
        h.push(x);
      }
      q["high"] = std::move(h);
    }
    Json meas = Json::array();
    for (const auto& pt : panel.set->meas) {
      if (!std::isfinite(pt.wlNm) || !std::isfinite(pt.value)) continue;
      if (panel.sciY && !(pt.value > 0.0)) continue;
      Json qp = Json::object();
      qp["wl"] = pt.wlNm;
      qp["value"] = pt.value;
      meas.push(std::move(qp));
    }
    Json comp = Json::array();
    for (const auto& pt : panel.set->computed) {
      if (!std::isfinite(pt.wlNm) || !std::isfinite(pt.value)) continue;
      if (panel.sciY && !(pt.value > 0.0)) continue;
      Json qp = Json::object();
      qp["wl"] = pt.wlNm;
      qp["value"] = pt.value;
      comp.push(std::move(qp));
    }
    pj["series"] = std::move(q);
    pj["measured"] = std::move(meas);
    pj["computed"] = std::move(comp);
    panels.push(std::move(pj));
  }
  o["panels"] = std::move(panels);
  return o;
}

std::vector<std::string> batchChannelLabels(const csolve::BatchResult& b) {
  return csolve::app::view::batchChannelLabels(b);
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
  if (shown <= 0) {
    Json o = Json::object();
    o["empty"] = true;
    return o;
  }
  Json o = Json::object();
  Json rows = Json::array();
  for (int i = 0; i < shown; ++i) {
    const csolve::Solution& sol = s.sol[static_cast<std::size_t>(i)];
    Json row = Json::object();
    row["i"] = i;
    row["mRe"] = sol.mRe;
    row["mIm"] = sol.mIm;
    row["degree"] = sol.degree;
    row["bins"] = sol.bins;
    row["r0"] = sol.r0;
    row["r1"] = sol.r1;
    row["gamma"] = sol.gamma;
    row["err"] = sol.err;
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
      sol.geomIndex >= static_cast<int>(r.designSummary.geom.size())) {
    o["error"] = "Нет геометрии решения";
    return o;
  }
  const csolve::Geom& g = r.designSummary.geom[static_cast<std::size_t>(sol.geomIndex)];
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
  const csolve::DesignSummary& d = r.designSummary;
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
  const csolve::DesignSummary& d = r.designSummary;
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
  const csolve::app::view::BatchSummaryView v =
      csolve::app::view::batchSummaryOf(b);
  Json o = Json::object();
  o["nAlt"] = b.nAlt;
  o["alt"] = numberArray(v.alt);
  o["errPct"] = numberArray(v.errPct);
  o["V"] = numberArray(v.V);
  o["Vc"] = numberArray(v.Vc);
  o["Vf"] = numberArray(v.Vf);
  o["rmf"] = numberArray(v.rmf);
  o["rmc"] = numberArray(v.rmc);
  o["reff"] = numberArray(v.reff);
  o["Nc"] = numberArray(v.Nc);
  o["sigmaF"] = numberArray(v.sgf);
  o["sigmaC"] = numberArray(v.sgc);
  o["sigmaO"] = numberArray(v.sgo);

  Json sSeries = Json::array();
  for (const auto& c : v.sColumns) {
    Json s = Json::object();
    s["name"] = c.name;
    s["values"] = numberArray(c.values);
    sSeries.push(std::move(s));
  }
  o["S"] = std::move(sSeries);

  Json dpol = Json::array();
  for (const auto& s : v.dpolSeries) {
    Json js = Json::object();
    js["name"] = s.name;
    js["values"] = numberArray(s.values);
    dpol.push(std::move(js));
  }
  o["dpol"] = std::move(dpol);

  if (v.hasSfrac) {
    Json sf = Json::object();
    sf["mean"] = numberArray(v.sfVolMean);
    sf["low"] = numberArray(v.sfVolLow);
    sf["high"] = numberArray(v.sfVolHigh);
    o["sfrac"] = std::move(sf);
  }
  return o;
}

}  // namespace webui
