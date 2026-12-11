// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "smoothing.hpp"

#include <cmath>
#include <cstdlib>
#include <limits>

#include "basis.hpp"
#include "linalg.hpp"

namespace csolve {

std::vector<double> smoothingSplineFit(const std::vector<double>& x,
                                       const std::vector<double>& y,
                                       const std::vector<double>* w, double lam,
                                       const std::vector<double>& xeval) {
  std::vector<double> out(xeval.size(), std::numeric_limits<double>::quiet_NaN());
  const int n = static_cast<int>(x.size());
  if (n < 5) return out;

  constexpr int p = 3;
  const int nbf = n + 2;
  const int nk = nbf + p + 1;
  std::vector<double> U(static_cast<std::size_t>(nk), 0.0);
  U[0] = U[1] = U[2] = x[0];
  for (int i = 0; i < n; ++i) U[static_cast<std::size_t>(3 + i)] = x[static_cast<std::size_t>(i)];
  U[static_cast<std::size_t>(nk - 1)] = x[static_cast<std::size_t>(n - 1)];
  U[static_cast<std::size_t>(nk - 2)] = x[static_cast<std::size_t>(n - 1)];
  U[static_cast<std::size_t>(nk - 3)] = x[static_cast<std::size_t>(n - 1)];

  constexpr int kb = 3;
  const int bw = 2 * kb + 1;
  std::vector<double> M(static_cast<std::size_t>(nbf * bw), 0.0);
  std::vector<double> rhs(static_cast<std::size_t>(nbf), 0.0);
  auto mb = [](int i, int j) {
    return static_cast<std::size_t>(i * (2 * 3 + 1) + (j - i + 3));
  };

  for (int i = 0; i < n; ++i) {
    const double wi = w ? (*w)[static_cast<std::size_t>(i)] : 1.0;
    const auto [loc, span] = bsplineDerivWindow(U, p, 0, x[static_cast<std::size_t>(i)]);
    const int base = span - p;
    for (int a = 0; a < p + 1; ++a) {
      const int ia = base + a;
      if (ia < 0 || ia >= nbf) continue;
      rhs[static_cast<std::size_t>(ia)] +=
          wi * y[static_cast<std::size_t>(i)] * loc[static_cast<std::size_t>(a)];
      for (int b = 0; b < p + 1; ++b) {
        const int ib = base + b;
        if (ib < 0 || ib >= nbf) continue;
        if (std::abs(ia - ib) <= kb)
          M[mb(ia, ib)] += wi * loc[static_cast<std::size_t>(a)] *
                           loc[static_cast<std::size_t>(b)];
      }
    }
  }

  static constexpr double gl3[3] = {-0.7745966692414834, 0.0, 0.7745966692414834};
  static constexpr double gw3[3] = {0.5555555555555556, 0.8888888888888888,
                                    0.5555555555555556};
  for (int i = 0; i < n - 1; ++i) {
    const double a = x[static_cast<std::size_t>(i)];
    const double b = x[static_cast<std::size_t>(i + 1)];
    const double mid = 0.5 * (a + b);
    const double half = 0.5 * (b - a);
    for (int q = 0; q < 3; ++q) {
      const double node = half * gl3[q] + mid;
      const auto [d2, span] = bsplineDerivWindow(U, p, 2, node);
      const int base = span - p;
      const double wq = half * gw3[q] * lam;
      for (int a1 = 0; a1 < p + 1; ++a1) {
        const int i1 = base + a1;
        if (i1 < 0 || i1 >= nbf) continue;
        for (int b1 = 0; b1 < p + 1; ++b1) {
          const int j1 = base + b1;
          if (j1 < 0 || j1 >= nbf) continue;
          if (std::abs(i1 - j1) <= kb)
            M[mb(i1, j1)] += wq * d2[static_cast<std::size_t>(a1)] *
                             d2[static_cast<std::size_t>(b1)];
        }
      }
    }
  }

  const std::optional<std::vector<double>> c = bandCholSolve(M, nbf, kb, rhs);
  if (!c) return out;  // degenerate fit (e.g. coincident x): keep the NaN fill

  for (std::size_t k = 0; k < xeval.size(); ++k) {
    const auto [loc, span] = bsplineDerivWindow(U, p, 0, xeval[k]);
    const int base = span - p;
    double val = 0.0;
    for (int a = 0; a < p + 1; ++a) {
      const int ia = base + a;
      if (ia >= 0 && ia < nbf)
        val += (*c)[static_cast<std::size_t>(ia)] * loc[static_cast<std::size_t>(a)];
    }
    out[k] = val;
  }
  return out;
}

}  // namespace csolve
