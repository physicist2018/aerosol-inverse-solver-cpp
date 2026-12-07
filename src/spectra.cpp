// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "spectra.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "common.hpp"
#include "ensemble.hpp"
#include "mixture.hpp"
#include "stats.hpp"

namespace csolve {

namespace {

constexpr int kSlotAlpha = 0;
constexpr int kSlotBeta = 1;
constexpr int kSlotLidar = 2;
constexpr int kSlotDepol = 3;

std::vector<std::vector<double>> newMatrix(int rows, int cols) {
  return std::vector<std::vector<double>>(
      static_cast<std::size_t>(rows),
      std::vector<double>(static_cast<std::size_t>(cols),
                          std::numeric_limits<double>::quiet_NaN()));
}

// Raw (unscaled) cross-section columns of one table at one wavelength, evaluated
// on the fixed quadrature grid. Cached in `cache` (keyed by table + wavelength)
// so the expensive (table, wavelength) interpolation is done once per batch
// instead of once per altitude. Absent columns are NaN, matching spectrumColumn
// callers that gate on has* flags.
const SpectraColumnsCache::Raw& rawTableColumns(
    const Table& tab, double wlUm, const std::vector<double>& rq,
    Console* con, SpectraColumnsCache& cache) {
  if (cache.nrq != rq.size()) {
    cache.cols.clear();
    cache.nrq = rq.size();
  }
  const long long wlKey = static_cast<long long>(wlUm * 1e7 + 0.5);
  const std::tuple<const Table*, long long> key{&tab, wlKey};
  if (const auto it = cache.cols.find(key); it != cache.cols.end())
    return it->second;

  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::size_t n = rq.size();
  const bool canExt = tab.hasCext && !tab.spCext.empty();
  const bool canBack = tab.hasCback && !tab.spCback.empty();
  const bool canS11 = tab.hasS11 && !tab.spS11.empty();
  const bool canS22 = tab.hasS22 && !tab.spS22.empty();
  SpectraColumnsCache::Raw raw;
  raw.ext.assign(n, nan);
  raw.back.assign(n, nan);
  raw.s11.assign(n, nan);
  raw.s22.assign(n, nan);
  for (std::size_t k = 0; k < n; ++k) {
    const double x = 2.0 * kPi * rq[k] / wlUm;
    if (canExt) raw.ext[k] = spectrumColumn(tab, tab.spCext, x, wlUm, con);
    if (canBack) raw.back[k] = spectrumColumn(tab, tab.spCback, x, wlUm, con);
    if (canS11) raw.s11[k] = spectrumColumn(tab, tab.spS11, x, wlUm, con);
    if (canS22) raw.s22[k] = spectrumColumn(tab, tab.spS22, x, wlUm, con);
  }
  return cache.cols.emplace(key, std::move(raw)).first->second;
}

bool sameWavelength(double a, double b) {
  return std::abs(a - b) <=
         1e-6 * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

std::vector<double> dedupeSpectrumGrid(std::vector<double> v) {
  std::vector<double> out;
  for (double x : v) {
    if (!isFinite(x)) continue;
    if (!out.empty() &&
        std::abs(x - out.back()) <= 1e-6 * std::max(1.0, std::abs(x)))
      continue;
    out.push_back(x);
  }
  return out;
}

SpectrumSet aggregateSpectrum(const std::vector<std::vector<double>>& vals,
                              const std::vector<double>& wlNm, int limit) {
  SpectrumSet s;
  const std::size_t nw = wlNm.size();
  s.mean.assign(nw, std::numeric_limits<double>::quiet_NaN());
  s.low.assign(nw, std::numeric_limits<double>::quiet_NaN());
  s.high.assign(nw, std::numeric_limits<double>::quiet_NaN());
  std::size_t nc = vals.size();
  if (limit > 0 && nc > static_cast<std::size_t>(limit))
    nc = static_cast<std::size_t>(limit);
  s.curves.assign(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(nc));
  for (std::size_t i = 0; i < nw; ++i) {
    double mn = std::numeric_limits<double>::infinity();
    double mx = -std::numeric_limits<double>::infinity();
    double sum = 0.0;
    int cnt = 0;
    for (const auto& v : vals) {
      const double x = v[i];
      if (!isFinite(x)) continue;
      sum += x;
      ++cnt;
      mn = std::min(mn, x);
      mx = std::max(mx, x);
    }
    if (cnt == 0) continue;
    s.mean[i] = sum / cnt;
    s.low[i] = mn;
    s.high[i] = mx;
  }
  return s;
}

std::vector<WlPoint> measuredLidarPoints(const std::vector<WlPoint>& alpha,
                                         const std::vector<WlPoint>& beta) {
  std::vector<WlPoint> out;
  for (const WlPoint& pa : alpha) {
    if (!isFinite(pa.value)) continue;
    bool found = false;
    WlPoint pb;
    for (const WlPoint& b : beta)
      if (isFinite(b.value) && b.value > 0 &&
          sameWavelength(pa.wlNm, b.wlNm)) {
        pb = b;
        found = true;
        break;
      }
    if (!found) continue;
    bool dup = false;
    for (const WlPoint& p : out)
      if (sameWavelength(p.wlNm, pa.wlNm)) dup = true;
    if (dup) continue;
    const double v = pa.value / pb.value;
    if (isFinite(v)) out.push_back({pa.wlNm, v});
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const WlPoint& a, const WlPoint& b) {
                     return a.wlNm < b.wlNm;
                   });
  return out;
}

std::vector<double> inputWavelengthsNm(const std::vector<Channel>& ch,
                                       const std::vector<double>& depWl) {
  std::vector<double> out;
  auto add = [&](double wlUm) {
    if (!(wlUm > 0) || !isFinite(wlUm)) return;
    const double nm = wlUm * 1e3;
    for (double v : out)
      if (sameWavelength(v, nm)) return;
    out.push_back(nm);
  };
  for (const Channel& c : ch) add(c.wlUm);
  for (double wl : depWl) add(wl);
  std::sort(out.begin(), out.end());
  return out;
}

void measuredSpectrumPoints(const std::vector<Channel>& ch,
                            const std::vector<double>& g1,
                            const std::vector<double>& depWl,
                            const std::vector<double>& depVal,
                            std::vector<WlPoint>& alpha,
                            std::vector<WlPoint>& beta,
                            std::vector<WlPoint>& delta) {
  for (std::size_t j = 0; j < ch.size(); ++j) {
    if (j >= g1.size() || !isFinite(g1[j])) continue;
    const WlPoint p{ch[j].wlUm * 1e3, g1[j]};
    if (ch[j].kind == ChKind::Beta)
      beta.push_back(p);
    else
      alpha.push_back(p);
  }
  for (std::size_t k = 0; k < depWl.size(); ++k) {
    if (k >= depVal.size() || !isFinite(depVal[k]) || !(depWl[k] > 0)) continue;
    delta.push_back({depWl[k] * 1e3, depVal[k]});
  }
}

bool interpAtWavelength(const std::vector<double>& xs,
                        const std::vector<double>& ys, double x, double& out) {
  const int n = static_cast<int>(xs.size());
  if (n == 0 || static_cast<int>(ys.size()) < n || !isFinite(x)) return false;
  int i = static_cast<int>(std::lower_bound(xs.begin(), xs.end(), x) - xs.begin());
  for (int j : {i - 1, i})
    if (j >= 0 && j < n && sameWavelength(xs[static_cast<std::size_t>(j)], x) &&
        isFinite(ys[static_cast<std::size_t>(j)])) {
      out = ys[static_cast<std::size_t>(j)];
      return true;
    }
  int jl = -1, jr = -1;
  for (int j = i - 1; j >= 0; --j)
    if (isFinite(ys[static_cast<std::size_t>(j)])) {
      jl = j;
      break;
    }
  for (int j = i; j < n; ++j)
    if (isFinite(xs[static_cast<std::size_t>(j)]) &&
        isFinite(ys[static_cast<std::size_t>(j)])) {
      jr = j;
      break;
    }
  if (jl < 0 || jr < 0) return false;
  const double x0 = xs[static_cast<std::size_t>(jl)];
  const double x1 = xs[static_cast<std::size_t>(jr)];
  if (!(x1 > x0)) {
    out = ys[static_cast<std::size_t>(jl)];
    return true;
  }
  double t = (x - x0) / (x1 - x0);
  t = std::clamp(t, 0.0, 1.0);
  out = ys[static_cast<std::size_t>(jl)] +
        t * (ys[static_cast<std::size_t>(jr)] - ys[static_cast<std::size_t>(jl)]);
  return true;
}

const std::vector<double>* setCurve(const SpectrumSet& set) {
  return set.meanDist.empty() ? &set.mean : &set.meanDist;
}

std::vector<WlPoint> missingSpectrumPoints(const std::vector<double>& wls,
                                           const std::vector<double>& grid,
                                           const SpectrumSet& set) {
  std::vector<WlPoint> out;
  for (double wl : wls) {
    bool measured = false;
    for (const WlPoint& m : set.meas)
      if (sameWavelength(m.wlNm, wl) && isFinite(m.value)) {
        measured = true;
        break;
      }
    if (measured) continue;
    double v = 0.0;
    if (!interpAtWavelength(grid, *setCurve(set), wl, v)) continue;
    out.push_back({wl, v});
  }
  return out;
}

}  // namespace

bool SpectrumSet::usable() const {
  for (double v : mean)
    if (isFinite(v)) return true;
  return false;
}

std::vector<SpectrumPanelRef> spectrumPanels(const Spectra& sp) {
  std::vector<SpectrumPanelRef> out;
  auto add = [&](int slot, const char* suffix, const char* title,
                 const char* ylabel, bool sciY,
                 const std::optional<SpectrumSet>& set) {
    (void)slot;
    if (!set || !set->usable()) return;
    out.push_back({suffix, title, ylabel, sciY, &*set});
  };
  add(kSlotAlpha, "alpha", "Extinction coefficient α(λ)",
      "α, 1/m", true, sp.alpha);
  add(kSlotBeta, "beta", "Backscatter coefficient β(λ)",
      "β, 1/(m sr)", true, sp.beta);
  add(kSlotLidar, "lidar", "Lidar ratio S(λ)", "S = α/β, sr", false,
      sp.lidar);
  add(kSlotDepol, "depol", "Linear depolarization δ_{l}(λ)",
      "δ_{l}, %", false, sp.delta);
  return out;
}

double spectrumColumn(const Table& t, const Spline& sp, double x, double wlUm,
                      Console* c) {
  const double xc = std::clamp(x, t.xMin, t.xMax);
  if (xc != x && !t.specClampWarned) {
    t.specClampWarned = true;
    if (c != nullptr)
      c->warnf(
          "[warning] {}: spectrum requested at x = {:g} outside [{:g}, {:g}] for "
          "lambda = {:g} nm - x is clamped\n",
          t.path.c_str(), x, t.xMin, t.xMax, wlUm * 1e3);
  }
  return std::exp(sp.eval(std::log(xc)));
}

std::optional<std::vector<double>> spectrumWavelengths(
    const Args& a, const std::vector<Channel>& ch,
    const std::vector<double>& depWl, const DepolSet* ds) {
  double lo = std::numeric_limits<double>::infinity();
  double hi = -std::numeric_limits<double>::infinity();
  std::vector<double> pts;
  auto add = [&](double wlUm) {
    if (!(wlUm > 0) || !isFinite(wlUm)) return;
    const double nm = wlUm * 1e3;
    pts.push_back(nm);
    lo = std::min(lo, nm);
    hi = std::max(hi, nm);
  };
  for (const Channel& c : ch) add(c.wlUm);
  for (double wl : depWl) add(wl);
  if (ds != nullptr)
    for (double wl : ds->wl) add(wl);
  if (a.spectrumWlMin > 0) lo = a.spectrumWlMin;
  if (a.spectrumWlMax > 0) hi = a.spectrumWlMax;
  if (!isFinite(lo) || !isFinite(hi)) return std::nullopt;
  if (!(hi > lo)) {
    lo *= 0.8;
    hi *= 1.25;
  }
  if (!(hi > lo)) return std::nullopt;
  const int n = std::max(a.spectrumPoints, 2);
  std::vector<double> grid = linspace(lo, hi, n);
  grid.insert(grid.end(), pts.begin(), pts.end());
  std::sort(grid.begin(), grid.end());
  return dedupeSpectrumGrid(std::move(grid));
}

std::optional<Spectra> buildSpectra(const Args& a, const Solutions& sols,
                                    const std::vector<Geom>& geom,
                                    const std::vector<double>& rq,
                                    const std::vector<double>& wq,
                                    const DepolSet* ds, TableSource& src,
                                    const std::vector<Channel>& ch,
                                    const std::vector<double>& g1,
                                    const std::vector<double>& depWl,
                                    const std::vector<double>& depVal,
                                    Console* con, SpectraColumnsCache* cache) {
  if (!a.spectra || sols.n == 0 || rq.empty() || geom.empty())
    return std::nullopt;
  SpectraColumnsCache localCache;
  if (cache == nullptr) cache = &localCache;
  const auto wlOpt = spectrumWavelengths(a, ch, depWl, ds);
  if (!wlOpt) return std::nullopt;
  const std::vector<double>& wlNm = *wlOpt;

  int G = a.bestCount(sols.n);
  if (G > sols.n) G = sols.n;
  if (G < 1) return std::nullopt;

  const int ko = normalizeKernelOrder(a.kernelOrder);
  const double cbackScale = a.tableCback4pi ? 1.0 / (4.0 * kPi) : 1.0;

  std::vector<std::vector<double>> vol(static_cast<std::size_t>(G));
  std::vector<const Table*> tabs(static_cast<std::size_t>(G), nullptr);
  for (int t = 0; t < G; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    const int gi = s.geomIndex;
    if (gi < 0 || gi >= static_cast<int>(geom.size())) return std::nullopt;
    vol[static_cast<std::size_t>(t)].resize(rq.size());
    for (std::size_t k = 0; k < rq.size(); ++k)
      vol[static_cast<std::size_t>(t)][k] =
          distAt(s, geom[static_cast<std::size_t>(gi)], rq[k]) *
          kernelToVolumeRatio(ko, rq[k]);
    tabs[static_cast<std::size_t>(t)] =
        &src.get(s.mRe, s.mIm, a.tableExtrapolate);
  }

  std::vector<const Table*> uniqTabs;
  std::map<const Table*, int> uniqIdx;
  std::vector<int> tabOf(static_cast<std::size_t>(G), 0);
  for (int t = 0; t < G; ++t) {
    const Table* tab = tabs[static_cast<std::size_t>(t)];
    if (uniqIdx.find(tab) == uniqIdx.end()) {
      uniqIdx[tab] = static_cast<int>(uniqTabs.size());
      uniqTabs.push_back(tab);
    }
    tabOf[static_cast<std::size_t>(t)] = uniqIdx[tab];
  }
  const int nu = static_cast<int>(uniqTabs.size());
  const int nrq = static_cast<int>(rq.size());
  auto ext = newMatrix(nu, nrq);
  auto back = newMatrix(nu, nrq);
  auto s11 = newMatrix(nu, nrq);
  auto s22 = newMatrix(nu, nrq);

  const int nw = static_cast<int>(wlNm.size());
  auto alphaV = newMatrix(G, nw);
  auto betaV = newMatrix(G, nw);
  auto lidarV = newMatrix(G, nw);
  auto deltaV = newMatrix(G, nw);
  const bool useDepol = depolSetAvailable(ds);

  for (int iw = 0; iw < nw; ++iw) {
    const double wlUm = wlNm[static_cast<std::size_t>(iw)] * 1e-3;
    const double sc = kUm2ToM2 * std::pow(wlUm / a.tableRefWl, 2.0);
    for (int ui = 0; ui < nu; ++ui) {
      const Table& tab = *uniqTabs[static_cast<std::size_t>(ui)];
      const bool canExt = tab.hasCext && !tab.spCext.empty();
      const bool canBack = tab.hasCback && !tab.spCback.empty();
      const bool canS = useDepol && tab.hasS11 && tab.hasS22 &&
                        !tab.spS11.empty() && !tab.spS22.empty();
      const SpectraColumnsCache::Raw& raw =
          rawTableColumns(tab, wlUm, rq, con, *cache);
      for (int k = 0; k < nrq; ++k) {
        const std::size_t kk = static_cast<std::size_t>(k);
        const std::size_t uu = static_cast<std::size_t>(ui);
        if (canExt) ext[uu][kk] = sc * raw.ext[kk];
        if (canBack) back[uu][kk] = sc * cbackScale * raw.back[kk];
        if (canS) {
          s11[uu][kk] = sc * raw.s11[kk];
          s22[uu][kk] = sc * raw.s22[kk];
        }
      }
    }
    for (int t = 0; t < G; ++t) {
      const int ui = tabOf[static_cast<std::size_t>(t)];
      double sumE = 0.0, sumB = 0.0, sum11 = 0.0, sum22 = 0.0;
      for (int k = 0; k < nrq; ++k) {
        const double w = wq[static_cast<std::size_t>(k)] *
                         qDvol(rq[static_cast<std::size_t>(k)]) *
                         vol[static_cast<std::size_t>(t)][static_cast<std::size_t>(k)];
        if (w == 0) continue;
        sumE += w * ext[static_cast<std::size_t>(ui)][static_cast<std::size_t>(k)];
        sumB += w * back[static_cast<std::size_t>(ui)][static_cast<std::size_t>(k)];
        sum11 += w * s11[static_cast<std::size_t>(ui)][static_cast<std::size_t>(k)];
        sum22 += w * s22[static_cast<std::size_t>(ui)][static_cast<std::size_t>(k)];
      }
      alphaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = sumE;
      betaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = sumB;
      if (isFinite(sum11) && isFinite(sum22) && sum11 + sum22 > 0)
        deltaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] =
            (sum11 - sum22) / (sum11 + sum22) * 100.0;
    }
  }

