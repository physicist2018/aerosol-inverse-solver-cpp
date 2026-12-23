// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "batch.hpp"

#include <algorithm>
#include <limits>
#include <vector>

#include "common.hpp"
#include "depol.hpp"
#include "mixture.hpp"

namespace csolve {

Metrics newMetrics(const BatchInput& b, const DepolSet& ds, int nl,
                   const MixtureData* mix) {
  Metrics m;
  m.nAlt = b.nAlt;
  m.nl = nl;
  m.err.assign(static_cast<std::size_t>(b.nAlt), std::numeric_limits<double>::quiet_NaN());
  m.V = m.Vc = m.Vf = m.rmf = m.rmc = m.rmo = m.reff = m.Nc = m.sgf = m.sgc =
      m.sgo = m.mRe = m.mIm = m.err;
  m.S.assign(static_cast<std::size_t>(b.nAlt * std::max(nl, 1)),
             std::numeric_limits<double>::quiet_NaN());
  if (depolSetAvailable(&ds)) {
    m.dpolWl = ds.wl;
    m.dpol.assign(ds.wl.size(), m.err);
  }
  if (b.ndep > 0) {
    m.dpolMeasWl = b.depWl;
    m.dpolMeas.assign(static_cast<std::size_t>(b.ndep), m.err);
    for (int k = 0; k < b.ndep; ++k)
      for (int h = 0; h < b.nAlt; ++h)
        m.dpolMeas[static_cast<std::size_t>(k)][static_cast<std::size_t>(h)] =
            b.dep[static_cast<std::size_t>(h * b.ndep + k)];
  }
  if (mix != nullptr) {
    m.sfNumMean = m.sfNumLow = m.sfNumHigh = m.sfVolMean = m.sfVolLow =
        m.sfVolHigh = m.err;
  }
  return m;
}

bool anyFinite(const std::vector<std::vector<double>>& vals) {
  for (const auto& s : vals)
    for (double v : s)
      if (isFinite(v)) return true;
  return false;
}

}  // namespace csolve
