// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// Characterization (golden) tests for the plain-text console report in
// src/report.cpp. The exact output is pinned so refactoring of the report
// code cannot silently change what users see.
#include <cmath>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/render/report.hpp"
#include "test_util.hpp"

using namespace csolve;

namespace {

// Compares captured report text against the golden text. On mismatch the
// failure message shows both texts with |...| line delimiters so trailing
// whitespace differences are visible.
void checkText(const std::string& got, const std::string& want) {
  if (got == want) return;
  auto visible = [](const std::string& s) {
    std::string out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
      const std::size_t nl = s.find('\n', pos);
      if (nl == std::string::npos) {
        out += "|" + s.substr(pos) + "|\n";
        break;
      }
      out += "|" + s.substr(pos, nl - pos) + "|\n";
      pos = nl + 1;
    }
    return out;
  };
  const std::string msg = "report text mismatch\n--- got ---\n" + visible(got) +
                          "--- want ---\n" + visible(want);
  test::fail(msg.c_str(), __FILE__, __LINE__);
}

struct Capture {
  std::ostringstream so, se;
  Console con{so, se, false};
  [[nodiscard]] std::string out() const { return so.str(); }
};

double nan() { return std::numeric_limits<double>::quiet_NaN(); }

}  // namespace

TEST(ReportConditionText) {
  Design d;
  d.nM = 2;
  d.nW = 2;
  d.monotone = true;
  d.cond = {1, 2, 3, 4};
  d.degree = {1, 2};
  d.r0 = {0.5, 0.25};
  d.r1 = {4, 8};

  {
    Capture cap;
    reportCondition(d, cap.con);
    checkText(cap.out(),
              "A condition number (max over m, by window): min 3, median 4, "
              "max 4; worst window r0 = 0.25 um, r1 = 8 um\n");
  }
  {
    d.monotone = false;
    Capture cap;
    reportCondition(d, cap.con);
    checkText(cap.out(),
              "A condition number (max over m, by window): min 3, median 4, "
              "max 4; worst window r0 = 0.25 um, r1 = 8 um, degree 2\n");
  }
  {
    // NaN condition entries count as infinity; worst window becomes #0.
    d.monotone = true;
    d.cond = {nan(), 2, 3, 4};
    Capture cap;
    reportCondition(d, cap.con);
    checkText(cap.out(),
              "A condition number (max over m, by window): min 4, median inf, "
              "max inf; worst window r0 = 0.5 um, r1 = 4 um\n");
  }
  {
    Design empty;
    Capture cap;
    reportCondition(empty, cap.con);
    checkText(cap.out(), "");
  }
}

TEST(ReportEnsembleSizeText) {
  {
    Args a;
    a.best = 2.0;
    Capture cap;
    reportEnsembleSize(a, 10, cap.con);
    checkText(cap.out(), "solutions found: 10; averaging over G = 2\n");
  }
  {
    Args a;
    a.best = 0.5;
    Capture cap;
    reportEnsembleSize(a, 10, cap.con);
    checkText(cap.out(),
              "solutions found: 10; averaging over G = 5 (fraction "
              "--best=0.5)\n");
  }
  {
    // Fraction rounds to zero: the ensemble is clamped to one solution.
    Args a;
    a.best = 0.05;
    Capture cap;
    reportEnsembleSize(a, 3, cap.con);
    checkText(cap.out(),
              "solutions found: 3; averaging over G = 1 (fraction "
              "--best=0.05)\n");
  }
}

TEST(ReportMomentsText) {
  Moments m;
  m.NCm3 = 100;
  m.VolMeanUm3 = 1;
  m.VolConcUm3PerCm3 = 1e-4;
  m.REffUm = 0.5;
  m.RCovMinUm = 0.1;
  m.RCovMaxUm = 5;
  m.CovFrac = 0.75;
  Capture cap;
  reportMoments(m, cap.con);
  checkText(cap.out(),
            "\n=== Integral characteristics (estimates over the covered "
            "region) ===\n"
            "  covered radius range: 0.1-5 um (grid fraction: 75%)\n"
            "  number concentration N      = 100 cm^-3\n"
            "  volume concentration C_v    = 0.0001 um3/cm3\n"
            "  mean particle volume <V>    = 1 um3 (1e-18 m3)\n"
            "  effective radius r_eff      = 0.5 um\n");
}

