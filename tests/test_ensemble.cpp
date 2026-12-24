// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// Direct tests for distAt/ensembleAverage (src/ensemble.cpp): both basis
// geometries, coverage bookkeeping and the sphere-fraction (mix) handling.
#include <cmath>
#include <limits>
#include <vector>

#include "csolve/core/ensemble.hpp"
#include "test_util.hpp"

using namespace csolve;

namespace {

double nan() { return std::numeric_limits<double>::quiet_NaN(); }

Geom binsGeom() {
  Geom g;
  g.kind = BasisKind::Bins;
  g.binEdges = {1, 2, 4};
  g.invBinW = {1.0, 0.5};
  return g;
}

// Quadratic B-splines on the clamped knot vector {0,0,0,1,2,2,2}: at t = 1
// the basis values are {0, 1/2, 1/2, 0}.
Geom splineGeom() {
  Geom g;
  g.kind = BasisKind::Spline;
  g.degree = 2;
  g.knots = {0, 0, 0, 1, 2, 2, 2};
  g.interiorOnly = false;
  g.nUnknown = 4;
  return g;
}

}  // namespace

TEST(DistAtBins) {
  const Geom g = binsGeom();
  Solution s;
  s.r0 = 1;
  s.r1 = 4;
  s.C = {2, 6};

  CHECK_CLOSE("bin0 interior", distAt(s, g, 1.5), 2.0, 1e-12);
  CHECK_CLOSE("bin1 interior", distAt(s, g, 3.0), 3.0, 1e-12);
  CHECK_CLOSE("left edge", distAt(s, g, 1.0), 2.0, 1e-12);
  // The shared edge belongs to the right bin: 6 * 0.5 = 3.
  CHECK_CLOSE("inner edge", distAt(s, g, 2.0), 3.0, 1e-12);
  CHECK_CLOSE("right edge", distAt(s, g, 4.0), 3.0, 1e-12);
  CHECK_CLOSE("below window", distAt(s, g, 0.5), 0.0, 0.0);
  CHECK_CLOSE("above window", distAt(s, g, 5.0), 0.0, 0.0);
  CHECK_CLOSE("outside edges", distAt(s, g, 4.5), 0.0, 0.0);

  // Bin index past the end of C is treated as zero.
  Solution shortC;
  shortC.r0 = 1;
  shortC.r1 = 4;
  shortC.C = {2};
  CHECK_CLOSE("short C covered", distAt(shortC, g, 1.5), 2.0, 1e-12);
  CHECK_CLOSE("short C past end", distAt(shortC, g, 3.0), 0.0, 0.0);
}

TEST(DistAtSpline) {
  Geom g = splineGeom();
  Solution s;
  s.r0 = 0;
  s.r1 = 2;
  s.C = {0, 2, 4, 0};
  CHECK_CLOSE("mid knot", distAt(s, g, 1.0), 3.0, 1e-12);

  // Partition of unity: all coefficients equal 1 -> value 1 inside.
  Solution one;
  one.r0 = 0;
  one.r1 = 2;
  one.C = {1, 1, 1, 1};
  CHECK_CLOSE("unity at 0.5", distAt(one, g, 0.5), 1.0, 1e-12);
  CHECK_CLOSE("unity at 1.7", distAt(one, g, 1.7), 1.0, 1e-12);
  CHECK_CLOSE("unity at 0", distAt(one, g, 0.0), 1.0, 1e-12);
  CHECK_CLOSE("outside window", distAt(one, g, 3.0), 0.0, 0.0);

  // interiorOnly drops the first basis function (zero boundary condition).
  g.interiorOnly = true;
  g.nUnknown = 3;
  Solution s2;
  s2.r0 = 0;
  s2.r1 = 2;
  s2.C = {2, 4, 8};
  CHECK_CLOSE("interior only", distAt(s2, g, 1.0), 3.0, 1e-12);
}

