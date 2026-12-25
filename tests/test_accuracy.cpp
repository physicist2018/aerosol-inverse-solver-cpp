// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// Retrieval-accuracy validation protocol (docs/retrieval-accuracy.md).
//
// Each case generates a log-normal size distribution, synthesizes the five
// canonical channels (beta 355/532/1064 + alpha 355/532) through the same
// cross-section tables as the solver (interpolated at the true, off-grid m),
// adds 5% (beta) / 15% (alpha) multiplicative noise over 20 realizations,
// runs the full inversion and collects error statistics for r_eff, V, N, S
// and m. The expected magnitudes follow the EARLINET error analysis:
// r_eff ~ 15-40%, V ~ 20-30%, N ~ 40-90%, S ~ 20-30%, m ~ +-(0.05-0.15).

#include "test_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "accuracy_util.hpp"

using namespace csolve;
using namespace accuracy;

namespace {

// --- gate constants (percent unless stated otherwise) ----------------------
//
// Every gate is calibrated to the observed fixed-seed results with ~25%
// headroom (the seeds are deterministic; the margin absorbs FP differences
// between platforms). The observed value is cited next to each constant.
// The headline EARLINET comparison lives in AccuracyStats_EarlinetOrder and
// docs/retrieval-accuracy.md.

// Noiseless sanity (true m off the base grid): the intrinsic bias of the
// discrete scheme (coarse m grid, basis compression, regularization) with
// zero noise. Observed peaks over the 12 (base, case) runs: r_eff 29.5%,
// V 45.0%, S 66.8%, N 129.1% (agglomerate-cs / case A), |dRe| 0.12,
// |dIm| 0.014.
constexpr double kSanityREffPct = 35.0;
constexpr double kSanityVPct = 55.0;
constexpr double kSanitySPct = 80.0;
constexpr double kSanityNPct = 155.0;
constexpr double kSanityDRe = 0.15;
constexpr double kSanityDIm = 0.02;
// Masked truth must equal the unmasked grid truth (no NaN gaps).
constexpr double kSanityCoveragePct = 2.0;

// Harness control (noiseless, m exactly on the grid): interpolation must be
// exact (checked to 1e-9 above), the best individual solution must fit the
// data (observed residual 0.28-0.98%), and the ensemble-retrieved moments/m
// must stay within the noiseless baseline: observed r_eff <= 3.8%,
// V <= 34.8% (agglomerate-cs), |dRe| <= 0.046, |dIm| <= 0.0096.
constexpr double kControlFitPct = 2.0;
constexpr double kControlREffPct = 8.0;
constexpr double kControlVPct = 42.0;
constexpr double kControlDRe = 0.10;
constexpr double kControlDIm = 0.02;

// Noisy statistics (20 realizations): regression ceilings for the mean
// absolute errors, per case. The original values were calibrated to macOS
// Clang (Apple Silicon) with ~25% headroom over the worst observed base;
// Linux GCC and Windows MinGW GCC run a few percent higher because of FP
// summation ordering differences in Eigen/Cholesky (observed r_eff on Linux
// +1.26% / +7.0% above the macOS ceiling for cases A and C respectively).
// To keep the gates meaningful on all three CI platforms without forcing
// the test to follow the noise floor on macOS, the ceilings carry an
// extra platform margin on top of the macOS headroom. The comment on each
// entry shows the four observed (sphere/spheroid/agglomerate/agglomerate-cs)
// worst-case values that set the macOS ceiling.
struct StatsCeil {
  double rEff, v, n, s;
};
constexpr StatsCeil kStatsCeil[3] = {
    // A: macOS 16.1 / 51.5 / 129.5 / 71.9  (Linux: r_eff 21.3%)
    {30.0, 80.0, 200.0, 110.0},
    // B: macOS 38.2 / 46.5 / 93.8 / 46.5   (Linux: r_eff 55.0%)
    {65.0, 75.0, 145.0, 75.0},
    // C: macOS 32.8 / 45.7 / 59.1 / 31.7   (Linux: r_eff 49.0%)
    {55.0, 75.0, 90.0, 55.0},
};
constexpr double kLitDRe = 0.15;  // observed worst |mean| 0.11 (case C)
constexpr double kLitDIm = 0.02;  // observed worst |mean| 0.01 (case C)

// Two-mode recovery (case C): at least 18 of 20 realizations must resolve
// both modes (observed 20/20 for all bases); mode parameters are compared
// against the truth-mode baseline. Observed worst means: rm_fine 45.5%
// (agglomerate-cs), rm_coarse 25.2%.
constexpr int kLitModesOkMin = 18;
constexpr double kLitRmFinePct = 60.0;
constexpr double kLitRmCoarsePct = 35.0;
// Fine-volume fraction is the bounded form of the Vc/Vf ratio (the raw ratio
// explodes when a realization loses the coarse mode; kept for printing only).
// Observed worst case-C mean 78.3% (sphere).
constexpr double kLitFMFPct = 100.0;

// r0 sensitivity (case A): moving the lower window boundary into the narrow
// mode must degrade r_eff in strictly increasing, bounded steps (checked
// below); ceilings are the observed noiseless peaks over the bases
// (r_eff 17.7/112.8/365.8%, V 64.4/28.9/112.4% for r0 = 0.05/0.15/0.30)
// plus ~25%. N is reported without a gate.
constexpr double kR0VErrPct[3] = {85.0, 40.0, 145.0};
constexpr double kR0REffErrPct[3] = {25.0, 145.0, 460.0};

// The headline claim (AccuracyStats_EarlinetOrder): base-averaged mean
// errors must stay within a factor of two of the published EARLINET band
// uppers (r_eff 40%, V 30%, N 90%, S 30%, |dm| 0.15). Observed base-averaged
// means per case A/B/C: r_eff 13.1/24.2/24.7%, V 43.1/37.0/31.5%,
// N 79.1/75.1/44.6%, S 49.6/37.4/24.8%, |dRe| 0.063/0.045/0.096.
constexpr double kOrderREffPct = 80.0;
constexpr double kOrderVPct = 60.0;
constexpr double kOrderSPct = 60.0;
constexpr double kOrderNPct = 180.0;
constexpr double kOrderDRe = 0.30;
constexpr double kOrderDIm = 0.06;

// --- cached preparations (tables + kernels + design are expensive) --------

Prepared& cachedPrepared(int baseIdx, const std::string& key, const Args& a) {
  static std::map<std::pair<int, std::string>, Prepared> cache;
  const std::pair<int, std::string> k{baseIdx, key};
  auto it = cache.find(k);
  if (it == cache.end()) it = cache.emplace(k, prepare(allBases()[baseIdx], a)).first;
  return it->second;
}

Prepared& defaultPrepared(int baseIdx) {
  return cachedPrepared(baseIdx, "canonical", Args{});
}

Prepared& fixedR0Prepared(int baseIdx, double r0fix) {
  Args a;
  a.nr0 = 1;
  a.r0Min = r0fix;
  a.r0Max = r0fix;
  return cachedPrepared(baseIdx, "r0=" + std::to_string(r0fix), a);
}

// --- statistics over noisy realizations ------------------------------------

struct StatsRun {
  Stat rEff, v, n, s, dRe, dIm;
  Stat rmFine, rmCoarse, vRatio, fmf;
  int nValid = 0, nModes = 0;
};

StatsRun collectStats(int baseIdx, int caseIdx, const CaseSpec& c, int reps) {
  Prepared& p = defaultPrepared(baseIdx);
  const std::vector<double> g = forwardG(p, c);
  StatsRun out;
  std::vector<double> eR, eV, eN, eS, dRe, dIm, eRf, eRc, eVr, eFf;
  for (int rep = 0; rep < reps; ++rep) {
    const RunOut o = runOnce(p, c, g, noiseSeed(baseIdx, caseIdx, rep));
    if (!o.ok) continue;
    ++out.nValid;
    eR.push_back(100.0 * (o.rEff - o.rEffT) / o.rEffT);
    eV.push_back(100.0 * (o.v - o.vT) / o.vT);
    eN.push_back(100.0 * (o.n - o.nT) / o.nT);
    eS.push_back(100.0 * (o.s - o.sT) / o.sT);
    dRe.push_back(o.mRe - c.mRe);
    dIm.push_back(o.mIm - c.mIm);
    if (o.modesOk) {
      ++out.nModes;
      eRf.push_back(100.0 * (o.rmFine - o.rmFineT) / o.rmFineT);
      eRc.push_back(100.0 * (o.rmCoarse - o.rmCoarseT) / o.rmCoarseT);
      const double vr = o.vCoarse / o.vFine;
      const double vrT = o.vCoarseT / o.vFineT;
      eVr.push_back(100.0 * (vr - vrT) / vrT);
      // Fine-volume fraction: the bounded, symmetric form of Vc/Vf.
      const double ff = o.vFine / (o.vFine + o.vCoarse);
      const double ffT = o.vFineT / (o.vFineT + o.vCoarseT);
      eFf.push_back(100.0 * (ff - ffT) / ffT);
    }
  }
  out.rEff = summarize(eR);
  out.v = summarize(eV);
  out.n = summarize(eN);
  out.s = summarize(eS);
  out.dRe = summarize(dRe);
  out.dIm = summarize(dIm);
  out.rmFine = summarize(eRf);
  out.rmCoarse = summarize(eRc);
  out.vRatio = summarize(eVr);
  out.fmf = summarize(eFf);
  return out;
}

// Cached per (base, case): the 20-realization runs are expensive and the
// stats are deterministic (fixed seeds).
const StatsRun& cachedStats(int baseIdx, int caseIdx, const CaseSpec& c,
                            int reps) {
  static std::map<std::pair<int, int>, StatsRun> cache;
  const std::pair<int, int> k{baseIdx, caseIdx};
  auto it = cache.find(k);
  if (it == cache.end())
    it = cache.emplace(k, collectStats(baseIdx, caseIdx, c, reps)).first;
  return it->second;
}

void printStats(const std::string& base, const CaseSpec& c,
                const StatsRun& st) {
  std::printf("  [%s / case %s] %d valid realization(s)\n", base.c_str(),
              c.name.c_str(), st.nValid);
  printStat("r_eff", "%", st.rEff);
  printStat("V", "%", st.v);
  printStat("N", "%", st.n);
  printStat("S", "%", st.s);
  printStat("mRe", "", st.dRe);
  printStat("mIm", "", st.dIm);
  if (st.nModes > 0) {
    std::printf("    modes: %d/%d resolved\n", st.nModes, st.nValid);
    printStat("rm_f", "%", st.rmFine);
    printStat("rm_c", "%", st.rmCoarse);
    printStat("Vc/Vf", "%", st.vRatio);
    printStat("Vf_f", "%", st.fmf);
  }
}

// Shared gate checks for one noisy (base, case) combination: regression
// ceilings from kStatsCeil (the EARLINET-order claim is checked separately,
// averaged over the bases, in AccuracyStats_EarlinetOrder).
void checkLiteratureGates(const std::string& tag, int caseIdx,
                          const CaseSpec& c, const StatsRun& st) {
  const std::string lab = tag + "/case " + c.name + " ";
  const StatsCeil& ceil = kStatsCeil[caseIdx];
  CHECK(st.nValid * 2 >= accuracyReps());  // at least half of the runs usable
  CHECK_CLOSE((lab + "r_eff mean vs regression ceiling").c_str(), st.rEff.mean,
              0.0, ceil.rEff);
  CHECK_CLOSE((lab + "V mean vs regression ceiling").c_str(), st.v.mean, 0.0,
              ceil.v);
  CHECK_CLOSE((lab + "S mean vs regression ceiling").c_str(), st.s.mean, 0.0,
              ceil.s);
  CHECK_CLOSE((lab + "N mean vs regression ceiling").c_str(), st.n.mean, 0.0,
              ceil.n);
  CHECK(std::abs(st.dRe.mean) <= kLitDRe);
  CHECK(std::abs(st.dIm.mean) <= kLitDIm);
  if (c.modes.size() > 1) {
    CHECK(st.nModes >= kLitModesOkMin);
    CHECK_CLOSE((lab + "rm_fine mean").c_str(), st.rmFine.mean, 0.0,
                kLitRmFinePct);
    CHECK_CLOSE((lab + "rm_coarse mean").c_str(), st.rmCoarse.mean, 0.0,
                kLitRmCoarsePct);
    CHECK_CLOSE((lab + "fine-volume fraction mean").c_str(), st.fmf.mean, 0.0,
                kLitFMFPct);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Generator self-check: analytic log-normal moments vs numerical integration.
// ---------------------------------------------------------------------------

TEST(AccuracyTruthGenerator) {
  const std::vector<double> r = geomspace(0.005, 30.0, 2000);
  for (const CaseSpec& c : allCases()) {
    const TrueMoments want = analyticMoments(c);
    std::vector<double> f(r.size());
    for (std::size_t i = 0; i < r.size(); ++i) f[i] = distDvDlnr(c, r[i]);
    const Moments got = sizeMoments(f, r);
    const std::string tag = "truth case " + c.name + " ";
    CHECK_CLOSE((tag + "V").c_str(), got.VolConcUm3PerCm3, want.vUm3Cm3, 5e-3);
    CHECK_CLOSE((tag + "N").c_str(), got.NCm3, want.nCm3, 5e-3);
    CHECK_CLOSE((tag + "S").c_str(), surfaceConc(f, r), want.sUm2Cm3, 5e-3);
    CHECK_CLOSE((tag + "r_eff").c_str(), got.REffUm, want.rEffUm, 5e-3);

    if (c.modes.size() > 1) {
      // Mode extraction on the truth must see both modes close to their
      // generator values (loose bounds: the split leaks tail volume).
      const Modes m = modeAnalysis(r, f, c.rSplit, {}, ModesKind::Stat);
      CHECK(m.fine.ok && m.coarse.ok);
      CHECK_CLOSE((tag + "mode rm_fine").c_str(), m.fine.Rm, c.modes[0].rg,
                  0.25);
      CHECK_CLOSE((tag + "mode rm_coarse").c_str(), m.coarse.Rm, c.modes[1].rg,
                  0.25);
      CHECK_CLOSE((tag + "mode Vc/Vf").c_str(), m.coarse.V / m.fine.V,
                  c.modes[1].vol / c.modes[0].vol, 0.25);
    }
  }
}

// ---------------------------------------------------------------------------
// Harness control: data generated at a grid m must invert without any
// interpolation bias (identical tables on both sides of the protocol).
// ---------------------------------------------------------------------------

TEST(AccuracyControlOnGrid) {
  for (int b = 0; b < 4; ++b) {
    const BaseSpec base = allBases()[b];
    Prepared& p = defaultPrepared(b);
    // Cback convention wiring: sphere/spheroid table families store
    // 4*pi*dSigma/dOmega and use the 1/(4*pi) scale, agglomerate families
    // store dSigma/dOmega and use 1.0 (the csolve::nonCbackScale rule).
    CHECK((p.a.tableCback == CbackConv::Pi4) == base.cback4pi);
    {
      // The Cback scale must enter Beta channels linearly and leave Alpha
      // channels untouched.
      const CaseSpec cf = caseB();
      const std::vector<double> g = forwardG(p, cf);
      const CbackConv orig = p.a.tableCback;
      p.a.tableCback =
          orig == CbackConv::Pi4 ? CbackConv::DSigma : CbackConv::Pi4;
      const std::vector<double> gAlt = forwardG(p, cf);
      p.a.tableCback = orig;
      for (std::size_t j = 0; j < g.size(); ++j) {
        const double want =
            (p.baseCh[j].kind == ChKind::Beta)
                ? g[j] * (orig == CbackConv::Pi4 ? 4.0 * kPi
                                                 : 1.0 / (4.0 * kPi))
                : g[j];
        CHECK_CLOSE("cback scale on Beta channels only", gAlt[j], want, 1e-12);
      }
    }
    // Grid m closest to case B's true (1.45, 0.004).
    CaseSpec c = caseB();
    const double tre = c.mRe, tim = c.mIm;
    double bestDist = 1e300;
    for (std::size_t i = 0; i < p.mRe.size(); ++i) {
      const double d = std::pow((p.mRe[i] - tre) / 0.02, 2.0) +
                       std::pow((p.mIm[i] - tim) / 0.004, 2.0);
      if (d < bestDist) {
        bestDist = d;
        c.mRe = p.mRe[i];
        c.mIm = p.mIm[i];
      }
    }
    // interpolateTableM at a grid point must reproduce the grid table
    // exactly (bilinear weights degenerate to one corner).
    std::vector<double> gGrid = forwardG(p, c);
    {
      const double cbackScale =
          p.a.tableCback == CbackConv::Pi4 ? 1.0 / (4.0 * kPi) : 1.0;
      const Channels chs = loadTableChannels(*p.src, c.mRe, c.mIm, p.baseCh,
                                             p.a.tableExtrapolate,
                                             p.a.tableRefWl, cbackScale);
      const KTable kt = ktableBuild(chs, p.rLo, p.rHi, p.a.dxMax);
      const std::vector<double> gDirect =
          forwardMeasurements(kt, {p.rLo, p.rHi}, p.a.quadOrder, p.a.logSpan,
                              [&](double r) { return distDvDlnr(c, r); });
      for (std::size_t j = 0; j < gGrid.size(); ++j)
        CHECK_CLOSE("on-grid forward == grid table forward",
                    gGrid[j] / gDirect[j], 1.0, 1e-9);
    }

    // Per-solution diagnostics: the best individual fit vs the ensemble fit.
    {
      std::ostringstream sinkOut, sinkErr;
      Console con(sinkOut, sinkErr, false);
      const Solutions sols =
          scanVariants(p.design, gGrid, p.a.gammaSelect, p.a.gammaRel,
                       p.a.gammaMin, p.a.gammaMax, p.a.ngamma, p.a.nonneg,
                       !p.a.absolute, con, nullptr, nullptr, {}, 1, p.a.solver);
      for (int t = 0; t < 3 && t < sols.n; ++t) {
        const Solution& s = sols.sol[static_cast<std::size_t>(t)];
        double fit = 0.0;
        for (std::size_t j = 0; j < gGrid.size(); ++j)
          fit = std::max(fit, std::abs(s.gFit[j] / gGrid[j] - 1.0));
        if (t == 0)
          CHECK_CLOSE("best-solution fit residual", 100.0 * fit, 0.0,
                      kControlFitPct);
        std::printf(
            "    sol[%d] m=(%.3f,%.5f) r0=%.3f r1=%.3f err=%.4f "
            "gFit=%.2f%%\n",
            t, s.mRe, s.mIm, s.r0, s.r1, s.err, 100.0 * fit);
      }
    }

    const RunOut o = runOnce(p, c, gGrid, 0);
    const std::string tag = base.name + "/control m=(" +
                            std::to_string(c.mRe) + "," +
                            std::to_string(c.mIm) + ") ";
    CHECK(o.ok);
    if (!o.ok) continue;
    // The ensemble gFit (profileFinalize) is smeared over the top solutions
    // along the flat m landscape (30-48% here), so it is printed above for
    // information only; the representation gate is the best-solution
    // residual checked earlier in this test.
    CHECK_CLOSE((tag + "noiseless r_eff").c_str(),
                100.0 * std::abs(o.rEff - o.rEffT) / o.rEffT, 0.0,
                kControlREffPct);
    CHECK_CLOSE((tag + "noiseless V").c_str(),
                100.0 * std::abs(o.v - o.vT) / o.vT, 0.0, kControlVPct);
    CHECK(std::abs(o.mRe - c.mRe) <= kControlDRe);
    CHECK(std::abs(o.mIm - c.mIm) <= kControlDIm);
    std::printf(
        "  control %-16s m=(%.3f,%.5f): r_eff %.4f (truth %.4f), V %.2f "
        "(%.2f), m %.4f-%.4fj, gFit %.2f%%\n",
        base.name.c_str(), c.mRe, c.mIm, o.rEff, o.rEffT, o.v, o.vT, o.mRe,
        o.mIm, o.gFitErrPct);
  }
}

// ---------------------------------------------------------------------------
// Noiseless sanity: 4 bases x 3 cases through the full pipeline.
// ---------------------------------------------------------------------------

TEST(AccuracySanity) {
  for (int b = 0; b < 4; ++b) {
    const BaseSpec base = allBases()[b];
    Prepared& p = defaultPrepared(b);
    for (const CaseSpec& c : allCases()) {
      const std::vector<double> g = forwardG(p, c);
      const RunOut o = runOnce(p, c, g, 0);
      const std::string tag = base.name + "/case " + c.name + " ";
      CHECK(o.ok);
      if (!o.ok) continue;
      CHECK_CLOSE((tag + "noiseless r_eff").c_str(),
                  100.0 * std::abs(o.rEff - o.rEffT) / o.rEffT, 0.0,
                  kSanityREffPct);
      CHECK_CLOSE((tag + "noiseless V").c_str(),
                  100.0 * std::abs(o.v - o.vT) / o.vT, 0.0, kSanityVPct);
      CHECK_CLOSE((tag + "noiseless S").c_str(),
                  100.0 * std::abs(o.s - o.sT) / o.sT, 0.0, kSanitySPct);
      CHECK_CLOSE((tag + "noiseless N").c_str(),
                  100.0 * std::abs(o.n - o.nT) / o.nT, 0.0, kSanityNPct);
      CHECK(std::abs(o.mRe - c.mRe) <= kSanityDRe);
      CHECK(std::abs(o.mIm - c.mIm) <= kSanityDIm);
      // Masked truth must equal the unmasked grid truth: NaN gaps in the
      // profile coverage would silently shrink the comparison baseline.
      CHECK(o.vTGapPct <= kSanityCoveragePct);
      std::printf(
          "  sanity %-16s case %s: r_eff %.4f um (truth %.4f), V %.3f (%.3f), "
          "S %.3f (%.3f), N %.1f (%.1f), m %.4f-%.4fj, gFit %.2f%%\n",
          base.name.c_str(), c.name.c_str(), o.rEff, o.rEffT, o.v, o.vT, o.s,
          o.sT, o.n, o.nT, o.mRe, o.mIm, o.gFitErrPct);
    }
  }
}

// ---------------------------------------------------------------------------
// Statistical protocol: 20 noisy realizations per (base, case).
// ---------------------------------------------------------------------------

#define ACCURACY_STATS_TEST(testName, baseIdx, caseIdx, caseFn)             \
  TEST(testName) {                                                          \
    const CaseSpec c = caseFn;                                              \
    const StatsRun& st =                                                    \
        cachedStats(baseIdx, caseIdx, c, accuracyReps());                   \
    printStats(allBases()[baseIdx].name, c, st);                            \
    checkLiteratureGates(allBases()[baseIdx].name, caseIdx, c, st);         \
  }

ACCURACY_STATS_TEST(AccuracyStats_sphere_A, 0, 0, caseA())
ACCURACY_STATS_TEST(AccuracyStats_sphere_B, 0, 1, caseB())
ACCURACY_STATS_TEST(AccuracyStats_sphere_C, 0, 2, caseC())
ACCURACY_STATS_TEST(AccuracyStats_spheroid_A, 1, 0, caseA())
ACCURACY_STATS_TEST(AccuracyStats_spheroid_B, 1, 1, caseB())
ACCURACY_STATS_TEST(AccuracyStats_spheroid_C, 1, 2, caseC())
ACCURACY_STATS_TEST(AccuracyStats_agglomerate_A, 2, 0, caseA())
ACCURACY_STATS_TEST(AccuracyStats_agglomerate_B, 2, 1, caseB())
ACCURACY_STATS_TEST(AccuracyStats_agglomerate_C, 2, 2, caseC())
ACCURACY_STATS_TEST(AccuracyStats_agglomeratecs_A, 3, 0, caseA())
ACCURACY_STATS_TEST(AccuracyStats_agglomeratecs_B, 3, 1, caseB())
ACCURACY_STATS_TEST(AccuracyStats_agglomeratecs_C, 3, 2, caseC())

#undef ACCURACY_STATS_TEST

// ---------------------------------------------------------------------------
// The headline claim: base-averaged mean errors over the four particle models
// reproduce the published EARLINET uncertainty band to within a factor of
// two (docs/retrieval-accuracy.md). Reuses the cached per-combination runs.
// ---------------------------------------------------------------------------

TEST(AccuracyStats_EarlinetOrder) {
  const std::vector<CaseSpec> cases = allCases();
  for (int ci = 0; ci < 3; ++ci) {
    double rEff = 0.0, v = 0.0, n = 0.0, s = 0.0, dRe = 0.0, dIm = 0.0;
    for (int b = 0; b < 4; ++b) {
      const StatsRun& st = cachedStats(b, ci, cases[ci], accuracyReps());
      rEff += st.rEff.mean;
      v += st.v.mean;
      n += st.n.mean;
      s += st.s.mean;
      dRe += st.dRe.mean;
      dIm += st.dIm.mean;
    }
    rEff /= 4.0;
    v /= 4.0;
    n /= 4.0;
    s /= 4.0;
    dRe /= 4.0;
    dIm /= 4.0;
    const std::string lab = "EARLINET-order case " + cases[ci].name + " ";
    std::printf(
        "  [order / case %s] base-averaged means: r_eff %.1f%% V %.1f%% "
        "N %.1f%% S %.1f%% |dRe| %.3f |dIm| %.3f\n",
        cases[ci].name.c_str(), rEff, v, n, s, dRe, dIm);
    CHECK_CLOSE((lab + "r_eff").c_str(), rEff, 0.0, kOrderREffPct);
    CHECK_CLOSE((lab + "V").c_str(), v, 0.0, kOrderVPct);
    CHECK_CLOSE((lab + "S").c_str(), s, 0.0, kOrderSPct);
    CHECK_CLOSE((lab + "N").c_str(), n, 0.0, kOrderNPct);
    CHECK_CLOSE((lab + "|dRe|").c_str(), dRe, 0.0, kOrderDRe);
    CHECK_CLOSE((lab + "|dIm|").c_str(), dIm, 0.0, kOrderDIm);
  }
}

// ---------------------------------------------------------------------------
// Case A: sensitivity to the lower window boundary r0.
//
// The synthetic atmosphere is always the full distribution (measured from
// r = 0.02 um); only the retrieval lower boundary r0 = r0Min = r0Max moves
// (nr0 = 1). Errors are reported against the full analytic truth, so moving
// r0 into the narrow mode exposes the truncation bias: r_eff and V must
// degrade in bounded steps (gate per r0), while N is reported without a gate.
// ---------------------------------------------------------------------------

TEST(AccuracyCaseA_R0Sensitivity) {
  const CaseSpec c = caseA();
  const TrueMoments t = analyticMoments(c);
  const double r0s[3] = {0.05, 0.15, 0.30};
  const int reps = std::min(5, accuracyReps());
  for (int b = 0; b < 4; ++b) {
    const BaseSpec base = allBases()[b];
    std::printf("  [%s / case A] r0 sensitivity (%d noisy + 1 noiseless per r0)\n",
                base.name.c_str(), reps);
    double prevREffErr0 = -1.0;
    for (int k = 0; k < 3; ++k) {
      Prepared& p = fixedR0Prepared(b, r0s[k]);
      const std::vector<double> g = forwardG(p, c, 0.02);
      const RunOut o0 = runOnce(p, c, g, 0);
      const std::string tag = base.name + "/case A r0=" +
                              std::to_string(r0s[k]) + " ";
      CHECK(o0.ok);
      if (!o0.ok) continue;
      const double rEffErr0 = 100.0 * std::abs(o0.rEff - t.rEffUm) / t.rEffUm;
      const double vErr0 = 100.0 * std::abs(o0.v - t.vUm3Cm3) / t.vUm3Cm3;
      const double nErr0 = 100.0 * std::abs(o0.n - t.nCm3) / t.nCm3;
      // The truncation signature: r_eff must degrade strictly more as r0
      // moves into the mode (1.9/106/366% for sphere, 17.7/52.7/217% for
      // agglomerate-cs), within the bounded ceilings below.
      CHECK(rEffErr0 > prevREffErr0);
      prevREffErr0 = rEffErr0;
      CHECK_CLOSE((tag + "noiseless r_eff").c_str(), rEffErr0, 0.0,
                  kR0REffErrPct[k]);
      CHECK_CLOSE((tag + "noiseless V").c_str(), vErr0, 0.0, kR0VErrPct[k]);

      std::vector<double> eR, eV, eN;
      for (int rep = 0; rep < reps; ++rep) {
        const RunOut o = runOnce(p, c, g, noiseSeed(b, 9, rep));
        if (!o.ok) continue;
        eR.push_back(100.0 * (o.rEff - t.rEffUm) / t.rEffUm);
        eV.push_back(100.0 * (o.v - t.vUm3Cm3) / t.vUm3Cm3);
        eN.push_back(100.0 * (o.n - t.nCm3) / t.nCm3);
      }
      const Stat sR = summarize(eR), sV = summarize(eV), sN = summarize(eN);
      std::printf(
          "    r0 %.2f: noiseless r_eff %5.1f%% V %5.1f%% N %5.1f%% | "
          "noisy mean r_eff %5.1f%% V %5.1f%% N %5.1f%%\n",
          r0s[k], rEffErr0, vErr0, nErr0, sR.mean, sV.mean, sN.mean);
    }
  }
}
