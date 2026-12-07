// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "ensemble.hpp"

#include <cmath>
#include <limits>

#include "common.hpp"

namespace csolve {

double distAt(const Solution& s, const Geom& g, double r) {
  if (r < s.r0 || r > s.r1) return 0.0;
  if (g.kind == BasisKind::Bins) {
    const int k = binIndexAt(g.binEdges, r);
    if (k < 0 || k >= static_cast<int>(s.C.size())) return 0.0;
    return s.C[static_cast<std::size_t>(k)] * g.invBinW[static_cast<std::size_t>(k)];
  }
  double N[17] = {0.0};
  const int span = bsplineLocalSpan(g.knots, g.degree, r, N);
  if (span < 0) return 0.0;
  const int p = g.degree;
  const int off = g.interiorOnly ? 1 : 0;
  double sum = 0.0;
  for (int i = 0; i < g.nUnknown; ++i) {
    const int j = off + i - (span - p);  // position within the local span
    const double val = (j >= 0 && j <= p) ? N[j] : 0.0;
    sum += s.C[static_cast<std::size_t>(i)] * val;
  }
  return sum;
}

EnsembleResult ensembleAverage(const Solutions& sols, int nBest,
                               const std::vector<Geom>& geom,
                               const std::vector<double>& rGrid, bool wantMat) {
  EnsembleResult out;
  int G = std::max(nBest, 1);
  if (G > sols.n) G = sols.n;
  const int nr = static_cast<int>(rGrid.size());

  std::vector<double> total(static_cast<std::size_t>(nr), 0.0);
  out.count.assign(static_cast<std::size_t>(nr), 0.0);
  out.low.assign(static_cast<std::size_t>(nr), std::numeric_limits<double>::infinity());
  out.high.assign(static_cast<std::size_t>(nr), -std::numeric_limits<double>::infinity());
  if (wantMat) out.mat.resize(static_cast<std::size_t>(G));
  for (int t = 0; t < G; ++t)
    if (wantMat) out.mat[static_cast<std::size_t>(t)].resize(static_cast<std::size_t>(nr));

  double sfracSum = 0.0;
  int sfracCnt = 0;
  for (int t = 0; t < G; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    const Geom& g = geom[static_cast<std::size_t>(s.geomIndex)];
    for (int i = 0; i < nr; ++i) {
      const double v = distAt(s, g, rGrid[static_cast<std::size_t>(i)]);
      if (wantMat) out.mat[static_cast<std::size_t>(t)][static_cast<std::size_t>(i)] = v;
      if (rGrid[static_cast<std::size_t>(i)] >= s.r0 &&
          rGrid[static_cast<std::size_t>(i)] <= s.r1) {
        total[static_cast<std::size_t>(i)] += v;
        out.count[static_cast<std::size_t>(i)] += 1.0;
        out.low[static_cast<std::size_t>(i)] = std::min(out.low[static_cast<std::size_t>(i)], v);
        out.high[static_cast<std::size_t>(i)] = std::max(out.high[static_cast<std::size_t>(i)], v);
      }
    }
    out.mRe += s.mRe;
    out.mIm += s.mIm;
    if (isFinite(s.sfrac)) {
      out.mix = true;
      out.sfracLow = std::isnan(out.sfracLow) ? s.sfrac : std::min(out.sfracLow, s.sfrac);
      out.sfracHigh = std::isnan(out.sfracHigh) ? s.sfrac : std::max(out.sfracHigh, s.sfrac);
      sfracSum += s.sfrac;
      ++sfracCnt;
    }
  }
  if (G > 0) {
    out.mRe /= G;
    out.mIm /= G;
  }
  if (sfracCnt > 0) {
    out.mix = true;
    out.sfracMean = sfracSum / sfracCnt;
  } else {
    out.mix = false;
    out.sfracMean = std::numeric_limits<double>::quiet_NaN();
    out.sfracLow = std::numeric_limits<double>::quiet_NaN();
    out.sfracHigh = std::numeric_limits<double>::quiet_NaN();
  }

  out.avg.assign(static_cast<std::size_t>(nr), std::numeric_limits<double>::quiet_NaN());
  for (int i = 0; i < nr; ++i) {
    if (out.count[static_cast<std::size_t>(i)] > 0) {
      out.avg[static_cast<std::size_t>(i)] =
          total[static_cast<std::size_t>(i)] / out.count[static_cast<std::size_t>(i)];
    } else {
      out.low[static_cast<std::size_t>(i)] = std::numeric_limits<double>::quiet_NaN();
      out.high[static_cast<std::size_t>(i)] = std::numeric_limits<double>::quiet_NaN();
    }
  }
  return out;
}

}  // namespace csolve