TEST(ReportModesText) {
  Modes m;
  m.fine.V = 2e6;
  m.fine.Rm = 0.15;
  m.fine.Sigma = 1.6;
  m.fine.ok = true;
  m.fine.method = "fit";
  m.coarse.V = 3e6;
  m.coarse.Rm = 0.25;
  m.coarse.Sigma = 1.8;
  m.coarse.ok = true;
  m.coarse.method = "fit";
  m.overall.ok = false;
  m.overall.method = "stat";

  Capture cap;
  reportModes(m, 0.5, ModesKind::Auto, cap.con);
  checkText(cap.out(),
            "\n=== Log-normal mode parameters (dV/dln r) ===\n"
            "  mode split boundary: 0.5 um (--r-split)\n"
            "  parameter estimation method: auto (--modes)\n"
            "  mode       V, um3/cm3    rm, um   sigma   note\n"
            "  fine                2      0.15     1.6   \n"
            "  coarse              3      0.25     1.8   \n"
            "  overall             -         -       -   stat\n");

  // A successful mode fitted by a non-"fit" method shows the method note.
  m.overall.V = 5e6;
  m.overall.Rm = 0.35;
  m.overall.Sigma = 1.7;
  m.overall.ok = true;
  Capture cap2;
  reportModes(m, 0.5, ModesKind::Stat, cap2.con);
  checkText(cap2.out(),
            "\n=== Log-normal mode parameters (dV/dln r) ===\n"
            "  mode split boundary: 0.5 um (--r-split)\n"
            "  parameter estimation method: stat (--modes)\n"
            "  mode       V, um3/cm3    rm, um   sigma   note\n"
            "  fine                2      0.15     1.6   \n"
            "  coarse              3      0.25     1.8   \n"
            "  overall             5      0.35     1.7   (stat)\n");
}

TEST(ReportDepolarizationText) {
  Profile p;
  {
    Capture cap;
    reportDepolarization(p, cap.con);
    checkText(cap.out(),
              "\n=== Linear depolarization at 180 deg ===\n"
              "  not computed: tables have no valid S11/S22 columns\n");
  }
  {
    // deltaL shorter than deltaLwl: missing entries report "no data".
    p.deltaLwl = {0.5, 1.0, 2.0};
    p.deltaL = {2.5, nan()};
    Capture cap;
    reportDepolarization(p, cap.con);
    checkText(cap.out(),
              "\n=== Linear depolarization at 180 deg ===\n"
              "  delta_l(500 nm) = 2.5 %\n"
              "  delta_l(1000 nm) = no data (no S11/S22 for the mean m)\n"
              "  delta_l(2000 nm) = no data (no S11/S22 for the mean m)\n");
  }
}

TEST(ReportCumulativeVolumeText) {
  {
    Capture cap;
    reportCumulativeVolume({}, {}, true, cap.con);
    checkText(cap.out(), "");
  }
  {
    // nr = 8 samples 7 points at indices 0,1,2,3,4,5,7 (index 6 is skipped).
    std::vector<double> vCum, rGrid;
    for (int i = 0; i < 8; ++i) {
      vCum.push_back(static_cast<double>(i + 1) * 1e6);
      rGrid.push_back(0.5 + 0.5 * static_cast<double>(i));
    }
    Capture cap;
    reportCumulativeVolume(vCum, rGrid, true, cap.con);
    checkText(cap.out(),
              "\n=== Cumulative volume V(r) = int dV/dln r' dln r' ===\n"
              "  total over the covered range V(r_end) = 8 um3/cm3\n"
              "  monotone: yes (V(r) does not decrease)\n"
              "  r =       0.5 um,  V(r) = 1 um3/cm3\n"
              "  r =         1 um,  V(r) = 2 um3/cm3\n"
              "  r =       1.5 um,  V(r) = 3 um3/cm3\n"
              "  r =         2 um,  V(r) = 4 um3/cm3\n"
              "  r =       2.5 um,  V(r) = 5 um3/cm3\n"
              "  r =         3 um,  V(r) = 6 um3/cm3\n"
              "  r =         4 um,  V(r) = 8 um3/cm3\n");
  }
  {
    // One decreasing step: reported as a fraction of the total.
    const std::vector<double> vCum = {0, 2e6, 1.5e6, 3e6};
    const std::vector<double> rGrid = {1, 2, 3, 4};
    Capture cap;
    reportCumulativeVolume(vCum, rGrid, true, cap.con);
    checkText(cap.out(),
              "\n=== Cumulative volume V(r) = int dV/dln r' dln r' ===\n"
              "  total over the covered range V(r_end) = 3 um3/cm3\n"
              "  monotone: 1 decreasing step(s), worst = -0.167 of the "
              "total\n"
              "  r =         1 um,  V(r) = 0 um3/cm3\n"
              "  r =         2 um,  V(r) = 2 um3/cm3\n"
              "  r =         3 um,  V(r) = 1.5 um3/cm3\n"
              "  r =         4 um,  V(r) = 3 um3/cm3\n");
  }
  {
    // Non-finite points are skipped; no monotone block without the flag.
    const std::vector<double> vCum = {nan(), 1e6};
    const std::vector<double> rGrid = {1, 2};
    Capture cap;
    reportCumulativeVolume(vCum, rGrid, false, cap.con);
    checkText(cap.out(),
              "\n=== Cumulative volume V(r) = int dV/dln r' dln r' ===\n"
              "  total over the covered range V(r_end) = 1 um3/cm3\n"
              "  r =         2 um,  V(r) = 1 um3/cm3\n");
  }
}