  Spectra sp;
  sp.wlNm = wlNm;
  sp.g = G;
  sp.alpha = aggregateSpectrum(alphaV, wlNm, a.plotBestLimit);
  sp.beta = aggregateSpectrum(betaV, wlNm, a.plotBestLimit);
  for (int t = 0; t < G; ++t)
    for (int iw = 0; iw < nw; ++iw) {
      const double aa = alphaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)];
      const double bb = betaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)];
      if (isFinite(aa) && isFinite(bb) && bb > 0) {
        const double v = aa / bb;
        if (isFinite(v)) lidarV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = v;
      }
    }
  sp.lidar = aggregateSpectrum(lidarV, wlNm, a.plotBestLimit);
  sp.delta = aggregateSpectrum(deltaV, wlNm, a.plotBestLimit);

  std::vector<WlPoint> measA, measB, measD;
  measuredSpectrumPoints(ch, g1, depWl, depVal, measA, measB, measD);
  sp.alpha->meas = measA;
  sp.beta->meas = measB;
  sp.delta->meas = measD;
  sp.alpha->measName = "measured alpha";
  sp.beta->measName = "measured beta";
  sp.lidar->meas = measuredLidarPoints(measA, measB);
  sp.lidar->measName = "measured S";
  sp.delta->measName = "measured delta_l";

  const std::vector<double> gapWl = inputWavelengthsNm(ch, depWl);
  sp.alpha->computed = missingSpectrumPoints(gapWl, wlNm, *sp.alpha);
  sp.beta->computed = missingSpectrumPoints(gapWl, wlNm, *sp.beta);
  sp.lidar->computed = missingSpectrumPoints(gapWl, wlNm, *sp.lidar);
  sp.delta->computed = missingSpectrumPoints(gapWl, wlNm, *sp.delta);
  return sp;
}

