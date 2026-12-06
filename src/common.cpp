// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "common.hpp"

#include <cstdio>

namespace csolve {

std::vector<double> linspace(double a, double b, int n) {
  std::vector<double> out;
  if (n <= 0) return out;
  out.resize(static_cast<std::size_t>(n));
  if (n == 1) {
    out[0] = a;
    return out;
  }
  const double step = (b - a) / static_cast<double>(n - 1);
  for (int i = 0; i < n; ++i) out[static_cast<std::size_t>(i)] = a + step * i;
  out[static_cast<std::size_t>(n - 1)] = b;
  return out;
}

std::vector<double> geomspace(double a, double b, int n) {
  std::vector<double> out;
  if (n <= 0) return out;
  out.resize(static_cast<std::size_t>(n));
  if (n == 1) {
    out[0] = a;
    return out;
  }
  const double la = std::log(a), lb = std::log(b);
  const double step = (lb - la) / static_cast<double>(n - 1);
  for (int i = 0; i < n; ++i)
    out[static_cast<std::size_t>(i)] = std::exp(la + step * i);
  out[static_cast<std::size_t>(n - 1)] = std::exp(lb);
  return out;
}

double trapz(const std::vector<double>& y, const std::vector<double>& x) {
  const std::size_t n = y.size();
  double sum = 0.0;
  for (std::size_t i = 0; i + 1 < n; ++i)
    sum += 0.5 * (x[i + 1] - x[i]) * (y[i] + y[i + 1]);
  return sum;
}

int findInterval(const std::vector<double>& xs, double v) {
  int lo = 0, hi = static_cast<int>(xs.size()) - 1;
  while (hi - lo > 1) {
    const int mid = (lo + hi) / 2;
    if (v < xs[static_cast<std::size_t>(mid)])
      hi = mid;
    else
      lo = mid;
  }
  return lo;
}

double interpClamped(double x, const std::vector<double>& xs,
                     const std::vector<double>& ys) {
  const int n = static_cast<int>(xs.size());
  if (n <= 0) return std::numeric_limits<double>::quiet_NaN();
  if (x <= xs[0]) return ys[0];
  if (x >= xs[static_cast<std::size_t>(n - 1)]) return ys[static_cast<std::size_t>(n - 1)];
  const int lo = findInterval(xs, x);
  const int hi = lo + 1;
  const double dx = xs[static_cast<std::size_t>(hi)] - xs[static_cast<std::size_t>(lo)];
  double w = 0.0;
  if (dx > 0) w = (x - xs[static_cast<std::size_t>(lo)]) / dx;
  return ys[static_cast<std::size_t>(lo)] +
         w * (ys[static_cast<std::size_t>(hi)] - ys[static_cast<std::size_t>(lo)]);
}

std::string formatG6(double v) {
  if (std::isnan(v)) return "nan";
  if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.6g", v);
  return buf;
}

}  // namespace csolve