TEST(ReportSummaryText) {
  Args a;
  a.best = 2;

  Solutions sols;
  sols.monotone = true;
  sols.n = 3;
  Solution s0;
  s0.mRe = 1.5;
  s0.mIm = -0.25;
  s0.bins = 6;
  s0.r0 = 0.5;
  s0.r1 = 4;
  s0.gamma = 0.02;
  s0.err = 0.0125;
  Solution s1;
  s1.mRe = 1.625;
  s1.mIm = 0.5;
  s1.bins = 5;
  s1.r0 = 0.75;
  s1.r1 = 3;
  s1.gamma = 0.04;
  s1.err = 0.025;
  sols.sol = {s0, s1, Solution{}};

  std::vector<Channel> ch(2);
  ch[0].kind = ChKind::Beta;
  ch[0].wlUm = 0.532;
  ch[1].kind = ChKind::Alpha;
  ch[1].wlUm = 1.064;
  const std::vector<double> g1 = {0.01, 0.02};

  Profile p;
  p.mRe = 1.563;
  p.mIm = -0.125;
  p.rGrid = {0.5, 1, 2, 4};
  p.nAvg = {2e6, 4e6, nan(), 1e6};
  p.nLow = {1e6, 2e6, 0, 0.5e6};
  p.nHigh = {3e6, 6e6, 0, 1.5e6};
  p.gFit = {0.011, 0.018};

  Capture cap;
  reportSummary(a, sols, g1, ch, p, cap.con);
  checkText(cap.out(),
            "\n=== Solution ensemble (scan over m, r0, r1) ===\n"
            "rank             m   bins    r0, um    r1, um      gamma       "
            "Err\n"
            "   1  1.500 -0.250j      6       0.5         4       0.02   "
            "0.01250 <--\n"
            "   2  1.625 +0.500j      5      0.75         3       0.04   "
            "0.02500\n"
            "\nmean refractive index (over 2 best): m = 1.563-0.125j\n"
            "\n=== Distribution function (dV/dln r) over the best solutions "
            "===\n"
            "key points (full grid - in --json, if requested):\n"
            "      r, um         mean        lower        upper  um3/cm3\n"
            "        0.5            2            1            3\n"
            "          1            4            2            6\n"
            "  r =         2 um,  dV/dln r = no coverage\n"
            "          4            1          0.5          1.5\n"
            "  (lower/upper - min/max over the G = 2 best solutions covering "
            "r, before smoothing)\n"
            "\n=== Channel agreement (mean solution) ===\n"
            "  beta(532 nm)   g1 = 0.01   g = 0.011   |g-g1|/g1 = 10.00%\n"
            "  alpha(1064 nm) g1 = 0.02   g = 0.018   |g-g1|/g1 = 10.00%\n"
            "  Err (mean solution) = 10.0%\n");
}

TEST(ReportSummarySplineText) {
  // Non-monotone header/row formats and a single-solution ensemble.
  Args a;
  a.best = 1;

  Solutions sols;
  sols.monotone = false;
  sols.n = 1;
  Solution s0;
  s0.mRe = 1.5;
  s0.mIm = -0.25;
  s0.degree = 2;
  s0.r0 = 0.5;
  s0.r1 = 4;
  s0.gamma = 0.02;
  s0.err = 0.0125;
  sols.sol = {s0};

  std::vector<Channel> ch(1);
  ch[0].kind = ChKind::Beta;
  ch[0].wlUm = 0.532;
  const std::vector<double> g1 = {0.01};

  Profile p;
  p.mRe = 1.5;
  p.mIm = -0.25;
  p.rGrid = {1};
  p.nAvg = {2e6};
  p.nLow = {1e6};
  p.nHigh = {3e6};
  p.gFit = {0.01};

  Capture cap;
  reportSummary(a, sols, g1, ch, p, cap.con);
  checkText(cap.out(),
            "\n=== Solution ensemble (scan over m, r0, r1) ===\n"
            "rank             m  degree    r0, um    r1, um      gamma       "
            "Err\n"
            "   1  1.500 -0.250j       2       0.5         4       0.02   "
            "0.01250 <--\n"
            "\nmean refractive index (over 1 best): m = 1.500-0.250j\n"
            "\n=== Distribution function (dV/dln r) over the best solutions "
            "===\n"
            "key points (full grid - in --json, if requested):\n"
            "      r, um         mean        lower        upper  um3/cm3\n"
            "          1            2            1            3\n"
            "  (lower/upper - min/max over the G = 1 best solutions covering "
            "r, before smoothing)\n"
            "\n=== Channel agreement (mean solution) ===\n"
            "  beta(532 nm)   g1 = 0.01   g = 0.01   |g-g1|/g1 = 0.00%\n"
            "  Err (mean solution) = 0.0%\n");
}
