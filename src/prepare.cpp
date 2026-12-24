// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "prepare.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "common.hpp"

namespace csolve {

namespace {

bool sameToDecimals(double a, double b, int decimals) {
  return std::abs(a - b) <= 0.5 * std::pow(10.0, -decimals);
}

std::pair<double, double> resolveDemoM(double trueRe, double trueIm,
                                       const Args& a,
                                       const std::vector<double>& mre,
                                       const std::vector<double>& mim,
                                       Console& c) {
  std::vector<int> cand;
  for (std::size_t i = 0; i < mre.size(); ++i) {
    bool ok = true;
    if (a.hasMReal && !sameToDecimals(a.mReal, mre[i], 2)) ok = false;
    if (ok && a.hasMImag && !sameToDecimals(a.mImag, mim[i], 5)) ok = false;
    if (ok) cand.push_back(static_cast<int>(i));
  }
  if (cand.empty())
    throw std::runtime_error(
        "demo true m is missing from the tabular m grid - set "
        "--m-real/--m-imag from this list");
  int best = cand[0];
  for (int i : cand) {
    const double d1 = std::abs(mre[static_cast<std::size_t>(i)] - trueRe) +
                      std::abs(mim[static_cast<std::size_t>(i)] - trueIm);
    const double d2 = std::abs(mre[static_cast<std::size_t>(best)] - trueRe) +
                      std::abs(mim[static_cast<std::size_t>(best)] - trueIm);
    if (d1 < d2) best = i;
  }
  if (!sameToDecimals(mre[static_cast<std::size_t>(best)], trueRe, 2) ||
      !sameToDecimals(mim[static_cast<std::size_t>(best)], trueIm, 5))
    c.printf("[tabular mode] demo true m: using {:g}{:+g}j (closest to {:g}{:+g}j)\n",
             mre[static_cast<std::size_t>(best)],
             mim[static_cast<std::size_t>(best)], trueRe, trueIm);
  return {mre[static_cast<std::size_t>(best)],
          mim[static_cast<std::size_t>(best)]};
}

}  // namespace

RunSetup prepareRun(const Args& a, Console& c, const std::vector<Channel>& baseCh,
                    bool demo, double trueRe, double trueIm,
                    const std::vector<double>& depWl,
                    const TableRepositoryFactory& tables) {
  RunSetup st;
  st.trueRe = trueRe;
  st.trueIm = trueIm;
  st.r0MinEff = a.r0Min;

  std::vector<double> depWls;
  depWls.reserve(baseCh.size() + depWl.size());
  for (const Channel& ch : baseCh) depWls.push_back(ch.wlUm);
  depWls.insert(depWls.end(), depWl.begin(), depWl.end());

  if (isMixedType(a.type)) {
    st.mix = buildMixtureKernels(a, c, baseCh, tables);
    st.src = st.mix->nonSrc;
    st.mRe = st.mix->mRe;
    st.mIm = st.mix->mIm;
    st.sfrac = st.mix->sfrac;
    st.r0MinEff = st.mix->r0MinEff;
    st.r1MaxEff = st.mix->r1MaxEff;
    if (demo) {
      const auto [re, im] = resolveDemoM(trueRe, trueIm, a, st.mix->aRe,
                                         st.mix->aIm, c);
      st.trueRe = re;
      st.trueIm = im;
    }
    st.trueSfrac = a.sphereFracSet ? std::clamp(a.sphereFrac, 0.0, 1.0) : 0.5;
    if (demo)
      c.printf("  demo true: m = {:g}{:+g}j, sfrac = {:g}\n", st.trueRe, st.trueIm,
               st.trueSfrac);

    st.ds = depolSetBuildMixed(*st.mix, depWls, a.tableRefWl, st.r0MinEff,
                               st.r1MaxEff, a.dxMax, c);
    depolSetReportMixed(st.ds, *st.mix, c);
    return st;
  }

  if (a.tables.empty())
    st.src = tables.builtin(a.type);
  else
    st.src = tables.fromDir(a.tables, a.tables);

  const auto avail = st.src->collectAvailable();
  if (avail.empty())
    throw std::runtime_error("table directory " + st.src->label() +
                             " contains no mre_*/data.txt subdirectories");

  // Build the (mRe, mIm) scan grid. By default (nMIm == 0 and no mImStep)
  // we use the discrete table nodes -- this preserves byte-exact baseline
  // behaviour. With nMIm > 0 (or mImStep set) we sweep Im over a log-spaced
  // grid between the global imMin/imMax and synthesise tables via bilinear
  // interpolation for any (mRe, mIm) that is not on the table grid. In both
  // cases mRe.size() and mIm.size() are equal (Cartesian product for the
  // refined case).
  bool refine = a.nMIm > 0 || std::isfinite(a.mImStep);
  int nMIm = a.nMIm;
  if (refine && nMIm <= 0 && std::isfinite(a.mImStep)) {
    double imMin = std::numeric_limits<double>::infinity();
    double imMax = -std::numeric_limits<double>::infinity();
    for (const auto& v : avail) {
      if (v.second < imMin) imMin = v.second;
      if (v.second > imMax) imMax = v.second;
    }
    if (imMax > 0.0 && imMin > 0.0 && a.mImStep > 1.0) {
      const double span = std::log(imMax / imMin);
      nMIm = static_cast<int>(std::floor(span / std::log(a.mImStep))) + 1;
    } else {
      nMIm = 1;
    }
  }
  const std::vector<double> imGrid = refinedImGrid(avail, nMIm);
  if (refine) {
    std::vector<double> reList;
    reList.reserve(avail.size());
    for (const auto& v : avail) reList.push_back(v.first);
    std::sort(reList.begin(), reList.end());
    reList.erase(std::unique(reList.begin(), reList.end()), reList.end());
    st.mRe.reserve(reList.size() * imGrid.size());
    st.mIm.reserve(reList.size() * imGrid.size());
    for (double re : reList) {
      for (double im : imGrid) {
        st.mRe.push_back(re);
        st.mIm.push_back(im);
      }
    }
  } else {
    st.mRe.reserve(avail.size());
    st.mIm.reserve(avail.size());
    for (const auto& v : avail) {
      st.mRe.push_back(v.first);
      st.mIm.push_back(v.second);
    }
  }

  if (demo) {
    const auto [re, im] = resolveDemoM(trueRe, trueIm, a, st.mRe, st.mIm, c);
    st.trueRe = re;
    st.trueIm = im;
  }
  c.printf("refractive index m (initial/true) = {:g} {:+g}j\n", st.trueRe,
           st.trueIm);
  c.printf("refractive index grid (scan): {} value(s){}\n",
           static_cast<int>(st.mRe.size()),
           refine ? " (refined Im, bilinear interpolation)" : "");
  c.printf("tabular kernel mode, {}\n", st.src->describe().c_str());

  const double cbackScale = resolveCbackScale(a);
  const char* cbackName = a.tableCback == CbackConv::Auto
                              ? "auto (per family)"
                              : (a.tableCback == CbackConv::Pi4 ? "4pi"
                                                                : "dsigma");
  c.printf("Cback convention: {}, Beta scale {:g}\n", cbackName, cbackScale);
  // Helper: load (re, im). For the refined-Im scan we must hold the synthetic
  // Table alive for as long as `chs` (or any consumer reading `ch.tab`) is
  // in scope -- the synthetic pointer in `chs.ch[i].tab` is the only thing
  // tying the Channels to the underlying data. We accumulate owners in
  // `st.synthTab` for the lifetime of the RunSetup.
  auto load = [&](double re, double im) -> Channels {
    if (!refine)
      return loadTableChannels(*st.src, re, im, baseCh, a.tableExtrapolate,
                               a.tableRefWl, cbackScale);
    auto [chs, owned] = loadTableChannelsSynthetic(
        *st.src, re, im, baseCh, a.tableExtrapolate, a.tableRefWl, cbackScale);
    st.synthTabOwner.push_back(std::move(owned));
    return chs;
  };
  double capmin = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < st.mRe.size(); ++i) {
    const Channels chs = load(st.mRe[i], st.mIm[i]);
    capmin = std::min(capmin, chs.cap);
  }
  st.r1MaxEff = std::min(a.r1Max, capmin);
  if (st.r1MaxEff < a.r0Min)
    throw std::runtime_error(
        "table coverage in x limits r1_max = " + formatG6(st.r1MaxEff) +
        " um < r1_min = " + formatG6(a.r0Min) +
        " - decrease --r0-min, choose another --type, or extend the tables");
  c.printf("  effective r1_max = {:g} um (requested: {:g})\n", st.r1MaxEff,
           a.r1Max);

  st.kts.reserve(st.mRe.size());
  for (std::size_t i = 0; i < st.mRe.size(); ++i) {
    const Channels chs = load(st.mRe[i], st.mIm[i]);
    if (chs.ch.empty()) continue;
    st.kts.push_back(ktableBuild(chs, a.r0Min, st.r1MaxEff, a.dxMax));
  }
  c.printf("  table: {} points in r per m\n", st.kts.front().size());

  st.ds = refine ? depolSetBuildSynthetic(*st.src, st.mRe, st.mIm, depWls,
                                        a.tableRefWl, a.r0Min, st.r1MaxEff,
                                        a.dxMax, a.tableExtrapolate, c)
                 : depolSetBuild(*st.src, st.mRe, st.mIm, depWls, a.tableRefWl,
                                 a.r0Min, st.r1MaxEff, a.dxMax,
                                 a.tableExtrapolate, c);
  depolSetReport(st.ds, st.src->label(),
                 static_cast<int>(st.mRe.size()), c);
  return st;
}

}  // namespace csolve