// Sphere fraction by volume. In the mixture model K_mix = sfrac*K_sphere +
// (1-sfrac)*K_nonsphere both components share the same r-grid and the same
// size distribution (see README, "Смесь sphere+..."), so spheres and
// nonspheres of equal r carry equal volume and the volume fraction coincides
// with the number (concentration) fraction.
double volumeFraction(double p) {
  if (!isFinite(p)) return std::numeric_limits<double>::quiet_NaN();
  return p;
}

namespace {

double blend2(double ws, double vs, double wN, double vN) {
  if (std::isnan(vs)) {
    if (ws == 0) return vN;
    return std::numeric_limits<double>::quiet_NaN();
  }
  if (std::isnan(vN)) {
    if (wN == 0) return vs;
    return std::numeric_limits<double>::quiet_NaN();
  }
  return ws * vs + wN * vN;
}


struct Columns {
  std::vector<double> ext, back, s11, s22;
};

Columns spectrumColumns(const SpectModel& m, double cbackSph, double cbackNon,
                        double wlUm, double refWl,
                        const std::vector<double>& rq,
                        SpectraColumnsCache& cache, Console* sphCon,
                        Console* nonCon) {
  Columns c;
  const std::size_t n = rq.size();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  c.ext.assign(n, nan);
  c.back.assign(n, nan);
  c.s11.assign(n, nan);
  c.s22.assign(n, nan);
  const double sc = kUm2ToM2 * std::pow(wlUm / refWl, 2.0);
  const double ws = m.sph ? m.sfrac : 0.0;
  const double wN = 1.0 - ws;
  const SpectraColumnsCache::Raw* rawS =
      m.sph ? &rawTableColumns(*m.sph, wlUm, rq, sphCon, cache) : nullptr;
  const SpectraColumnsCache::Raw* rawN =
      m.non ? &rawTableColumns(*m.non, wlUm, rq, nonCon, cache) : nullptr;
  for (std::size_t k = 0; k < n; ++k) {
    double eS = nan, bS = nan, a1S = nan, a2S = nan;
    if (rawS != nullptr) {
      eS = sc * rawS->ext[k];
      bS = sc * cbackSph * rawS->back[k];
      a1S = sc * rawS->s11[k];
      a2S = sc * rawS->s22[k];
    }
    double eN = nan, bN = nan, a1N = nan, a2N = nan;
    if (rawN != nullptr) {
      eN = sc * rawN->ext[k];
      bN = sc * cbackNon * rawN->back[k];
      a1N = sc * rawN->s11[k];
      a2N = sc * rawN->s22[k];
    }
    c.ext[k] = blend2(ws, eS, wN, eN);
    c.back[k] = blend2(ws, bS, wN, bN);
    c.s11[k] = blend2(ws, a1S, wN, a1N);
    c.s22[k] = blend2(ws, a2S, wN, a2N);
  }
  return c;
}

void convolveColumns(const Columns& c, const std::vector<double>& rq,
                     const std::vector<double>& wq,
                     const std::vector<double>& dist, double& e, double& b,
                     double& a1, double& a2) {
  e = b = a1 = a2 = 0.0;
  for (std::size_t k = 0; k < rq.size(); ++k) {
    const double w = wq[k] * qDvol(rq[k]) * dist[k];
    if (w == 0) continue;
    e += w * c.ext[k];
    b += w * c.back[k];
    a1 += w * c.s11[k];
    a2 += w * c.s22[k];
  }
}

struct WeightedModel {
  SpectModel model;
  double w = 1.0;
};

Columns meanColumns(const std::vector<WeightedModel>& models, double cbackSph,
                    double cbackNon, double wlUm, double refWl,
                    const std::vector<double>& rq, SpectraColumnsCache& cache,
                    Console* sphCon, Console* nonCon) {
  const std::size_t n = rq.size();
  Columns out;
  out.ext.assign(n, std::numeric_limits<double>::quiet_NaN());
  out.back.assign(n, std::numeric_limits<double>::quiet_NaN());
  out.s11.assign(n, std::numeric_limits<double>::quiet_NaN());
  out.s22.assign(n, std::numeric_limits<double>::quiet_NaN());
  std::vector<double> sum[4] = {std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0)};
  std::vector<double> cnt[4] = {std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0),
                                std::vector<double>(n, 0.0)};
  for (const WeightedModel& wm : models) {
    if (wm.model.sph == nullptr && wm.model.non == nullptr) continue;
    const Columns c = spectrumColumns(wm.model, cbackSph, cbackNon, wlUm, refWl,
                                      rq, cache, sphCon, nonCon);
    const std::vector<double>* cols[4] = {&c.ext, &c.back, &c.s11, &c.s22};
    std::vector<double>* dst[4] = {&out.ext, &out.back, &out.s11, &out.s22};
    for (int q = 0; q < 4; ++q) {
      for (std::size_t k = 0; k < n; ++k) {
        const double v = (*cols[q])[k];
        if (isFinite(v)) {
          sum[q][k] += wm.w * v;
          cnt[q][k] += wm.w;
        }
      }
    }
    (void)dst;
  }
  for (int q = 0; q < 4; ++q)
    for (std::size_t k = 0; k < n; ++k)
      if (cnt[q][k] > 0) {
        const double v = sum[q][k] / cnt[q][k];
        if (q == 0) out.ext[k] = v;
        if (q == 1) out.back[k] = v;
        if (q == 2) out.s11[k] = v;
        if (q == 3) out.s22[k] = v;
      }
  return out;
}

}  // namespace

