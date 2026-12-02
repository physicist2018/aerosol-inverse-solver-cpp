// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <vector>

#include "spline.hpp"
#include "tables.hpp"

namespace csolve {

// --kernel-order: the distribution y_k = dX_k/dln r the inverse problem is
// solved for (1=dN/dlnr, 2=dS/dlnr, 3=dV/dlnr, 4=d(r^4 N)/dlnr).
enum KernelOrder { kKernelNumber = 1, kKernelSurface = 2, kKernelVolume = 3,
                   kKernelFourth = 4 };
inline constexpr int kDefaultKernelOrder = kKernelVolume;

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
