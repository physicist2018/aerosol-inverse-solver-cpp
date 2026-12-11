// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "types.hpp"

namespace csolve {

constexpr int vBinsMax = 64;

// Number of monotone-grid bins for a requested --v-bins (0 = automatic).
int binsFor(int vBins, int nch);

// Cumulative volume V(r) = integral n dln r (trapezoids in ln r).
std::vector<double> cumulativeVolume(const std::vector<double>& rGrid,
                                     const std::vector<double>& n);
double volumeTotal(const std::vector<double>& vCum);
void clampNonNegative(std::vector<double>& v);

// Largest negative step (as a fraction of the total) and violation count.
std::pair<double, int> monotoneCheck(const std::vector<double>& vCum);

}  // namespace csolve
