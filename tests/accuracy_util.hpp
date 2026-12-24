// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Shared machinery for the retrieval-accuracy validation protocol
// (tests/test_accuracy.cpp): canonical aerosol cases A/B/C, analytic
// log-normal moments, the forward problem through interpolated cross
// sections, the inversion pipeline on real table bases, and summary
// statistics over noisy realizations.
//
// Conventions:
//  - ModeSpec::s is the ln(geometric std dev) of dV/dlnr, ModeSpec::rg is
//    its median radius (r_m), ModeSpec::vol the total volume concentration
//    in um3/cm3 (the csolve::lognormalVolume convention: sigma_g = e^s).
//  - The forward problem interpolates cross sections at the true m
//    (off-grid), while the inversion scans the discrete m grid of the base:
//    the retrieved m error therefore includes the grid quantization.
//  - Retrieved vs true moments are compared on the profile grid with the
//    retrieval's finite mask (like-for-like coverage).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/core/common.hpp"
#include "csolve/core/console.hpp"
#include "csolve/core/design.hpp"
#include "csolve/core/inverse.hpp"
#include "csolve/core/kernels.hpp"
#include "csolve/core/profile.hpp"
#include "csolve/core/service.hpp"
#include "csolve/core/stats.hpp"
#include "csolve/data/tables.hpp"

