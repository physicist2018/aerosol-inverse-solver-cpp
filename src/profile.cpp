// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "profile.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "common.hpp"
#include "ensemble.hpp"
#include "mixture.hpp"
#include "monotone.hpp"
#include "smoothing.hpp"

namespace csolve {

namespace {

void smoothDistribution(const std::vector<double>& rGrid,
                        std::vector<double>& nAvg,
                        const std::vector<double>* w, double lamRel) {
  const int n = static_cast<int>(rGrid.size());
  if (n == 0) return;
  std::vector<char> ok(static_cast<std::size_t>(n), 0);
  int cnt = 0;
  for (int i = 0; i < n; ++i)
    if (isFinite(nAvg[static_cast<std::size_t>(i)])) {
      ok[static_cast<std::size_t>(i)] = 1;
      ++cnt;
    }
  if (cnt < 4) return;

  std::vector<double> t(static_cast<std::size_t>(cnt));
  std::vector<double> y(static_cast<std::size_t>(cnt));
  std::vector<double> wts(static_cast<std::size_t>(cnt));
  int k = 0;
  for (int i = 0; i < n; ++i) {
    if (!ok[static_cast<std::size_t>(i)]) continue;
    t[static_cast<std::size_t>(k)] = std::log(rGrid[static_cast<std::size_t>(i)]);
    y[static_cast<std::size_t>(k)] = nAvg[static_cast<std::size_t>(i)];
    wts[static_cast<std::size_t>(k)] =
        w ? (*w)[static_cast<std::size_t>(i)] : 1.0;
    ++k;
  }
  const double t0 = t[0], t1 = t[static_cast<std::size_t>(cnt - 1)];
  if (!(t1 > t0)) return;
  for (int i = 0; i < cnt; ++i)
    t[static_cast<std::size_t>(i)] =
        (t[static_cast<std::size_t>(i)] - t0) / (t1 - t0);

  double scale = 0.0;
  for (int i = 0; i < cnt; ++i)
    scale = std::max(scale, std::abs(y[static_cast<std::size_t>(i)]));
  if (!(scale > 0) || !isFinite(scale)) return;
  std::vector<double> ys(static_cast<std::size_t>(cnt));
  for (int i = 0; i < cnt; ++i) ys[static_cast<std::size_t>(i)] = y[static_cast<std::size_t>(i)] / scale;

  double wmax = 0.0;
  for (int i = 0; i < cnt; ++i) wmax = std::max(wmax, wts[static_cast<std::size_t>(i)]);
  double wden = wmax;
  if (wden <= 1e-300) wden = 1e-300;
  for (int i = 0; i < cnt; ++i) wts[static_cast<std::size_t>(i)] /= wden;
  wts[0] = 1e3;
  wts[static_cast<std::size_t>(cnt - 1)] = 1e3;

  if (cnt < 5) return;

  const std::vector<double> fit = smoothingSplineFit(t, ys, &wts, lamRel, t);
  k = 0;
  for (int i = 0; i < n; ++i) {
    if (!ok[static_cast<std::size_t>(i)]) continue;
    nAvg[static_cast<std::size_t>(i)] = fit[static_cast<std::size_t>(k)] * scale;
    ++k;
  }
}

}  // namespace

void initProfileScratch(const Args& a, double rMin, double rMax,
                        ProfileScratch& s) {
  if (s.nrOut == a.nrOut && s.rMin == rMin && s.rMax == rMax) return;
  s.nrOut = a.nrOut;
  s.rMin = rMin;
  s.rMax = rMax;
  s.rGrid = geomspace(rMin, rMax, a.nrOut);
  const auto [rq, wq] = quadratureGrid({rMin, rMax}, a.quadOrder, a.logSpan);
  s.rq = rq;
  s.wq = wq;
  s.spectra.cols.clear();
  s.spectra.nrq = 0;
}

Profile profileFinalize(const Args& a, const std::vector<Channel>& ch,
                        const std::vector<KTable>& kts, const Solutions& sols,
                        const std::vector<Geom>& geom, double rMin, double rMax,
                        const std::vector<double>& g1, const DepolSet* ds,
                        TableRepository* src, const MixtureData* mix,
                        const std::vector<double>* depWl,
                        const std::vector<double>* depVal,
                        Console* con, ProfileScratch* scratch) {
  (void)g1;
  const std::vector<double> emptyDep;
  Profile p;
  ProfileScratch localScratch;
  if (scratch == nullptr) {
    initProfileScratch(a, rMin, rMax, localScratch);
    scratch = &localScratch;
  } else {
    initProfileScratch(a, rMin, rMax, *scratch);
  }
  p.nr = a.nrOut;
  p.rGrid = scratch->rGrid;

  const int G = a.bestCount(sols.n);
  EnsembleResult ens = ensembleAverage(sols, G, geom, p.rGrid, true);

  const int ko = normalizeKernelOrder(a.kernelOrder);
  applyKernelToVolume(ko, p.rGrid, ens.avg);
  applyKernelToVolume(ko, p.rGrid, ens.low);
  applyKernelToVolume(ko, p.rGrid, ens.high);
  for (auto& m : ens.mat) applyKernelToVolume(ko, p.rGrid, m);

  p.nBest = ens.mat;
  p.nAvgRaw = ens.avg;
  p.nAvg = ens.avg;
  p.nLow = ens.low;
  p.nHigh = ens.high;
  p.mRe = ens.mRe;
  p.mIm = ens.mIm;
  if (ens.mix) {
    p.sfracMix = true;
    p.sfracNum = ens.sfracMean;
    p.sfracNumLow = ens.sfracLow;
    p.sfracNumHigh = ens.sfracHigh;
    p.sfracVol = volumeFraction(ens.sfracMean);
    p.sfracVolLow = volumeFraction(ens.sfracLow);
    p.sfracVolHigh = volumeFraction(ens.sfracHigh);
  }

  if (!a.noSmooth) {
    smoothDistribution(p.rGrid, p.nAvg, &ens.count, a.smoothLam);
    if (sols.monotone) clampNonNegative(p.nAvg);
  }
  if (sols.monotone) {
    clampNonNegative(p.nLow);
    clampNonNegative(p.nHigh);
  }
  p.vCum = cumulativeVolume(p.rGrid, p.nAvg);
  p.nBestCount = G;

  std::vector<int> bestIdx(static_cast<std::size_t>(G), 0);
  for (int t = 0; t < G; ++t) {
    bestIdx[static_cast<std::size_t>(t)] = sols.sol[static_cast<std::size_t>(t)].mIdx;
    if (bestIdx[static_cast<std::size_t>(t)] < 0 ||
        bestIdx[static_cast<std::size_t>(t)] >= static_cast<int>(kts.size()))
      throw std::runtime_error(
          "internal error: solution kernel index is out of range");
  }

  const std::vector<double>& rq = scratch->rq;
  const std::vector<double>& wq = scratch->wq;
  std::vector<double> navg0(static_cast<std::size_t>(p.nr), 0.0);
  for (int i = 0; i < p.nr; ++i)
    if (isFinite(p.nAvg[static_cast<std::size_t>(i)]))
      navg0[static_cast<std::size_t>(i)] = p.nAvg[static_cast<std::size_t>(i)];
  std::vector<double> nqVals(rq.size(), 0.0);
  for (std::size_t k = 0; k < rq.size(); ++k)
    nqVals[k] = interpClamped(rq[k], p.rGrid, navg0);

  const int nch = static_cast<int>(sols.sol[0].gFit.size());
  p.gFit.assign(static_cast<std::size_t>(nch), 0.0);
  for (int j = 0; j < nch; ++j) {
    double s = 0.0;
    for (std::size_t k = 0; k < rq.size(); ++k) {
      double ksum = 0.0;
      for (int t = 0; t < G; ++t)
        ksum += ktableKernel(kts[static_cast<std::size_t>(bestIdx[static_cast<std::size_t>(t)])], j, rq[k]);
      const double kavg = ksum / G;
      const double r = rq[k];
      const double q = 3.0 / (4.0 * kPi * r * r * r * r);
      s += wq[k] * kavg * q * nqVals[k];
    }
    p.gFit[static_cast<std::size_t>(j)] = s;
  }

  // Linear depolarization from S11/S22 convolved with the mean distribution.
  if (depolSetAvailable(ds)) {
    p.deltaLwl = ds->wl;
    std::vector<double> d11, d22;
    depolFromProfile(ds, bestIdx, rq, wq, nqVals, d11, d22, p.deltaL);
  }

  const std::vector<double>& depWlRef = depWl ? *depWl : emptyDep;
  const std::vector<double>& depValRef = depVal ? *depVal : emptyDep;
  if (a.spectra) {
    try {
      if (mix != nullptr)
        p.spectra = buildSpectraMix(a, sols, geom, rq, wq, ds, mix, ch, g1,
                                    depWlRef, depValRef, con, &scratch->spectra);
      else if (src != nullptr)
        p.spectra = buildSpectra(a, sols, geom, rq, wq, ds, *src, ch, g1,
                                 depWlRef, depValRef, con, &scratch->spectra);
    } catch (const std::exception&) {
      p.spectra.reset();
    }
  }

  // "Hollow" computed points from the mean distribution function.
  std::vector<SpectModel> meanModels;
  for (int t = 0; t < G; ++t) {
    if (mix != nullptr) {
      const int ci = bestIdx[static_cast<std::size_t>(t)];
      meanModels.push_back({mix->sphTab[static_cast<std::size_t>(ci)],
                            mix->nonTab[static_cast<std::size_t>(ci)],
                            mix->sfrac[static_cast<std::size_t>(ci)]});
      continue;
    }
    if (src == nullptr) continue;
    try {
      const Table& tab = src->get(sols.sol[static_cast<std::size_t>(t)].mRe,
                                  sols.sol[static_cast<std::size_t>(t)].mIm,
                                  a.tableExtrapolate);
      meanModels.push_back({nullptr, &tab, 0.0});
    } catch (const std::exception&) {
    }
  }
  if (p.spectra && !meanModels.empty())
    applyMeanDistributionComputed(*p.spectra, a, src, mix, ch, depWlRef, rq, wq,
                                  nqVals, meanModels, &scratch->spectra);

  p.moments = sizeMoments(p.nAvg, p.rGrid);
  p.count.assign(static_cast<std::size_t>(p.nr), 0.0);
  for (int t = 0; t < G; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    for (int i = 0; i < p.nr; ++i)
      if (p.rGrid[static_cast<std::size_t>(i)] >= s.r0 &&
          p.rGrid[static_cast<std::size_t>(i)] <= s.r1)
        p.count[static_cast<std::size_t>(i)] += 1.0;
  }
  p.modes = modeAnalysis(p.rGrid, p.nAvg, a.rSplit, p.count, a.modes);
  return p;
}

}  // namespace csolve
