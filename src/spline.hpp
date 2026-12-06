// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

namespace csolve {

// Cubic spline with not-a-knot end conditions, a port of
// scipy.interpolate.CubicSpline(bc_type="not-a-knot").
class Spline {
 public:
  Spline() = default;
  Spline(std::vector<double> x, std::vector<double> y);

  [[nodiscard]] double eval(double t) const;
  // Same as eval, but reuses/updates an interval hint for monotone queries.
  [[nodiscard]] double evalHint(double t, int& hint) const;
  [[nodiscard]] bool empty() const { return n_ <= 0; }
  [[nodiscard]] int size() const { return n_; }

 private:
  void fillCoeffs(const std::vector<double>& m);

  int n_ = 0;
  std::vector<double> x_, y_, b_, c_, d_;
};

// Cubic spline through (log(xs[i]), log(ys[i])); evaluate it at log(x).
Spline logLogSpline(const std::vector<double>& xs,
                    const std::vector<double>& ys);

}  // namespace csolve
