// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include <Eigen/Dense>

namespace csolve {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kMachineEps = 2.2204460492503131e-16;
inline constexpr double kUm2ToM2 = 1e-12;
inline constexpr double kTableRefWlUm = 2.0 * kPi;
inline constexpr double kCm3PerM3 = 1e6;
inline constexpr double kUm3ToM3 = 1e-18;

// Bounds for stack-allocated solve matrices: <= 32 channels and <= 64 bins.
inline constexpr int kMaxChannels = 32;
inline constexpr int kMaxUnknowns = 64;
inline constexpr int kMaxRows = kMaxChannels + kMaxUnknowns;

// Bounded dynamic Eigen types: the storage lives inside the object (stack),
// while rows/cols stay runtime-sized within the compile-time maximum.
using Mat = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic,
                          Eigen::ColMajor, kMaxRows, kMaxUnknowns>;
using Vec = Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor,
                          kMaxRows, 1>;

inline bool isFinite(double v) { return std::isfinite(v); }

// Three-way comparison with C semantics: a pair containing NaN compares equal.
inline int compareFloats(double a, double b) {
  if (a < b) return -1;
  if (a > b) return 1;
  return 0;
}

std::vector<double> linspace(double a, double b, int n);
std::vector<double> geomspace(double a, double b, int n);
double trapz(const std::vector<double>& y, const std::vector<double>& x);
// Binary search in ascending `xs` (requires xs.size() >= 2 and
// xs.front() <= v <= xs.back()): returns the largest lo in [0, n-2] with
// xs[lo] <= v, i.e. v lies in [xs[lo], xs[lo+1]]; exact hits resolve right.
int findInterval(const std::vector<double>& xs, double v);
double interpClamped(double x, const std::vector<double>& xs,
                     const std::vector<double>& ys);

// "%.6g" with lowercase nan/inf, matching the C/Go text output.
std::string formatG6(double v);

}  // namespace csolve
