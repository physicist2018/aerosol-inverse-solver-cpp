// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

namespace csolve {

// Cubic smoothing spline (equivalent to scipy make_smoothing_spline):
//   min_f sum w_i (f(x_i)-y_i)^2 + lam * integral (f'')^2 dx.
// Returns values at xeval; NaN when there are fewer than 5 points.
std::vector<double> smoothingSplineFit(const std::vector<double>& x,
                                       const std::vector<double>& y,
                                       const std::vector<double>* w, double lam,
                                       const std::vector<double>& xeval);

}  // namespace csolve
