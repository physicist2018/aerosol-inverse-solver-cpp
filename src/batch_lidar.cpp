// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "batch_detail.hpp"
#include "common.hpp"
#include "smoothing.hpp"

namespace csolve {

namespace {

double nanmedian(std::vector<double> v) {
  v.erase(std::remove_if(v.begin(), v.end(), [](double x) { return !isFinite(x); }),
          v.end());
  if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
  std::sort(v.begin(), v.end());
  const std::size_t m = v.size();
  if (m % 2 == 1) return v[m / 2];
  return 0.5 * (v[m / 2 - 1] + v[m / 2]);
}

std::vector<double> windowedMedian(const std::vector<double>& s, int nAlt,
                                   int nl) {
  std::vector<double> out(static_cast<std::size_t>(nAlt * nl),
                          std::numeric_limits<double>::quiet_NaN());
  std::vector<double> col;
  for (int h = 0; h < nAlt; ++h) {
    const int lo = h > 0 ? h - 1 : 0;
    const int hi = std::min(h + 2, nAlt);
    for (int li = 0; li < nl; ++li) {
      col.clear();
      for (int k = lo; k < hi; ++k)
        col.push_back(s[static_cast<std::size_t>(k * nl + li)]);
      out[static_cast<std::size_t>(h * nl + li)] = nanmedian(col);
    }
  }
  return out;
}

constexpr double kNpFloor = 1e-300;

double npMaxFloor(double v) {
  if (std::isnan(v)) return std::numeric_limits<double>::quiet_NaN();
  return v > kNpFloor ? v : kNpFloor;
}

std::vector<double> smoothRefProfile(const std::vector<double>& alt,
                                     const std::vector<double>& s, int nAlt,
                                     int nl) {
  std::vector<double> out(static_cast<std::size_t>(nAlt * nl),
                          std::numeric_limits<double>::quiet_NaN());
  if (nAlt < 5) return windowedMedian(s, nAlt, nl);
  std::vector<double> t(static_cast<std::size_t>(nAlt));
  for (int i = 0; i < nAlt; ++i) t[static_cast<std::size_t>(i)] = alt[static_cast<std::size_t>(i)] - alt[0];
  const double span = t[static_cast<std::size_t>(nAlt - 1)] - t[0];
  if (!(span > 0)) return windowedMedian(s, nAlt, nl);
  for (int i = 0; i < nAlt; ++i) t[static_cast<std::size_t>(i)] /= span;

  for (int li = 0; li < nl; ++li) {
    std::vector<int> ok;
    for (int h = 0; h < nAlt; ++h)
      if (isFinite(s[static_cast<std::size_t>(h * nl + li)])) ok.push_back(h);
    const int cnt = static_cast<int>(ok.size());
    if (cnt < 5) {
      const std::vector<double> med = windowedMedian(s, nAlt, nl);
      for (int h = 0; h < nAlt; ++h)
        out[static_cast<std::size_t>(h * nl + li)] =
            med[static_cast<std::size_t>(h * nl + li)];
      continue;
    }
    double scale = 0.0;
    for (int k : ok)
      scale = std::max(scale, std::abs(s[static_cast<std::size_t>(k * nl + li)]));
    if (!(scale > 0) || !isFinite(scale)) {
      const std::vector<double> med = windowedMedian(s, nAlt, nl);
      for (int h = 0; h < nAlt; ++h)
        out[static_cast<std::size_t>(h * nl + li)] =
            med[static_cast<std::size_t>(h * nl + li)];
      continue;
    }
    std::vector<double> xv(static_cast<std::size_t>(cnt)), yv(static_cast<std::size_t>(cnt));
    for (int idx = 0; idx < cnt; ++idx) {
      const int k = ok[static_cast<std::size_t>(idx)];
      xv[static_cast<std::size_t>(idx)] = t[static_cast<std::size_t>(k)];
      yv[static_cast<std::size_t>(idx)] =
          s[static_cast<std::size_t>(k * nl + li)] / scale;
    }
    const std::vector<double> fit = smoothingSplineFit(xv, yv, nullptr, 1.0, xv);
    for (int idx = 0; idx < cnt; ++idx) {
      const int k = ok[static_cast<std::size_t>(idx)];
      out[static_cast<std::size_t>(k * nl + li)] =
          fit[static_cast<std::size_t>(idx)] * scale;
    }
  }
  return out;
}

bool topIDsEqual(const Solutions& sols, int g, const std::vector<int>& prev,
                 int off) {
  for (int k = 0; k < g; ++k)
    if (sols.sol[static_cast<std::size_t>(k)].id != prev[static_cast<std::size_t>(off + k)])
      return false;
  return true;
}

void storeTopIDs(const Solutions& sols, int g, std::vector<int>& prev, int off) {
  for (int k = 0; k < g; ++k)
    prev[static_cast<std::size_t>(off + k)] = sols.sol[static_cast<std::size_t>(k)].id;
}

void lidarEffCounts(const Args& a, const std::vector<Solutions>& per,
                    std::vector<int>& gEff, std::vector<int>& kEff, int& gmax) {
  const int nAlt = static_cast<int>(per.size());
  gEff.assign(static_cast<std::size_t>(nAlt), 1);
  kEff.assign(static_cast<std::size_t>(nAlt), 1);
  gmax = 1;
  for (int h = 0; h < nAlt; ++h) {
    const int g = a.bestCount(per[static_cast<std::size_t>(h)].n);
    gEff[static_cast<std::size_t>(h)] = g;
    int k = 3 * g;
    if (k < 9) k = 9;
    if (k > per[static_cast<std::size_t>(h)].n) k = per[static_cast<std::size_t>(h)].n;
    kEff[static_cast<std::size_t>(h)] = k;
    gmax = std::max(gmax, g);
  }
}

std::vector<double> lidarReference(const std::vector<double>& alt,
                                   const std::vector<std::vector<double>>& ratios,
                                   const std::vector<Solutions>& per,
                                   const std::vector<int>& kEff, int nAlt,
                                   int nl) {
  int maxK = 1;
  for (int k : kEff) maxK = std::max(maxK, k);
  std::vector<double> est(static_cast<std::size_t>(nAlt * nl),
                          std::numeric_limits<double>::quiet_NaN());
  std::vector<double> pool(static_cast<std::size_t>(std::max(maxK, nAlt)));
  for (int h = 0; h < nAlt; ++h) {
    const int k = kEff[static_cast<std::size_t>(h)];
    for (int li = 0; li < nl; ++li) {
      for (int t = 0; t < k; ++t)
        pool[static_cast<std::size_t>(t)] =
            ratios[static_cast<std::size_t>(h)]
                  [static_cast<std::size_t>(per[static_cast<std::size_t>(h)]
                                                .sol[static_cast<std::size_t>(t)]
                                                .id * nl + li)];
      est[static_cast<std::size_t>(h * nl + li)] =
          nanmedian(std::vector<double>(pool.begin(), pool.begin() + k));
    }
  }
  std::vector<double> ref = smoothRefProfile(alt, est, nAlt, nl);
  for (int li = 0; li < nl; ++li) {
    std::vector<double> col(static_cast<std::size_t>(nAlt));
    for (int h = 0; h < nAlt; ++h)
      col[static_cast<std::size_t>(h)] = ref[static_cast<std::size_t>(h * nl + li)];
    const double fill = nanmedian(col);
    if (isFinite(fill))
      for (int h = 0; h < nAlt; ++h)
        if (!isFinite(ref[static_cast<std::size_t>(h * nl + li)]))
          ref[static_cast<std::size_t>(h * nl + li)] = fill;
  }
  return ref;
}

std::vector<double> lidarScore(const Solutions& per,
                               const std::vector<double>& ratios,
                               const std::vector<double>& refRow,
                               const std::vector<double>& penalty, int nl,
                               double w) {
  std::vector<double> score(static_cast<std::size_t>(per.n), 0.0);
  for (int t = 0; t < per.n; ++t) {
    const Solution& s = per.sol[static_cast<std::size_t>(t)];
    double sum = 0.0;
    int cnt = 0;
    for (int li = 0; li < nl; ++li) {
      const double sv = ratios[static_cast<std::size_t>(s.id * nl + li)];
      const double d = std::abs(std::log(npMaxFloor(sv)) -
                                std::log(npMaxFloor(refRow[static_cast<std::size_t>(li)])));
      if (isFinite(d)) {
        sum += d;
        ++cnt;
      }
    }
    const double dev = cnt > 0 ? sum / cnt : 0.0;
    score[static_cast<std::size_t>(t)] = s.err + w * dev;
    if (s.id >= 0 && s.id < static_cast<int>(penalty.size()))
      score[static_cast<std::size_t>(t)] += penalty[static_cast<std::size_t>(s.id)];
  }
  return score;
}

}  // namespace

void applyLidarConstraint(const Args& a, std::vector<Solutions>& per,
                          const std::vector<double>& alt, int nl, double w,
                          int maxIter,
                          const std::vector<std::vector<double>>& ratios,
                          const std::vector<std::vector<double>>& pen) {
  const int nAlt = static_cast<int>(per.size());
  std::vector<int> gEff, kEff;
  int gmax = 1;
  lidarEffCounts(a, per, gEff, kEff, gmax);
  std::vector<int> prev(static_cast<std::size_t>(nAlt * gmax), 0);
  bool havePrev = false;
  const int iter = std::max(maxIter, 1);
  for (int it = 0; it < iter; ++it) {
    const std::vector<double> ref = lidarReference(alt, ratios, per, kEff, nAlt, nl);
    for (int h = 0; h < nAlt; ++h) {
      std::vector<double> penalty;
      if (h < static_cast<int>(pen.size())) penalty = pen[static_cast<std::size_t>(h)];
      const std::vector<double> row(
          ref.begin() + static_cast<std::ptrdiff_t>(h * nl),
          ref.begin() + static_cast<std::ptrdiff_t>((h + 1) * nl));
      const std::vector<double> score =
          lidarScore(per[static_cast<std::size_t>(h)], ratios[static_cast<std::size_t>(h)],
                     row, penalty, nl, w);
      reorderByScore(per[static_cast<std::size_t>(h)], score);
    }
    bool changed = !havePrev;
    int off = 0;
    for (int h = 0; h < nAlt; ++h) {
      if (havePrev &&
          !topIDsEqual(per[static_cast<std::size_t>(h)], gEff[static_cast<std::size_t>(h)],
                       prev, off))
        changed = true;
      off += gmax;
    }
    if (!changed) break;
    off = 0;
    for (int h = 0; h < nAlt; ++h) {
      storeTopIDs(per[static_cast<std::size_t>(h)], gEff[static_cast<std::size_t>(h)],
                  prev, off);
      off += gmax;
    }
    havePrev = true;
  }
}

std::vector<CommonWl> commonWavelengths(const BatchInput& b) {
  std::vector<double> wls;
  std::vector<int> ibs, ias;
  for (int j = 0; j < b.nch; ++j) {
    const double wl = b.ch[static_cast<std::size_t>(j)].wlUm;
    int k = -1;
    for (std::size_t i = 0; i < wls.size(); ++i)
      if (wls[i] == wl) {
        k = static_cast<int>(i);
        break;
      }
    if (k < 0) {
      k = static_cast<int>(wls.size());
      wls.push_back(wl);
      ibs.push_back(-1);
      ias.push_back(-1);
    }
    if (b.ch[static_cast<std::size_t>(j)].kind == ChKind::Beta)
      ibs[static_cast<std::size_t>(k)] = j;
    else
      ias[static_cast<std::size_t>(k)] = j;
  }
  std::vector<CommonWl> out;
  for (std::size_t i = 0; i < wls.size(); ++i)
    if (ibs[i] >= 0 && ias[i] >= 0) out.push_back({wls[i], ibs[i], ias[i]});
  std::stable_sort(out.begin(), out.end(), [](const CommonWl& a, const CommonWl& b) {
    return compareFloats(a.wl, b.wl) < 0;
  });
  return out;
}

double lidarRatioValue(const std::vector<double>& gFit,
                       const std::vector<CommonWl>& common, int k) {
  const double b = gFit[static_cast<std::size_t>(common[static_cast<std::size_t>(k)].ib)];
  const double a = gFit[static_cast<std::size_t>(common[static_cast<std::size_t>(k)].ia)];
  if (b > 0 && a > 0) return a / b;
  return std::numeric_limits<double>::quiet_NaN();
}

}  // namespace csolve
