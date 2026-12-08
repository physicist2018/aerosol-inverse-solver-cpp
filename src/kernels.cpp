// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "kernels.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "common.hpp"
#include "stats.hpp"

namespace csolve {

int normalizeKernelOrder(int k) {
  if (k < kKernelNumber || k > kKernelFourth) return kDefaultKernelOrder;
  return k;
}

double kernelScale(int order, double r) {
  switch (normalizeKernelOrder(order)) {
    case kKernelNumber:
      return 1.0;
    case kKernelSurface:
      return 4.0 * kPi * r * r;
    case kKernelFourth:
      return r * r * r * r;
    default:
      return (4.0 * kPi / 3.0) * r * r * r;
  }
}

double kernelWeight(int order, double r) {
  if (normalizeKernelOrder(order) == kKernelVolume) return qDvol(r);
  return 1.0 / (r * kernelScale(order, r));
}

double kernelToVolumeRatio(int order, double r) {
  switch (normalizeKernelOrder(order)) {
    case kKernelNumber:
      return (4.0 * kPi / 3.0) * r * r * r;
    case kKernelSurface:
      return r / 3.0;
    case kKernelFourth:
      return (4.0 * kPi / 3.0) / r;
    default:
      return 1.0;
  }
}

void applyKernelToVolume(int order, const std::vector<double>& rGrid,
                         std::vector<double>& vals) {
  if (normalizeKernelOrder(order) == kKernelVolume) return;
  for (std::size_t i = 0; i < vals.size(); ++i)
    vals[i] *= kernelToVolumeRatio(order, rGrid[i]);
}

std::string kernelOrderLabel(int order) {
  switch (normalizeKernelOrder(order)) {
    case kKernelNumber:
      return "dN/dln r";
    case kKernelSurface:
      return "dS/dln r";
    case kKernelFourth:
      return "d(r^4 N)/dln r";
    default:
      return "dV/dln r";
  }
}

std::string kernelVolumeConversion(int order, bool monotone) {
  order = normalizeKernelOrder(order);
  if (monotone) {
    switch (order) {
      case kKernelNumber:
        return "v_bins are increments of dN/dln r; dV_k = v_bins[k] * "
               "(4*pi/3) * mean_bin(r^3)";
      case kKernelSurface:
        return "v_bins are increments of dS/dln r; dV_k = v_bins[k] * "
               "mean_bin(r) / 3";
      case kKernelFourth:
        return "v_bins are increments of d(r^4 N)/dln r; dV_k = v_bins[k] * "
               "(4*pi/3) * mean_bin(1/r)";
      default:
        return "v_bins are increments of dV/dln r (no conversion needed)";
    }
  }
  switch (order) {
    case kKernelNumber:
      return "C are basis coefficients of dN/dln r; dV/dln r = "
             "(4*pi/3)*r^3 * (dN/dln r)";
    case kKernelSurface:
      return "C are basis coefficients of dS/dln r; dV/dln r = "
             "(r/3) * (dS/dln r)";
    case kKernelFourth:
      return "C are basis coefficients of d(r^4 N)/dln r; dV/dln r = "
             "((4*pi/3)/r) * (d(r^4 N)/dln r)";
    default:
      return "C are basis coefficients of dV/dln r (no conversion needed)";
  }
}

std::vector<double> rGridFor(double rMin, double rMax, double dxMax,
                             double lamMin) {
  const double dr = dxMax * lamMin / (2.0 * kPi);
  if (!(dr > 0))
    throw std::runtime_error("invalid grid step r (dx-max)");
  int n = static_cast<int>(std::ceil((rMax - rMin) / dr));
  if (n < 0) n = 0;
  std::vector<double> r(static_cast<std::size_t>(n + 1), 0.0);
  for (int i = 0; i < n; ++i) r[static_cast<std::size_t>(i)] = rMin + i * dr;
  int nr = n;
  if (nr == 0 || r[static_cast<std::size_t>(nr - 1)] < rMax - 0.5 * dr) {
    r[static_cast<std::size_t>(nr)] = rMax;
    ++nr;
  }
  r.resize(static_cast<std::size_t>(nr));
  return r;
}

KTable ktableBuild(const Channels& chs, double rMin, double rMax, double dxMax) {
  const int nch = static_cast<int>(chs.ch.size());
  if (nch <= 0) throw std::runtime_error("no channels");
  double lamMin = chs.ch[0].wlUm;
  for (int j = 1; j < nch; ++j) lamMin = std::min(lamMin, chs.ch[j].wlUm);

  KTable kt;
  kt.r = rGridFor(rMin, rMax, dxMax, lamMin);
  kt.rMin = rMin;
  kt.rMax = rMax;
  kt.nch = nch;
  kt.sp.resize(static_cast<std::size_t>(nch));

  const int nr = static_cast<int>(kt.r.size());
  std::vector<double> lr(static_cast<std::size_t>(nr)), val(static_cast<std::size_t>(nr));
  for (int i = 0; i < nr; ++i) lr[static_cast<std::size_t>(i)] = std::log(kt.r[static_cast<std::size_t>(i)]);
  for (int j = 0; j < nch; ++j) {
    const Channel& ch = chs.ch[static_cast<std::size_t>(j)];
    if (ch.tab == nullptr)
      throw std::runtime_error("channel has no cross-section table");
    const double scale =
        kUm2ToM2 * std::pow(ch.wlUm / ch.refWlUm, 2.0);
    for (int i = 0; i < nr; ++i) {
      const double x = 2.0 * kPi * kt.r[static_cast<std::size_t>(i)] / ch.wlUm;
      if (!ch.tab->extrapolate &&
          (x < ch.tab->xMin || x > ch.tab->xMax))
        throw std::runtime_error(
            "size parameter x outside table range [" +
            formatG6(ch.tab->xMin) + ", " + formatG6(ch.tab->xMax) +
            "] - extend the table or enable --table-extrapolate");
      const double C = tableCrossSection(*ch.tab, ch.kind == ChKind::Beta, x);
      double K = scale * C;
      if (ch.kind == ChKind::Beta) K *= ch.cbackScale;
      if (!(K > 0))
        throw std::runtime_error(
            "kernel K(r) must be strictly positive on the grid (channel " +
            std::to_string(j) + ", r = " + formatG6(kt.r[static_cast<std::size_t>(i)]) + ")");
      val[static_cast<std::size_t>(i)] = std::log(K);
    }
    kt.sp[static_cast<std::size_t>(j)] = Spline(lr, val);
  }
  return kt;
}

double ktableKernel(const KTable& kt, int j, double r) {
  const double rc = std::clamp(r, kt.rMin, kt.rMax);
  int hint = -1;
  return kt.evalK(j, std::log(rc), hint);
}

KTable ktableBlend(const KTable& a, const KTable& b, double sfrac) {
  // Blend views share the r grid of `a` (both inputs must be built on it);
  // KTable::r stays empty and size() reads through to `a`.
  KTable kt;
  kt.rMin = std::max(a.rMin, b.rMin);
  kt.rMax = std::min(a.rMax, b.rMax);
  if (!(kt.rMax > kt.rMin)) {
    kt.rMin = a.rMin;
    kt.rMax = a.rMax;
  }
  kt.nch = std::min(a.nch, b.nch);
  kt.blend = KTableBlend{&a, &b, sfrac};
  return kt;
}

}  // namespace csolve