namespace accuracy {

// ---------------------------------------------------------------------------
// Canonical cases (EARLINET-style validation protocol).
// ---------------------------------------------------------------------------

// One log-normal mode of dV/dlnr.
struct ModeSpec {
  double vol;  // total volume concentration, um3/cm3
  double rg;   // median radius r_m, um
  double s;    // ln(sigma_g)
};

struct CaseSpec {
  std::string name;
  std::vector<ModeSpec> modes;
  double mRe = 0.0, mIm = 0.0;
  double rSplit = 0.5;
};

inline CaseSpec caseA() {
  // Fine-mode smoke: narrow mode, sensitive to the r0 window choice.
  return {"A", {{40.0, 0.15, 0.4}}, 1.50, 0.007};
}

inline CaseSpec caseB() {
  // Urban aerosol: baseline case of the canonical scheme.
  return {"B", {{40.0, 0.20, 0.5}}, 1.45, 0.004};
}

inline CaseSpec caseC() {
  // Bimodal, V_fine:V_coarse = 1:4: the two-mode recovery test.
  return {"C", {{8.0, 0.15, 0.5}, {32.0, 1.5, 0.5}}, 1.45, 0.003};
}

inline std::vector<CaseSpec> allCases() { return {caseA(), caseB(), caseC()}; }

// dV/dlnr of the case distribution at r [um], in um3/m3 (the nAvg
// convention of csolve::sizeMoments).
inline double distDvDlnr(const CaseSpec& c, double r) {
  double f = 0.0;
  for (const ModeSpec& m : c.modes)
    f += csolve::lognormalVolume(r, m.vol * csolve::kCm3PerM3, m.rg,
                                 std::exp(m.s));
  return f;
}

// Analytic moments of the log-normal mixture (generator self-check):
//   V = sum v_m,  S = sum 3 v_m/rg_m * e^{s_m^2/2},
//   N = sum 3 v_m/(4 pi) * rg_m^-3 * e^{9 s_m^2/2},  r_eff = 3 V / S.
struct TrueMoments {
  double vUm3Cm3 = 0.0;  // V [um3/cm3]
  double nCm3 = 0.0;     // N [1/cm3]
  double sUm2Cm3 = 0.0;  // S [um2/cm3]
  double rEffUm = 0.0;   // r_eff [um]
};

inline TrueMoments analyticMoments(const CaseSpec& c) {
  TrueMoments t;
  for (const ModeSpec& m : c.modes) {
    const double s2 = m.s * m.s;
    t.vUm3Cm3 += m.vol;
    t.nCm3 += 3.0 * m.vol / (4.0 * csolve::kPi) *
              std::pow(m.rg, -3.0) * std::exp(4.5 * s2);
    t.sUm2Cm3 += 3.0 * m.vol / m.rg * std::exp(0.5 * s2);
  }
  t.rEffUm = 3.0 * t.vUm3Cm3 / t.sUm2Cm3;
  return t;
}

// Surface area concentration S = int 4 pi r^2 dN = int 3 f / r^2 dr.
// `f` is dV/dlnr in um3/m3; returns S in um2/cm3.
inline double surfaceConc(const std::vector<double>& f,
                          const std::vector<double>& rGrid) {
  std::vector<double> s(f.size());
  for (std::size_t i = 0; i < f.size(); ++i) {
    double v = f[i];
    if (!csolve::isFinite(v) || v < 0) v = 0.0;
    const double r = rGrid[i];
    s[i] = 3.0 * v / (r * r);
  }
  return csolve::trapz(s, rGrid) / csolve::kCm3PerM3;
}

// Distribution on `rGrid` masked like the retrieval profile: points where
// `nAvg` is not finite are truth-zero (sizeMoments zero-fills NaN, so both
// sides then integrate over identical coverage).
inline std::vector<double> maskedTruth(const CaseSpec& c,
                                       const std::vector<double>& rGrid,
                                       const std::vector<double>& nAvg) {
  std::vector<double> f(rGrid.size());
  for (std::size_t i = 0; i < rGrid.size(); ++i)
    f[i] = csolve::isFinite(nAvg[i]) ? distDvDlnr(c, rGrid[i])
                                     : std::numeric_limits<double>::quiet_NaN();
  return f;
}

// ---------------------------------------------------------------------------
// Table bases.
// ---------------------------------------------------------------------------

struct BaseSpec {
  std::string name;  // --type value
  std::string rel;   // bases/<rel> directory with mre_*/data.txt
  // Cback convention of the table family (csolve::nonCbackScale): sphere and
  // spheroid tables store 4*pi*dSigma/dOmega and need the 1/(4*pi) scale,
  // agglomerate tables store dSigma/dOmega and use 1.0.
  bool cback4pi = false;
};

inline std::vector<BaseSpec> allBases() {
  return {
      {"sphere", "base_sph_25/average", true},
      {"spheroid", "base_sphrd_25/average", true},
      {"agglomerate", "large_aggl_100/average", false},
      {"agglomerate-cs", "large_aggl_100_cs/average", false},
  };
}

inline std::string baseDir(const BaseSpec& b) {
  return std::string(CSOLVE_SOURCE_DIR) + "/bases/" + b.rel;
}

// The five canonical channels: beta(355/532/1064) + alpha(355/532).
inline std::vector<csolve::Channel> canonicalChannels() {
  using csolve::Channel;
  using csolve::ChKind;
  return {
      Channel{ChKind::Beta, 0.355},  Channel{ChKind::Beta, 0.532},
      Channel{ChKind::Beta, 1.064},  Channel{ChKind::Alpha, 0.355},
      Channel{ChKind::Alpha, 0.532},
  };
}

// ---------------------------------------------------------------------------
// Prepared pipeline: tables, kernels and design for one base and one r0
// configuration. Reused across cases and realizations.
// ---------------------------------------------------------------------------

struct Prepared {
  csolve::Args a;
  std::shared_ptr<csolve::TableRepository> src;
  std::vector<double> mRe, mIm;
  std::vector<csolve::Channel> baseCh;
  double rLo = 0.0, rHi = 0.0;
  std::vector<csolve::KTable> kts;
  csolve::Design design;
};

// `a` is a canonical-scheme Args; only the r0/r1 window fields are expected
// to vary between preparations. spectra and the Cback convention are forced
// to match the protocol regardless of the incoming Args.
inline Prepared prepare(const BaseSpec& base, csolve::Args a) {
  using namespace csolve;
  Prepared p;
  a.spectra = false;  // not under test, and expensive
  // Per-family Cback normalization (the mixture kernels follow the same rule
  // via csolve::nonCbackScale in src/mixture.cpp): sphere/spheroid table
  // families store 4*pi*dSigma/dOmega, agglomerate families dSigma/dOmega.
  a.tableCback = base.cback4pi ? CbackConv::Pi4 : CbackConv::DSigma;
  p.a = a;
  p.src =
      csolve::defaultTableRepositoryFactory()->fromDir(baseDir(base), base.name);
  for (const auto& v : p.src->collectAvailable()) {
    p.mRe.push_back(v.first);
    p.mIm.push_back(v.second);
  }
  if (p.mRe.empty())
    throw std::runtime_error("accuracy: empty m grid for " + base.name);
  p.baseCh = canonicalChannels();

  const double cbackScale =
      a.tableCback == CbackConv::Pi4 ? 1.0 / (4.0 * kPi) : 1.0;
  double capmin = std::numeric_limits<double>::infinity();
  double capLoMax = 0.0;
  for (std::size_t i = 0; i < p.mRe.size(); ++i) {
    const Channels chs =
        loadTableChannels(*p.src, p.mRe[i], p.mIm[i], p.baseCh,
                          a.tableExtrapolate, a.tableRefWl, cbackScale);
    capmin = std::min(capmin, chs.cap);
    capLoMax = std::max(capLoMax, chs.capLo);
  }
  p.rLo = std::max(a.r0Min, capLoMax);
  p.rHi = std::min(a.r1Max, capmin);
  if (p.rHi < a.r1Min)
    throw std::runtime_error("accuracy: table coverage too narrow for " +
                             base.name);

  for (std::size_t i = 0; i < p.mRe.size(); ++i) {
    const Channels chs =
        loadTableChannels(*p.src, p.mRe[i], p.mIm[i], p.baseCh,
                          a.tableExtrapolate, a.tableRefWl, cbackScale);
    p.kts.push_back(ktableBuild(chs, p.rLo, p.rHi, a.dxMax));
  }

  DesignSpec spec;
  spec.monotone = (a.method == Method::Monotone);
  spec.degrees = {a.degree};
  spec.nBasis = a.nBasis;
  spec.bins = a.vBins;
  spec.zeroBoundary = !a.noZeroBoundary;
  spec.quadOrder = a.quadOrder;
  spec.maxLogSpan = a.logSpan;
  spec.regOrder = a.regOrder;
  spec.kernelOrder = a.kernelOrder;
  p.design =
      designBuild(static_cast<int>(p.baseCh.size()), p.kts, p.mRe, p.mIm,
                  geomspace(p.rLo, a.r0Max, a.nr0),
                  geomspace(a.r1Min, p.rHi, a.nr1), a.minRatio, spec);
  return p;
}

// ---------------------------------------------------------------------------
// Forward problem and single inversion.
// ---------------------------------------------------------------------------

// Synthetic coefficients for the case distribution: cross sections at the
// true m via bilinear interpolation of the base grid (no snapping), the same
// kernel tables and quadrature as the solver. `rRange` defaults to the
// retrieval range; the r0-sensitivity test widens it below rLo.
inline std::vector<double> forwardG(Prepared& p, const CaseSpec& c,
                                    double rFwdLo = -1.0) {
  using namespace csolve;
  const double lo = rFwdLo > 0 ? rFwdLo : p.rLo;
  const double cbackScale =
      p.a.tableCback == CbackConv::Pi4 ? 1.0 / (4.0 * kPi) : 1.0;
  std::unique_ptr<Table> tab =
      interpolateTableM(*p.src, c.mRe, c.mIm, p.a.tableExtrapolate);
  if (!tab)
    throw std::runtime_error("accuracy: true m (" + std::to_string(c.mRe) +
                             ", " + std::to_string(c.mIm) +
                             ") is outside the base grid");
  const Channels chs =
      channelsForTable(*tab, p.baseCh, p.a.tableRefWl, cbackScale);
  const KTable kt = ktableBuild(chs, lo, p.rHi, p.a.dxMax);
  return forwardMeasurements(kt, {lo, p.rHi}, p.a.quadOrder, p.a.logSpan,
                             [&](double r) { return distDvDlnr(c, r); });
}

struct RunOut {
  bool ok = false;
  // Max relative fit residual |gFit/g - 1| over the channels, percent.
  double gFitErrPct = 0.0;
  // Retrieved / true (masked) moments on the profile grid.
  double rEff = 0.0, v = 0.0, n = 0.0, s = 0.0;
  double rEffT = 0.0, vT = 0.0, nT = 0.0, sT = 0.0;
  double mRe = 0.0, mIm = 0.0;
  // Masked vs unmasked truth V on the profile grid (NaN-gap detector), %.
  double vTGapPct = 0.0;
  // Log-normal mode recovery (meaningful for bimodal case C).
  bool modesOk = false;
  double rmFine = 0.0, rmCoarse = 0.0, vFine = 0.0, vCoarse = 0.0;
  double rmFineT = 0.0, rmCoarseT = 0.0, vFineT = 0.0, vCoarseT = 0.0;
};

// One inversion of `gTrue` with multiplicative Gaussian noise (seed == 0
// means no noise). Noise levels follow the protocol: 5% on beta, 15% on
// alpha channels.
inline RunOut runOnce(Prepared& p, const CaseSpec& c,
                      const std::vector<double>& gTrue, unsigned seed) {
  using namespace csolve;
  RunOut o;
  std::vector<double> g = gTrue;
  if (seed != 0) {
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    for (std::size_t j = 0; j < g.size(); ++j) {
      const double sigma =
          (p.baseCh[j].kind == ChKind::Beta) ? 0.05 : 0.15;
      double v = g[j] * (1.0 + sigma * gauss(rng));
      if (!(v > 0)) v = g[j] * 1e-3;
      g[j] = v;
    }
  }

  std::ostringstream sinkOut, sinkErr;
  Console con(sinkOut, sinkErr, false);
  const Solutions sols =
      scanVariants(p.design, g, p.a.gammaSelect, p.a.gammaRel, p.a.gammaMin,
                   p.a.gammaMax, p.a.ngamma, p.a.nonneg, !p.a.absolute, con,
                   nullptr, nullptr, {}, 1, p.a.solver);
  if (sols.n <= 0 || sols.sol.empty()) return o;
  const Profile prof =
      profileFinalize(p.a, p.baseCh, p.kts, sols, p.design.geom, p.rLo, p.rHi,
                      g, nullptr, nullptr, nullptr, nullptr, nullptr, &con);

  const std::vector<double> fTrue = maskedTruth(c, prof.rGrid, prof.nAvg);
  const Moments mt = sizeMoments(fTrue, prof.rGrid);
  std::vector<double> fFull(prof.rGrid.size());
  for (std::size_t i = 0; i < prof.rGrid.size(); ++i)
    fFull[i] = distDvDlnr(c, prof.rGrid[i]);
  const Moments mu = sizeMoments(fFull, prof.rGrid);
  o.vTGapPct = 100.0 * std::abs(mt.VolConcUm3PerCm3 - mu.VolConcUm3PerCm3) /
               mu.VolConcUm3PerCm3;
  o.rEff = prof.moments.REffUm;
  o.v = prof.moments.VolConcUm3PerCm3;
  o.n = prof.moments.NCm3;
  o.s = surfaceConc(prof.nAvg, prof.rGrid);
  o.rEffT = mt.REffUm;
  o.vT = mt.VolConcUm3PerCm3;
  o.nT = mt.NCm3;
  o.sT = surfaceConc(fTrue, prof.rGrid);
  o.mRe = prof.mRe;
  o.mIm = prof.mIm;
  for (std::size_t j = 0; j < g.size() && j < prof.gFit.size(); ++j)
    o.gFitErrPct =
        std::max(o.gFitErrPct, 100.0 * std::abs(prof.gFit[j] / g[j] - 1.0));

  const Modes tm = modeAnalysis(prof.rGrid, fTrue, c.rSplit, {}, p.a.modes);
  if (prof.modes.fine.ok && prof.modes.coarse.ok && tm.fine.ok &&
      tm.coarse.ok) {
    o.modesOk = true;
    o.rmFine = prof.modes.fine.Rm;
    o.rmCoarse = prof.modes.coarse.Rm;
    o.vFine = prof.modes.fine.V / kCm3PerM3;
    o.vCoarse = prof.modes.coarse.V / kCm3PerM3;
    o.rmFineT = tm.fine.Rm;
    o.rmCoarseT = tm.coarse.Rm;
    o.vFineT = tm.fine.V / kCm3PerM3;
    o.vCoarseT = tm.coarse.V / kCm3PerM3;
  }

  o.ok = isFinite(o.rEff) && isFinite(o.v) && isFinite(o.n) && isFinite(o.s) &&
         o.rEff > 0 && o.v > 0 && o.n > 0 && o.s > 0;
  return o;
}

// ---------------------------------------------------------------------------
// Summary statistics over realizations.
// ---------------------------------------------------------------------------

struct Stat {
  double mean = 0.0;    // mean |error|
  double bias = 0.0;    // mean signed error
  double sd = 0.0;      // std dev of signed errors
  double p90 = 0.0;     // 90th percentile of |error|
  double maxAbs = 0.0;
  int n = 0;
};

inline Stat summarize(const std::vector<double>& x) {
  Stat s;
  s.n = static_cast<int>(x.size());
  if (x.empty()) return s;
  double sum = 0.0;
  for (double v : x) sum += v;
  s.bias = sum / s.n;
  double asum = 0.0, var = 0.0;
  for (double v : x) {
    asum += std::abs(v);
    const double d = v - s.bias;
    var += d * d;
  }
  s.mean = asum / s.n;
  s.sd = s.n > 1 ? std::sqrt(var / (s.n - 1)) : 0.0;
  std::vector<double> a;
  a.reserve(x.size());
  for (double v : x) a.push_back(std::abs(v));
  std::sort(a.begin(), a.end());
  const int k90 = std::min(s.n - 1, static_cast<int>(std::ceil(0.9 * s.n)) - 1);
  s.p90 = a[static_cast<std::size_t>(k90)];
  s.maxAbs = a.back();
  return s;
}

// Number of noisy realizations per case (20 by protocol; CSOLVE_ACCURACY_N
// overrides it for quick runs).
inline int accuracyReps() {
  const char* env = std::getenv("CSOLVE_ACCURACY_N");
  if (env && *env) {
    const int v = std::atoi(env);
    if (v > 0) return v;
  }
  return 20;
}

// Deterministic, distinct per (base, case, realization); never 0 (0 means
// "no noise" and is reserved for the sanity runs).
inline unsigned noiseSeed(int baseIdx, int caseIdx, int rep) {
  return static_cast<unsigned>(1 + rep + 23 * caseIdx + 57 * baseIdx);
}

inline void printStat(const char* what, const char* unit, const Stat& s) {
  std::printf("    %-6s mean %6.2f%s  bias %7.2f  sd %6.2f  p90 %6.2f  max %6.2f\n",
              what, s.mean, unit, s.bias, s.sd, s.p90, s.maxAbs);
}

}  // namespace accuracy
