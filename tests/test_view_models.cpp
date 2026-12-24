// SPDX-License-Identifier: GPL-3.0-or-later
// Plan §7.2: pin the view-model builders (csolve::app::view::*) to the
// outputs the front-ends used to produce by hand. The test exercises every
// builder that drives either an ImPlot panel or a JSON endpoint and checks
// the ready-to-render units and masking behaviour. The CLI / web / GUI
// golden files guard the surrounding rendering step.

#include "test_util.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "csolve/app/view_models.hpp"

#include "csolve/core/args.hpp"
#include "csolve/core/common.hpp"
#include "csolve/core/service.hpp"

using namespace csolve;
using csolve::app::view::anyFinite;
using csolve::app::view::batchChannelLabels;
using csolve::app::view::coefficientsOf;
using csolve::app::view::distributionOf;
using csolve::app::view::maskNonPositive;
using csolve::app::view::toCm3;

namespace {

Profile makeDemoProfile() {
  Profile p;
  p.nr = 4;
  p.rGrid = {0.1, 0.5, 1.0, 2.0};
  p.nAvg = {1e8, 2e8, 3e8, 4e8};       // m^-3
  p.nLow = {0.9e8, 1.9e8, 2.9e8, 3.9e8};
  p.nHigh = {1.1e8, 2.1e8, 3.1e8, 4.1e8};
  p.vCum = {1.0, 2.0, 3.0, 4.0};        // m^-3
  p.nBest = {{0.8e8, 1.8e8, 2.8e8, 3.8e8}};
  p.nBestCount = 1;
  p.mRe = 1.5;
  p.mIm = -0.02;
  p.moments.NCm3 = 1e8 / kCm3PerM3;
  p.moments.VolMeanUm3 = 0.42;
  p.moments.VolConcUm3PerCm3 = 4.2;
  p.moments.REffUm = 1.0;
  p.moments.RCovMinUm = 0.05;
  p.moments.RCovMaxUm = 3.0;
  p.moments.CovFrac = 0.8;
  return p;
}

}  // namespace

TEST(ToCm3ConvertsFromPerM3) {
  const std::vector<double> in = {1e6, 5e6};
  const std::vector<double> out = toCm3(in);
  CHECK(out.size() == 2);
  CHECK_CLOSE("0", out[0], 1.0, 1e-12);
  CHECK_CLOSE("1", out[1], 5.0, 1e-12);
}

TEST(MaskNonPositiveReplacesWithNaN) {
  const std::vector<double> in = {1.0, 0.0, -1.5,
                                  std::numeric_limits<double>::infinity()};
  const std::vector<double> out = maskNonPositive(in);
  CHECK(std::isfinite(out[0]));
  CHECK(std::isnan(out[1]));
  CHECK(std::isnan(out[2]));
  CHECK(std::isnan(out[3]));
}

TEST(AnyFiniteAcceptsVectorAndNested) {
  const std::vector<double> empty;
  CHECK(!anyFinite(empty));
  // 0.0 is finite, so anyFinite must report true even with a NaN in the mix.
  CHECK(anyFinite(std::vector<double>{0.0, std::nan(""), -1.0}));
  CHECK(!anyFinite(std::vector<double>{std::nan(""),
                                       std::numeric_limits<double>::infinity()}));
  CHECK(anyFinite(std::vector<double>{0.0, 1.0}));
  const std::vector<std::vector<double>> nested = {
      {0.0, std::nan("")}, {std::nan(""), 1.0}};
  CHECK(csolve::app::view::anyFinite(nested));
  CHECK(!csolve::app::view::anyFinite(std::vector<std::vector<double>>{
      {std::nan(""), std::nan("")}, {std::nan(""), std::nan("")}}));
}

TEST(DistributionViewUnitsAndMasking) {
  const Profile p = makeDemoProfile();
  // Truth has a zero at index 3 — with logY the builder masks it to NaN.
  const std::vector<double> truth = {0.0, 0.0, 0.0, 0.0};
  auto v = distributionOf(p, truth, /*logY=*/true, /*showBest=*/true, /*maxBest=*/5);
  CHECK(v.n == 4);
  CHECK(!v.empty);
  CHECK(v.rGrid.size() == 4);
  // mean/raw are in µm³/cm³ (divided by 1e6).
  CHECK_CLOSE("mean[0]", v.mean[0], p.nAvg[0] / 1e6, 1e-12);
  CHECK_CLOSE("raw[0]", v.raw[0], p.nAvg[0] / 1e6, 1e-12);
  // vcum preserved in m^-3 (legacy web UI units).
  CHECK_CLOSE("vcum[0]", v.vCum[0], p.vCum[0], 1e-12);
  // logY masks non-positive truth.
  CHECK(v.truth.size() == 4);
  for (double x : v.truth) CHECK(std::isnan(x));
  CHECK(v.bestCurves.size() == 1);
  CHECK_CLOSE("best[0]", v.bestCurves[0][0], p.nBest[0][0] / 1e6, 1e-12);
  CHECK_CLOSE("mRe", v.mRe, 1.5, 1e-12);
  CHECK_CLOSE("mIm", v.mIm, -0.02, 1e-12);
}

TEST(DistributionViewBestLimit) {
  Profile p = makeDemoProfile();
  p.nBest = {{1e8, 1e8, 1e8, 1e8}, {2e8, 2e8, 2e8, 2e8}, {3e8, 3e8, 3e8, 3e8}};
  auto v = distributionOf(p, {}, /*logY=*/false, /*showBest=*/true, /*maxBest=*/2);
  CHECK(v.bestCurves.size() == 2);
  CHECK(v.bestCount == 2);
}

TEST(DistributionViewShowBestOff) {
  const Profile p = makeDemoProfile();
  auto v = distributionOf(p, {}, false, false, 5);
  CHECK(v.bestCount == -1);
  CHECK(v.bestCurves.empty());
}

TEST(CoefficientsViewMaskingAndResiduals) {
  Profile p;
  p.gFit = {1.0, 2.0, 0.0};
  const std::vector<double> g1 = {1.1, 1.0, 0.0};   // third pair is 0/0 → NaN
  const std::vector<std::string> labels = {"β 450 нм", "β 550 нм", "α 670 нм"};
  auto v = coefficientsOf(p, g1, labels, /*logY=*/true);
  CHECK(v.labels.size() == 3);
  CHECK(v.measured.size() == 3);
  CHECK(v.fitted.size() == 3);
  CHECK(v.residuals.size() == 3);
  // logY + zero measurement → NaN, NaN, NaN
  CHECK(std::isnan(v.measured[2]));
  CHECK(std::isnan(v.fitted[2]));
  // Residual 0 = |1.0 - 1.1| / 1.1 * 100 ≈ 9.0909%.
  CHECK_CLOSE("residual[0]", v.residuals[0], 9.090909090909, 1e-9);
  CHECK(std::isnan(v.residuals[2]));
}

TEST(BatchChannelLabelsPreferName) {
  BatchResult b;
  BatchChannel c1;
  c1.name = "Канал 1";
  c1.kind = ChKind::Beta;
  BatchChannel c2;
  c2.kind = ChKind::Alpha;
  c2.wlUm = 0.55;
  b.input.ch = {c1, c2};
  const auto labels = batchChannelLabels(b);
  CHECK(labels.size() == 2);
  CHECK(labels[0] == "Канал 1");
  // α + formatG6(550) + " нм"
  CHECK(labels[1].find("α ") == 0);
  CHECK(labels[1].find(" нм") != std::string::npos);
}
