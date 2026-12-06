// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "spline.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "common.hpp"

namespace csolve {

Spline::Spline(std::vector<double> x, std::vector<double> y)
    : n_(static_cast<int>(x.size())), x_(std::move(x)), y_(std::move(y)) {
  if (n_ <= 1) return;
  b_.assign(static_cast<std::size_t>(n_ - 1), 0.0);
  c_.assign(static_cast<std::size_t>(n_ - 1), 0.0);
  d_.assign(static_cast<std::size_t>(n_ - 1), 0.0);

  if (n_ == 2) {
    const double h = x_[1] - x_[0];
    b_[0] = (y_[1] - y_[0]) / h;
    return;
  }

  std::vector<double> M(static_cast<std::size_t>(n_), 0.0);
  if (n_ == 3) {
    const double h0 = x_[1] - x_[0], h1 = x_[2] - x_[1];
    const double d0 = (y_[1] - y_[0]) / h0, d1 = (y_[2] - y_[1]) / h1;
    const double m = 2.0 * (d1 - d0) / (h0 + h1);
    M[0] = M[1] = M[2] = m;
  } else {
    const int m = n_ - 2;
    std::vector<double> a(static_cast<std::size_t>(m), 0.0);
    std::vector<double> bb(static_cast<std::size_t>(m), 0.0);
    std::vector<double> cc(static_cast<std::size_t>(m), 0.0);
    std::vector<double> r(static_cast<std::size_t>(m), 0.0);
    std::vector<double> h(static_cast<std::size_t>(n_ - 1), 0.0);
    std::vector<double> delta(static_cast<std::size_t>(n_ - 1), 0.0);
    for (int i = 0; i < n_ - 1; ++i) {
      h[static_cast<std::size_t>(i)] = x_[i + 1] - x_[i];
      delta[static_cast<std::size_t>(i)] =
          (y_[i + 1] - y_[i]) / h[static_cast<std::size_t>(i)];
    }
    // Node 1.
    bb[0] = (h[0] + h[1]) * (h[0] + 2.0 * h[1]);
    cc[0] = h[1] * h[1] - h[0] * h[0];
    r[0] = 6.0 * h[1] * (delta[1] - delta[0]);
    // Interior rows.
    for (int k = 1; k <= m - 2; ++k) {
      const int i = k + 1;
      a[static_cast<std::size_t>(k)] = h[static_cast<std::size_t>(i - 1)];
      bb[static_cast<std::size_t>(k)] =
          2.0 * (h[static_cast<std::size_t>(i - 1)] + h[static_cast<std::size_t>(i)]);
      cc[static_cast<std::size_t>(k)] = h[static_cast<std::size_t>(i)];
      r[static_cast<std::size_t>(k)] =
          6.0 * (delta[static_cast<std::size_t>(i)] - delta[static_cast<std::size_t>(i - 1)]);
    }
    // Node n-2.
    if (m - 1 > 0) {
      const int k = m - 1;
      const double hn3 = h[static_cast<std::size_t>(n_ - 3)];
      const double hn2 = h[static_cast<std::size_t>(n_ - 2)];
      a[static_cast<std::size_t>(k)] = hn3 * hn3 - hn2 * hn2;
      bb[static_cast<std::size_t>(k)] = (hn3 + hn2) * (2.0 * hn3 + hn2);
      r[static_cast<std::size_t>(k)] =
          6.0 * hn3 *
          (delta[static_cast<std::size_t>(n_ - 2)] - delta[static_cast<std::size_t>(n_ - 3)]);
    }
    // Thomas algorithm.
    for (int k = 1; k < m; ++k) {
      const double w = a[static_cast<std::size_t>(k)] / bb[static_cast<std::size_t>(k - 1)];
      bb[static_cast<std::size_t>(k)] -= w * cc[static_cast<std::size_t>(k - 1)];
      r[static_cast<std::size_t>(k)] -= w * r[static_cast<std::size_t>(k - 1)];
    }
    std::vector<double> sol(static_cast<std::size_t>(m), 0.0);
    sol[static_cast<std::size_t>(m - 1)] = r[static_cast<std::size_t>(m - 1)] /
                                           bb[static_cast<std::size_t>(m - 1)];
    for (int k = m - 2; k >= 0; --k)
      sol[static_cast<std::size_t>(k)] =
          (r[static_cast<std::size_t>(k)] -
           cc[static_cast<std::size_t>(k)] * sol[static_cast<std::size_t>(k + 1)]) /
          bb[static_cast<std::size_t>(k)];
    for (int k = 0; k < m; ++k) M[static_cast<std::size_t>(k + 1)] = sol[static_cast<std::size_t>(k)];
    M[0] = ((h[0] + h[1]) * M[1] - h[0] * M[2]) / h[1];
    M[static_cast<std::size_t>(n_ - 1)] =
        (-h[static_cast<std::size_t>(n_ - 2)] * M[static_cast<std::size_t>(n_ - 3)] +
         (h[static_cast<std::size_t>(n_ - 2)] + h[static_cast<std::size_t>(n_ - 3)]) *
             M[static_cast<std::size_t>(n_ - 2)]) /
        h[static_cast<std::size_t>(n_ - 3)];
  }
  fillCoeffs(M);
}

void Spline::fillCoeffs(const std::vector<double>& m) {
  for (int i = 0; i < n_ - 1; ++i) {
    const double h = x_[static_cast<std::size_t>(i + 1)] - x_[static_cast<std::size_t>(i)];
    const double delta =
        (y_[static_cast<std::size_t>(i + 1)] - y_[static_cast<std::size_t>(i)]) / h;
    c_[static_cast<std::size_t>(i)] = 0.5 * m[static_cast<std::size_t>(i)];
    b_[static_cast<std::size_t>(i)] =
        delta - (2.0 * m[static_cast<std::size_t>(i)] +
                 m[static_cast<std::size_t>(i + 1)]) * h / 6.0;
    d_[static_cast<std::size_t>(i)] =
        (m[static_cast<std::size_t>(i + 1)] - m[static_cast<std::size_t>(i)]) / (6.0 * h);
  }
}

double Spline::eval(double t) const {
  if (n_ <= 0) return std::numeric_limits<double>::quiet_NaN();
  if (n_ == 1) return y_[0];
  int lo;
  if (t <= x_[0]) {
    lo = 0;
  } else if (t >= x_[static_cast<std::size_t>(n_ - 1)]) {
    lo = n_ - 2;
  } else {
    lo = findInterval(x_, t);
  }
  const double dx = t - x_[static_cast<std::size_t>(lo)];
  return y_[static_cast<std::size_t>(lo)] +
         dx * (b_[static_cast<std::size_t>(lo)] +
               dx * (c_[static_cast<std::size_t>(lo)] +
                     dx * d_[static_cast<std::size_t>(lo)]));
}

double Spline::evalHint(double t, int& hint) const {
  if (n_ <= 0) return std::numeric_limits<double>::quiet_NaN();
  if (n_ == 1) return y_[0];
  int lo = hint;
  lo = std::clamp(lo, 0, n_ - 2);
  if (t <= x_[0]) {
    lo = 0;
  } else if (t >= x_[static_cast<std::size_t>(n_ - 1)]) {
    lo = n_ - 2;
  } else {
    while (lo > 0 && t < x_[static_cast<std::size_t>(lo)]) --lo;
    while (lo < n_ - 2 && t >= x_[static_cast<std::size_t>(lo + 1)]) ++lo;
  }
  hint = lo;
  const double dx = t - x_[static_cast<std::size_t>(lo)];
  return y_[static_cast<std::size_t>(lo)] +
         dx * (b_[static_cast<std::size_t>(lo)] +
               dx * (c_[static_cast<std::size_t>(lo)] +
                     dx * d_[static_cast<std::size_t>(lo)]));
}

Spline logLogSpline(const std::vector<double>& xs,
                    const std::vector<double>& ys) {
  std::vector<double> lx(xs.size()), ly(ys.size());
  for (std::size_t i = 0; i < xs.size(); ++i) {
    lx[i] = std::log(xs[i]);
    ly[i] = std::log(ys[i]);
  }
  return Spline(std::move(lx), std::move(ly));
}

}  // namespace csolve
