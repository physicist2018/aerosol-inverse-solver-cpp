// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

#include "batch.hpp"
#include "common.hpp"

namespace csolve {

BatchInput thinBatchAltitudes(const BatchInput& b, double w, Console& c) {
  if (!isFinite(w) || !(w > 0))
    throw std::runtime_error("altitude thinning window must be a finite number > 0");
  if (b.nAlt == 0) throw std::runtime_error("no altitude rows to thin");
  double hmin = b.alt[0], hmax = b.alt[0];
  for (double h : b.alt) {
    if (!isFinite(h)) throw std::runtime_error("altitude values must be finite");
    hmin = std::min(hmin, h);
    hmax = std::max(hmax, h);
  }
  const double span = hmax - hmin;
  int nWin = 1;
  if (span > 0) {
    const double nf = std::ceil(span / w);
    if (nf > 1e7)
      throw std::runtime_error("too many altitude windows; increase --batch-thin");
    nWin = static_cast<int>(nf);
  }
  struct Acc {
    int rows = 0;
    std::vector<double> sum, depSum;
    std::vector<int> cnt, depCnt;
  };
  std::map<int, Acc> bins;
  for (int i = 0; i < b.nAlt; ++i) {
    const double h = b.alt[static_cast<std::size_t>(i)];
    int k = span > 0 ? static_cast<int>(std::floor((h - hmin) / w)) : 0;
    if (k < 0) k = 0;
    if (k >= nWin) k = nWin - 1;
    auto& a = bins[k];
    if (a.sum.empty()) {
      a.sum.assign(static_cast<std::size_t>(b.nch), 0.0);
      a.cnt.assign(static_cast<std::size_t>(b.nch), 0);
      a.depSum.assign(static_cast<std::size_t>(b.ndep), 0.0);
      a.depCnt.assign(static_cast<std::size_t>(b.ndep), 0);
    }
    ++a.rows;
    for (int j = 0; j < b.nch; ++j) {
      const double v = b.data[static_cast<std::size_t>(i * b.nch + j)];
      if (isFinite(v)) {
        a.sum[static_cast<std::size_t>(j)] += v;
        ++a.cnt[static_cast<std::size_t>(j)];
      }
    }
    for (int j = 0; j < b.ndep; ++j) {
      const double v = b.dep[static_cast<std::size_t>(i * b.ndep + j)];
      if (isFinite(v)) {
        a.depSum[static_cast<std::size_t>(j)] += v;
        ++a.depCnt[static_cast<std::size_t>(j)];
      }
    }
  }

  BatchInput out;
  out.ch = b.ch;
  out.nch = b.nch;
  out.depWl = b.depWl;
  out.ndep = b.ndep;
  out.thinWindow = w;
  int skipped = 0;
  for (const auto& [k, a] : bins) {
    double lo = hmin + k * w;
    double hi = lo + w;
    if (hi > hmax) hi = hmax;
    if (!(hi > lo)) hi = hmax;
    std::vector<double> vals(static_cast<std::size_t>(b.nch), 0.0);
    bool valid = true;
    for (int j = 0; j < b.nch; ++j) {
      if (a.cnt[static_cast<std::size_t>(j)] == 0) {
        valid = false;
        break;
      }
      vals[static_cast<std::size_t>(j)] =
          a.sum[static_cast<std::size_t>(j)] / a.cnt[static_cast<std::size_t>(j)];
      if (!(vals[static_cast<std::size_t>(j)] > 0)) {
        valid = false;
        break;
      }
    }
    if (!valid) {
      ++skipped;
      continue;
    }
    out.alt.push_back((lo + hi) / 2);
    out.data.insert(out.data.end(), vals.begin(), vals.end());
    for (int j = 0; j < b.ndep; ++j) {
      const double v = a.depCnt[static_cast<std::size_t>(j)] > 0
                           ? a.depSum[static_cast<std::size_t>(j)] /
                                 a.depCnt[static_cast<std::size_t>(j)]
                           : std::numeric_limits<double>::quiet_NaN();
      out.dep.push_back(v);
    }
    out.thinCounts.push_back(a.rows);
  }
  if (out.alt.empty())
    throw std::runtime_error("altitude thinning left no valid windows");
  out.nAlt = static_cast<int>(out.alt.size());
  c.printf("altitude thinning: window {:g} m, H = {:g}..{:g} m\n", w, hmin, hmax);
  c.printf("  {} input rows -> {} averaged profiles; skipped {} invalid "
           "windows\n",
           b.nAlt, out.nAlt, skipped);
  return out;
}

}  // namespace csolve
