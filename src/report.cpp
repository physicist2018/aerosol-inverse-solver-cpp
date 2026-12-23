// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "report.hpp"

#include <algorithm>
#include <cmath>

#include "common.hpp"
#include "monotone.hpp"

namespace csolve {

void reportCondition(const Design& d, const Console& c) {
  if (d.nW <= 0 || d.nM <= 0) return;
  std::vector<double> worst(static_cast<std::size_t>(d.nW), 0.0);
  for (int w = 0; w < d.nW; ++w) {
    double v = -std::numeric_limits<double>::infinity();
    for (int im = 0; im < d.nM; ++im) {
      double cv = d.cond[static_cast<std::size_t>(im * d.nW + w)];
      if (std::isnan(cv)) cv = std::numeric_limits<double>::infinity();
      v = std::max(v, cv);
    }
    worst[static_cast<std::size_t>(w)] = v;
  }
  std::vector<double> vals = worst;
  std::sort(vals.begin(), vals.end());
  const double median = vals[vals.size() / 2];
  int wi = 0;
  for (int w = 1; w < d.nW; ++w)
    if (worst[static_cast<std::size_t>(w)] > worst[static_cast<std::size_t>(wi)]) wi = w;
  if (d.monotone) {
    c.printf(
        "A condition number (max over m, by window): min {:.3g}, median {:.3g}, "
        "max {:.3g}; worst window r0 = {:g} um, r1 = {:g} um\n",
        vals.front(), median, vals.back(), d.r0[static_cast<std::size_t>(wi)],
        d.r1[static_cast<std::size_t>(wi)]);
    return;
  }
  c.printf(
      "A condition number (max over m, by window): min {:.3g}, median {:.3g}, "
      "max {:.3g}; worst window r0 = {:g} um, r1 = {:g} um, degree {}\n",
      vals.front(), median, vals.back(), d.r0[static_cast<std::size_t>(wi)],
      d.r1[static_cast<std::size_t>(wi)], d.degree[static_cast<std::size_t>(wi)]);
}

void reportEnsembleSize(const Args& a, int nTot, const Console& c) {
  const int g = a.bestCount(nTot);
  c.printf("solutions found: {}; averaging over G = {}", nTot, g);
  if (a.best < 1) c.printf(" (fraction --best={:g})", a.best);
  c.printf("\n");
}

void reportCumulativeVolume(const std::vector<double>& vCum,
                            const std::vector<double>& rGrid, bool monotone,
                            const Console& c) {
  if (vCum.empty()) return;
  c.printf("\n=== Cumulative volume V(r) = int dV/dln r' dln r' ===\n");
  const double total = volumeTotal(vCum);
  if (isFinite(total))
    c.printf("  total over the covered range V(r_end) = {:.4g} um3/cm3\n",
             total / kCm3PerM3);
  const auto [minStep, viol] = monotoneCheck(vCum);
  if (monotone) {
    if (viol == 0)
      c.printf("  monotone: yes (V(r) does not decrease)\n");
    else
      c.printf("  monotone: {} decreasing step(s), worst = {:.3g} of the total\n",
               viol, minStep);
  }
  const int nr = static_cast<int>(vCum.size());
  const int npts = std::min(nr, 7);
  for (int k = 0; k < npts; ++k) {
    int i = 0;
    if (npts > 1)
      i = static_cast<int>(static_cast<double>(k) * (nr - 1) / (npts - 1) + 1e-9);
    if (i >= nr) i = nr - 1;
    if (!isFinite(vCum[static_cast<std::size_t>(i)])) continue;
    c.printf("  r = {:9.4g} um,  V(r) = {:.4g} um3/cm3\n",
             rGrid[static_cast<std::size_t>(i)],
             vCum[static_cast<std::size_t>(i)] / kCm3PerM3);
  }
}

void reportSummary(const Args& a, const Solutions& sols,
                   const std::vector<double>& g1,
                   const std::vector<Channel>& ch, const Profile& p,
                   const Console& c) {
  const int nch = static_cast<int>(ch.size());
  const int G = a.bestCount(sols.n);
  c.printf("\n=== Solution ensemble (scan over m, r0, r1) ===\n");
  if (sols.monotone)
    c.printf("{:>4} {:>13} {:>6} {:>9} {:>9} {:>10} {:>9}\n", "rank", "m", "bins", "r0, um",
             "r1, um", "gamma", "Err");
  else
    c.printf("{:>4} {:>13} {:>7} {:>9} {:>9} {:>10} {:>9}\n", "rank", "m", "degree",
             "r0, um", "r1, um", "gamma", "Err");
  for (int t = 0; t < sols.n; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    const char* mark = (t == 0) ? " <--" : "";
    if (sols.monotone)
      c.printf("{:4} {:6.3f}{:+7.3f}j {:6} {:9.4g} {:9.4g} {:10.3g} {:9.5f}{}\n", t + 1,
               s.mRe, s.mIm, s.bins, s.r0, s.r1, s.gamma, s.err, mark);
    else
      c.printf("{:4} {:6.3f}{:+7.3f}j {:7} {:9.4g} {:9.4g} {:10.3g} {:9.5f}{}\n", t + 1,
               s.mRe, s.mIm, s.degree, s.r0, s.r1, s.gamma, s.err, mark);
    if (t + 1 >= G) break;
  }
  c.printf("\nmean refractive index (over {} best): m = {:.3f}{:+.3f}j\n", G, p.mRe,
           p.mIm);

  c.printf("\n=== Distribution function (dV/dln r) over the best solutions ===\n");
  c.printf("key points (full grid - in --json, if requested):\n");
  c.printf("  {:>9} {:>12} {:>12} {:>12}  um3/cm3\n", "r, um", "mean", "lower",
           "upper");
  const int nr = static_cast<int>(p.nAvg.size());
  const int npts = std::min(nr, 7);
  for (int k = 0; k < npts; ++k) {
    int i = 0;
    if (npts > 1)
      i = static_cast<int>(static_cast<double>(k) * (nr - 1) / (npts - 1) + 1e-9);
    if (i >= nr) i = nr - 1;
    const double r = p.rGrid[static_cast<std::size_t>(i)];
    if (!isFinite(p.nAvg[static_cast<std::size_t>(i)])) {
      c.printf("  r = {:9.4g} um,  dV/dln r = no coverage\n", r);
      continue;
    }
    const double lo = p.nLow[static_cast<std::size_t>(i)];
    const double hi = p.nHigh[static_cast<std::size_t>(i)];
    c.printf("  {:9.4g} {:12.4g} {:12.4g} {:12.4g}\n", r,
             p.nAvg[static_cast<std::size_t>(i)] / kCm3PerM3, lo / kCm3PerM3,
             hi / kCm3PerM3);
  }
  c.printf("  (lower/upper - min/max over the G = {} best solutions covering "
           "r, before smoothing)\n",
           G);

  reportCumulativeVolume(p.vCum, p.rGrid, sols.monotone, c);

  c.printf("\n=== Channel agreement (mean solution) ===\n");
  double errAvg = 0.0;
  for (int j = 0; j < nch; ++j) {
    const double rel =
        std::abs(p.gFit[static_cast<std::size_t>(j)] - g1[static_cast<std::size_t>(j)]) /
        g1[static_cast<std::size_t>(j)] * 100.0;
    c.printf("  {:<14} g1 = {:.6g}   g = {:.6g}   |g-g1|/g1 = {:.2f}%\n",
             ch[static_cast<std::size_t>(j)].name().c_str(),
             g1[static_cast<std::size_t>(j)],
             p.gFit[static_cast<std::size_t>(j)], rel);
    errAvg += std::abs(p.gFit[static_cast<std::size_t>(j)] -
                       g1[static_cast<std::size_t>(j)]) /
              g1[static_cast<std::size_t>(j)];
  }
  errAvg /= std::max(nch, 1);
  c.printf("  Err (mean solution) = {:.1f}%\n", errAvg * 100.0);
}

void reportMoments(const Moments& m, const Console& c) {
  c.printf("\n=== Integral characteristics (estimates over the covered region) ===\n");
  c.printf("  covered radius range: {:.4g}-{:.4g} um (grid fraction: {:.0f}%)\n",
           m.RCovMinUm, m.RCovMaxUm, m.CovFrac * 100.0);
  c.printf("  number concentration N      = {:.4g} cm^-3\n", m.NCm3);
  c.printf("  volume concentration C_v    = {:.4g} um3/cm3\n", m.VolConcUm3PerCm3);
  c.printf("  mean particle volume <V>    = {:.4g} um3 ({:.4g} m3)\n", m.VolMeanUm3,
           m.VolMeanUm3 * kUm3ToM3);
  c.printf("  effective radius r_eff      = {:.4g} um\n", m.REffUm);
}

void reportModes(const Modes& m, double rSplit, ModesKind method,
                 const Console& c) {
  c.printf("\n=== Log-normal mode parameters (dV/dln r) ===\n");
  c.printf("  mode split boundary: {:g} um (--r-split)\n", rSplit);
  c.printf("  parameter estimation method: {} (--modes)\n",
           modesKindName(method));
  c.printf("  {:<8} {:>12} {:>9} {:>7}   note\n", "mode", "V, um3/cm3", "rm, um",
           "sigma");
  const char* names[3] = {"fine", "coarse", "overall"};
  const CsMode* vals[3] = {&m.fine, &m.coarse, &m.overall};
  for (int i = 0; i < 3; ++i) {
    const CsMode& v = *vals[i];
    if (v.ok) {
      const std::string note = (v.method != "fit") ? "(" + v.method + ")" : "";
      c.printf("  {:<8} {:12.4g} {:9.4g} {:7.4g}   {}\n", names[i], v.V / kCm3PerM3,
               v.Rm, v.Sigma, note.c_str());
    } else {
      c.printf("  {:<8} {:>12} {:>9} {:>7}   {}\n", names[i], "-", "-", "-",
               v.method.c_str());
    }
  }
}

void reportDepolarization(const Profile& p, const Console& c) {
  c.printf("\n=== Linear depolarization at 180 deg ===\n");
  if (p.deltaLwl.empty()) {
    c.printf("  not computed: tables have no valid S11/S22 columns\n");
    return;
  }
  for (std::size_t i = 0; i < p.deltaLwl.size(); ++i) {
    const double v = i < p.deltaL.size()
                         ? p.deltaL[i]
                         : std::numeric_limits<double>::quiet_NaN();
    if (isFinite(v))
      c.printf("  delta_l({:g} nm) = {:.4g} %\n", p.deltaLwl[i] * 1e3, v);
    else
      c.printf("  delta_l({:g} nm) = no data (no S11/S22 for the mean m)\n",
               p.deltaLwl[i] * 1e3);
  }
}

RunReporter consoleRunReporter() {
  RunReporter rep;
  rep.condition = reportCondition;
  rep.ensembleSize = reportEnsembleSize;
  rep.summary = reportSummary;
  rep.moments = reportMoments;
  rep.modes = reportModes;
  rep.depolarization = reportDepolarization;
  return rep;
}

}  // namespace csolve
