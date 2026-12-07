// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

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
struct KTable {
  std::vector<double> r;
  double rMin = 0.0, rMax = 0.0;
  int nch = 0;
  std::vector<Spline> sp;

  [[nodiscard]] int size() const { return static_cast<int>(r.size()); }
};

std::vector<double> rGridFor(double rMin, double rMax, double dxMax,
                             double lamMin);
KTable ktableBuild(const Channels& chs, double rMin, double rMax, double dxMax);
double ktableKernel(const KTable& kt, int j, double r);

}  // namespace csolve