std::optional<Spectra> buildSpectraMix(const Args& a, const Solutions& sols,
                                       const std::vector<Geom>& geom,
                                       const std::vector<double>& rq,
                                       const std::vector<double>& wq,
                                       const DepolSet* ds,
                                       const MixtureData* mix,
                                       const std::vector<Channel>& ch,
                                       const std::vector<double>& g1,
                                       const std::vector<double>& depWl,
                                       const std::vector<double>& depVal,
                                       Console* con,
                                       SpectraColumnsCache* cache) {
  if (!a.spectra || mix == nullptr || sols.n == 0 || rq.empty() ||
      geom.empty())
    return std::nullopt;
  SpectraColumnsCache localCache;
  if (cache == nullptr) cache = &localCache;
  const auto wlOpt = spectrumWavelengths(a, ch, depWl, ds);
  if (!wlOpt) return std::nullopt;
  const std::vector<double>& wlNm = *wlOpt;
  int G = a.bestCount(sols.n);
  if (G > sols.n) G = sols.n;
  if (G < 1) return std::nullopt;

  const int ko = normalizeKernelOrder(a.kernelOrder);
  const double refWl = a.tableRefWl;
  const double cbackSph = mix->cbackSph, cbackNon = mix->cbackNon;

  std::vector<std::vector<double>> vol(static_cast<std::size_t>(G));
  std::vector<SpectModel> models(static_cast<std::size_t>(G));
  for (int t = 0; t < G; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    const int gi = s.geomIndex;
    if (gi < 0 || gi >= static_cast<int>(geom.size())) return std::nullopt;
    vol[static_cast<std::size_t>(t)].resize(rq.size());
    for (std::size_t k = 0; k < rq.size(); ++k)
      vol[static_cast<std::size_t>(t)][k] =
          distAt(s, geom[static_cast<std::size_t>(gi)], rq[k]) *
          kernelToVolumeRatio(ko, rq[k]);
    const int ci = s.mIdx;
    if (ci < 0 || ci >= static_cast<int>(mix->sphTab.size()))
      return std::nullopt;
    models[static_cast<std::size_t>(t)] = SpectModel{
        mix->sphTab[static_cast<std::size_t>(ci)],
        mix->nonTab[static_cast<std::size_t>(ci)],
        mix->sfrac[static_cast<std::size_t>(ci)]};
  }

  const int nw = static_cast<int>(wlNm.size());
  auto alphaV = newMatrix(G, nw);
  auto betaV = newMatrix(G, nw);
  auto lidarV = newMatrix(G, nw);
  auto deltaV = newMatrix(G, nw);
  for (int iw = 0; iw < nw; ++iw) {
    const double wlUm = wlNm[static_cast<std::size_t>(iw)] * 1e-3;
    for (int t = 0; t < G; ++t) {
      const Columns cols = spectrumColumns(
          models[static_cast<std::size_t>(t)], cbackSph, cbackNon, wlUm, refWl,
          rq, *cache, con, con);
      double e = 0.0, b = 0.0, a1 = 0.0, a2 = 0.0;
      convolveColumns(cols, rq, wq, vol[static_cast<std::size_t>(t)], e, b, a1,
                      a2);
      alphaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = e;
      betaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = b;
      if (isFinite(a1) && isFinite(a2) && a1 + a2 > 0)
        deltaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] =
            (a1 - a2) / (a1 + a2) * 100.0;
    }
  }
  for (int t = 0; t < G; ++t)
    for (int iw = 0; iw < nw; ++iw) {
      const double x = alphaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)];
      const double y = betaV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)];
      if (isFinite(x) && isFinite(y) && y > 0) {
        const double v = x / y;
        if (isFinite(v)) lidarV[static_cast<std::size_t>(t)][static_cast<std::size_t>(iw)] = v;
      }
    }

  Spectra sp;
  sp.wlNm = wlNm;
  sp.g = G;
  sp.alpha = aggregateSpectrum(alphaV, wlNm, a.plotBestLimit);
  sp.beta = aggregateSpectrum(betaV, wlNm, a.plotBestLimit);
  sp.lidar = aggregateSpectrum(lidarV, wlNm, a.plotBestLimit);
  sp.delta = aggregateSpectrum(deltaV, wlNm, a.plotBestLimit);
  std::vector<WlPoint> measA, measB, measD;
  measuredSpectrumPoints(ch, g1, depWl, depVal, measA, measB, measD);
  sp.alpha->meas = measA;
  sp.beta->meas = measB;
  sp.delta->meas = measD;
  sp.alpha->measName = "measured alpha";
  sp.beta->measName = "measured beta";
  sp.lidar->meas = measuredLidarPoints(measA, measB);
  sp.lidar->measName = "measured S";
  sp.delta->measName = "measured delta_l";
  return sp;
}

