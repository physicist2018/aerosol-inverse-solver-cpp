// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "spline.hpp"
#include "tables.hpp"
#include "types.hpp"

namespace csolve {

int normalizeKernelOrder(int k);
double kernelScale(int order, double r);
double kernelWeight(int order, double r);
double kernelToVolumeRatio(int order, double r);
void applyKernelToVolume(int order, const std::vector<double>& rGrid,
                         std::vector<double>& vals);
std::string kernelOrderLabel(int order);
std::string kernelVolumeConversion(int order, bool monotone);

// Kernel K(r) table with its ln K vs ln r interpolation.
struct KTable;

// Eval-time view blending K = sfrac*Ka + (1-sfrac)*Kb of two kernel tables
// on the same r grid (`ktableBlend`). Avoids materializing nSf mixtures:
// the view borrows a/b and must not outlive them.
struct KTableBlend {
  const KTable* a = nullptr;
  const KTable* b = nullptr;
  double sfrac = 1.0;
};

struct KTable {
  std::vector<double> r;  // empty for blend views (grid lives in blend.a->r)
  double rMin = 0.0, rMax = 0.0;
  int nch = 0;
  std::vector<Spline> sp;
  KTableBlend blend{};

  [[nodiscard]] bool isBlend() const {
    return blend.a != nullptr && blend.b != nullptr;
  }
  [[nodiscard]] int size() const {
    return isBlend() ? blend.a->size() : static_cast<int>(r.size());
  }
  // K(exp(logr)) for channel j; `hint` (start at -1) speeds up monotone scans.
  [[nodiscard]] double evalK(int j, double logr, int& hint) const {
    if (isBlend()) {
      const double k1 = std::exp(
          blend.a->sp[static_cast<std::size_t>(j)].evalHint(logr, hint));
      const double k2 = std::exp(
          blend.b->sp[static_cast<std::size_t>(j)].evalHint(logr, hint));
      const double km = blend.sfrac * k1 + (1.0 - blend.sfrac) * k2;
      return km > 0 ? km : 1e-300;
    }
    return std::exp(sp[static_cast<std::size_t>(j)].evalHint(logr, hint));
  }
};

std::vector<double> rGridFor(double rMin, double rMax, double dxMax,
                             double lamMin);
KTable ktableBuild(const Channels& chs, double rMin, double rMax, double dxMax);
double ktableKernel(const KTable& kt, int j, double r);

// Blend view of `a`/`b` (same r grid, nch = min of both); borrows a/b.
KTable ktableBlend(const KTable& a, const KTable& b, double sfrac);

}  // namespace csolve