TEST(EnsembleAverageCoverage) {
  const std::vector<Geom> geom = {binsGeom()};
  Solutions sols;
  sols.n = 2;
  Solution s0;
  s0.geomIndex = 0;
  s0.r0 = 1;
  s0.r1 = 4;
  s0.C = {2, 6};
  s0.mRe = 1.5;
  s0.mIm = 0.1;
  Solution s1;
  s1.geomIndex = 0;
  s1.r0 = 2;
  s1.r1 = 4;
  s1.C = {10, 2};
  s1.mRe = 1.3;
  s1.mIm = -0.1;
  sols.sol = {s0, s1};

  // distAt: s0 = {2, 3, 3, 0}, s1 = {0, 1, 1, 0} on this grid.
  const std::vector<double> rGrid = {1, 2, 3, 5};
  const EnsembleResult e = ensembleAverage(sols, 10, geom, rGrid, true);

  CHECK(e.mat.size() == 2);
  CHECK(e.mat[0].size() == 4);
  CHECK_CLOSE("avg r=1", e.avg[0], 2.0, 1e-12);
  CHECK_CLOSE("avg r=2", e.avg[1], 2.0, 1e-12);
  CHECK_CLOSE("avg r=3", e.avg[2], 2.0, 1e-12);
  CHECK(std::isnan(e.avg[3]));
  CHECK_CLOSE("count r=1", e.count[0], 1.0, 0.0);
  CHECK_CLOSE("count r=2", e.count[1], 2.0, 0.0);
  CHECK_CLOSE("count r=5", e.count[3], 0.0, 0.0);
  CHECK_CLOSE("low r=1", e.low[0], 2.0, 1e-12);
  CHECK_CLOSE("high r=1", e.high[0], 2.0, 1e-12);
  CHECK_CLOSE("low r=2", e.low[1], 1.0, 1e-12);
  CHECK_CLOSE("high r=2", e.high[1], 3.0, 1e-12);
  CHECK(std::isnan(e.low[3]) && std::isnan(e.high[3]));
  CHECK_CLOSE("mRe mean", e.mRe, 1.4, 1e-12);
  CHECK_CLOSE("mIm mean", e.mIm, 0.0, 1e-12);
  CHECK_CLOSE("mat0 r=1", e.mat[0][0], 2.0, 1e-12);
  CHECK_CLOSE("mat0 r=5", e.mat[0][3], 0.0, 0.0);
  CHECK_CLOSE("mat1 r=1", e.mat[1][0], 0.0, 0.0);
  CHECK_CLOSE("mat1 r=2", e.mat[1][1], 1.0, 1e-12);
  CHECK(!e.mix);
  CHECK(std::isnan(e.sfracMean));
  CHECK(std::isnan(e.sfracLow));
  CHECK(std::isnan(e.sfracHigh));

  // nBest limits the ensemble to the first solution.
  const EnsembleResult e1 = ensembleAverage(sols, 1, geom, rGrid, false);
  CHECK(e1.mat.empty());
  CHECK_CLOSE("one-best avg r=2", e1.avg[1], 3.0, 1e-12);
  CHECK_CLOSE("one-best count r=2", e1.count[1], 1.0, 0.0);
  CHECK_CLOSE("one-best low r=2", e1.low[1], 3.0, 1e-12);
}

TEST(EnsembleAverageSfrac) {
  const std::vector<Geom> geom = {binsGeom()};
  const std::vector<double> rGrid = {3};
  Solutions sols;
  sols.n = 2;

  Solution s0;
  s0.geomIndex = 0;
  s0.r0 = 1;
  s0.r1 = 4;
  s0.C = {2, 6};
  s0.sfrac = 0.3;
  Solution s1;
  s1.geomIndex = 0;
  s1.r0 = 1;
  s1.r1 = 4;
  s1.C = {2, 6};
  s1.sfrac = 0.5;
  sols.sol = {s0, s1};

  EnsembleResult e = ensembleAverage(sols, 2, geom, rGrid, false);
  CHECK(e.mix);
  CHECK_CLOSE("sfrac mean", e.sfracMean, 0.4, 1e-12);
  CHECK_CLOSE("sfrac low", e.sfracLow, 0.3, 1e-12);
  CHECK_CLOSE("sfrac high", e.sfracHigh, 0.5, 1e-12);

  // NaN sfrac entries are ignored; the flag follows the finite ones.
  sols.sol[1].sfrac = nan();
  e = ensembleAverage(sols, 2, geom, rGrid, false);
  CHECK(e.mix);
  CHECK_CLOSE("sfrac mean one", e.sfracMean, 0.3, 1e-12);
  CHECK_CLOSE("sfrac low one", e.sfracLow, 0.3, 1e-12);
  CHECK_CLOSE("sfrac high one", e.sfracHigh, 0.3, 1e-12);

  sols.sol[0].sfrac = nan();
  e = ensembleAverage(sols, 2, geom, rGrid, false);
  CHECK(!e.mix);
  CHECK(std::isnan(e.sfracMean));
  CHECK(std::isnan(e.sfracLow));
  CHECK(std::isnan(e.sfracHigh));
}

TEST(EnsembleAverageMixedGeom) {
  // geomIndex routes each solution to its own geometry.
  std::vector<Geom> geom = {splineGeom(), binsGeom()};
  Solutions sols;
  sols.n = 2;
  Solution sp;
  sp.geomIndex = 0;
  sp.r0 = 0;
  sp.r1 = 2;
  sp.C = {0, 2, 4, 0};
  sp.mRe = 1.0;
  Solution sb;
  sb.geomIndex = 1;
  sb.r0 = 1;
  sb.r1 = 4;
  sb.C = {2, 6};
  sb.mRe = 2.0;
  sols.sol = {sp, sb};

  const std::vector<double> rGrid = {1, 3};
  const EnsembleResult e = ensembleAverage(sols, 2, geom, rGrid, true);
  // r=1: spline 3.0 and bins 2.0; r=3: only the bins solution covers.
  CHECK_CLOSE("mixed avg r=1", e.avg[0], 2.5, 1e-12);
  CHECK_CLOSE("mixed avg r=3", e.avg[1], 3.0, 1e-12);
  CHECK_CLOSE("mixed count r=3", e.count[1], 1.0, 0.0);
  CHECK_CLOSE("mixed mat spline", e.mat[0][0], 3.0, 1e-12);
  CHECK_CLOSE("mixed mat bins", e.mat[1][1], 3.0, 1e-12);
  CHECK_CLOSE("mixed mRe", e.mRe, 1.5, 1e-12);
}