void applyMeanDistributionComputed(Spectra& sp, const Args& a, TableSource* src,
                                   const MixtureData* mix,
                                   const std::vector<Channel>& ch,
                                   const std::vector<double>& depWl,
                                   const std::vector<double>& rq,
                                   const std::vector<double>& wq,
                                   const std::vector<double>& meanNq,
                                   const std::vector<SpectModel>& models,
                                   SpectraColumnsCache* cache) {
  if (sp.wlNm.empty() || meanNq.empty() || models.empty()) return;
  SpectraColumnsCache localCache;
  if (cache == nullptr) cache = &localCache;

  using Key = std::tuple<const Table*, const Table*, double>;
  std::map<Key, int> cnt;
  std::vector<Key> order;
  for (const SpectModel& m : models) {
    const Key k{m.sph, m.non, m.sfrac};
    if (cnt.find(k) == cnt.end()) order.push_back(k);
    ++cnt[k];
  }
  std::vector<WeightedModel> wm;
  wm.reserve(order.size());
  for (const Key& k : order)
    wm.push_back({SpectModel{std::get<0>(k), std::get<1>(k), std::get<2>(k)},
                  static_cast<double>(cnt[k])});

  const double refWl = a.tableRefWl;
  double cbackSph = 0.0, cbackNon = 1.0;
  if (a.tableCback4pi) cbackNon = 1.0 / (4.0 * kPi);
  Console* sphCon = nullptr;
  Console* nonCon = nullptr;
  if (mix != nullptr) {
    cbackSph = mix->cbackSph;
    cbackNon = mix->cbackNon;
  }
  (void)src;
  (void)sphCon;
  (void)nonCon;

  const std::size_t nw = sp.wlNm.size();
  std::vector<double> meanA(nw), meanB(nw), meanL(nw), meanD(nw);
  for (std::size_t iw = 0; iw < nw; ++iw) {
    const Columns cols = meanColumns(wm, cbackSph, cbackNon,
                                     sp.wlNm[iw] * 1e-3, refWl, rq, *cache,
                                     sphCon, nonCon);
    double e = 0.0, b = 0.0, a1 = 0.0, a2 = 0.0;
    convolveColumns(cols, rq, wq, meanNq, e, b, a1, a2);
    meanA[iw] = e;
    meanB[iw] = b;
    meanL[iw] = (isFinite(e) && isFinite(b) && b > 0)
                    ? e / b
                    : std::numeric_limits<double>::quiet_NaN();
    meanD[iw] = (isFinite(a1) && isFinite(a2) && a1 + a2 > 0)
                    ? (a1 - a2) / (a1 + a2) * 100.0
                    : std::numeric_limits<double>::quiet_NaN();
  }

  const std::vector<double> gapWl = inputWavelengthsNm(ch, depWl);
  struct Entry {
    SpectrumSet* set;
    const std::vector<double>* curve;
  };
  Entry entries[4] = {{sp.alpha ? &*sp.alpha : nullptr, &meanA},
                      {sp.beta ? &*sp.beta : nullptr, &meanB},
                      {sp.lidar ? &*sp.lidar : nullptr, &meanL},
                      {sp.delta ? &*sp.delta : nullptr, &meanD}};
  for (const Entry& e : entries) {
    if (e.set == nullptr) continue;
    e.set->meanDist = *e.curve;
    e.set->computed = missingSpectrumPoints(gapWl, sp.wlNm, *e.set);
  }
}

}  // namespace csolve
