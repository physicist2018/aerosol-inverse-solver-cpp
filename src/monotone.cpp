// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "monotone.hpp"

#include <cmath>
#include <limits>

#include "common.hpp"

namespace csolve {

int binsFor(int vBins, int nch) {
  if (vBins > 0) return vBins;
  int n = 2 * nch;
  if (n < 8) n = 8;
  if (n > vBinsMax) n = vBinsMax;
  return n;
}

std::vector<double> cumulativeVolume(const std::vector<double>& rGrid,
                                     const std::vector<double>& n) {
  std::vector<double> out(rGrid.size(), std::numeric_limits<double>::quiet_NaN());
  double v = 0.0;
  bool started = false, broken = false;
  for (std::size_t i = 0; i < rGrid.size(); ++i) {
    if (!isFinite(n[i])) {
      if (started) broken = true;
      continue;
    }
    if (!started) {
      out[i] = 0.0;
      started = true;
    } else if (broken) {
      out[i] = std::numeric_limits<double>::quiet_NaN();
    } else {
      const double dl = std::log(rGrid[i]) - std::log(rGrid[i - 1]);
      v += 0.5 * dl * (n[i - 1] + n[i]);
      out[i] = v;
    }
  }
  return out;
}

double volumeTotal(const std::vector<double>& vCum) {
  for (std::size_t i = vCum.size(); i-- > 0;)
    if (isFinite(vCum[i])) return vCum[i];
  return std::numeric_limits<double>::quiet_NaN();
}

void clampNonNegative(std::vector<double>& v) {
  for (double& x : v)
    if (isFinite(x) && x < 0) x = 0.0;
}

std::pair<double, int> monotoneCheck(const std::vector<double>& vCum) {
  double minStep = 0.0;
  int violations = 0;
  double scale = std::abs(volumeTotal(vCum));
  if (!(scale > 0)) scale = 1.0;
  for (std::size_t i = 1; i < vCum.size(); ++i) {
    if (!isFinite(vCum[i]) || !isFinite(vCum[i - 1])) continue;
    const double d = vCum[i] - vCum[i - 1];
    if (d < 0) {
      ++violations;
      if (d < minStep) minStep = d;
    }
  }
  return {minStep / scale, violations};
}

}  // namespace csolve
