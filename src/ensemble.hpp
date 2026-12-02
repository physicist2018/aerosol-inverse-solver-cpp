// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

#include "basis.hpp"
#include "inverse.hpp"

namespace csolve {

double distAt(const Solution& s, const Geom& g, double r);

struct EnsembleResult {
  std::vector<double> avg, low, high, count;
  std::vector<std::vector<double>> mat;
  double mRe = 0.0, mIm = 0.0;
  // Sphere fraction (by concentration) over the averaged solutions.
  bool mix = false;
  double sfracMean = std::numeric_limits<double>::quiet_NaN();
  double sfracLow = std::numeric_limits<double>::quiet_NaN();
  double sfracHigh = std::numeric_limits<double>::quiet_NaN();
};

// Averages only over solutions whose window covers r; outside coverage NaN.
EnsembleResult ensembleAverage(const Solutions& sols, int nBest,
                               const std::vector<Geom>& geom,
                               const std::vector<double>& rGrid, bool wantMat);

}  // namespace csolve
