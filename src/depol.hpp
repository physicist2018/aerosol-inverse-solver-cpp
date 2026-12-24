// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "console.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "kernels.hpp"
#include "tables.hpp"
#include "types.hpp"

namespace csolve {

inline constexpr double kDepolWl355 = 0.355;
inline constexpr double kDepolWl532 = 0.532;

std::vector<double> depolWavelengths(const std::vector<double>& wl);

// S11/S22 kernels for every m in the table grid and every wavelength.
struct DepolSet {
  std::vector<double> wl;
  std::vector<std::vector<std::optional<KTable>>> kt;  // [m][iw]
  int nOK = 0;
};

bool depolSetAvailable(const DepolSet* ds);

DepolSet depolSetBuild(TableRepository& src, const std::vector<double>& mre,
                       const std::vector<double>& mim,
                       const std::vector<double>& wl, double refWl,
                       double rMin, double rMax, double dxMax, bool extrapolate,
                       Console& c);
// Same as `depolSetBuild`, but for (mRe, mIm) points outside the discrete
// table grid it falls back to bilinear interpolation over the surrounding
// cell. The caller owns the returned synthetic tables (via shared_ptr).
DepolSet depolSetBuildSynthetic(TableRepository& src, const std::vector<double>& mre,
                                const std::vector<double>& mim,
                                const std::vector<double>& wl, double refWl,
                                double rMin, double rMax, double dxMax,
                                bool extrapolate, Console& c);

std::optional<KTable> depolKtableBuild(const Table& tab, double wl, double refWl,
                                       const std::vector<double>& r,
                                       Console& c);
double tableSColumn(const Table& t, const Spline& sp, double x, double wl,
                    Console& c);
int depolWlIndex(const std::vector<double>& wl, double target);
void depolColumnMatch(const DepolSet& ds, const std::vector<double>& wl,
                      const std::string& label, Console& c,
                      std::vector<int>& iw, std::vector<int>& col);

// Precomputed projections of S11/S22 kernels onto the window basis.
struct DepolProj {
  std::vector<double> wl;
  std::vector<int> iw;
  int nM = 0, nW = 0, nu = 0;
  std::vector<std::vector<double>> a11, a22;  // [k][(im*nW+w)*nu+i]

  bool d11d22(int im, int iwGeom, int k, const std::vector<double>& c,
              double& d11, double& d22) const;
  double depolModel(int im, int iwGeom, int k,
                    const std::vector<double>& c) const;
};

std::optional<DepolProj> depolProjBuild(const DepolSet& ds, const Design& d,
                                        const std::vector<int>& iwDep);

struct DepolCons {
  const DepolProj* proj = nullptr;
  double w = 0.0;
  std::vector<double> targets;

  // Flattened nExtra x nu constraint rows (zero right-hand side).
  std::vector<double> rows(int im, int iwGeom,
                           const std::vector<double>& c) const;

  // Upper bound on the number of rows() returned for any solution: one row
  // per valid target wavelength. Lets callers size bounded matrices safely.
  int maxExtraRows() const {
    if (proj == nullptr || !(w > 0)) return 0;
    return static_cast<int>(std::min(targets.size(), proj->wl.size()));
  }
};

double depolDeviation(const DepolProj& p, int im, int iwGeom,
                      const std::vector<double>& c,
                      const std::vector<double>& targets);
std::vector<double> depolPenaltyVector(const Solutions& sols,
                                       const DepolProj& p,
                                       const std::vector<double>& targets,
                                       double w);
void rankByDepol(Solutions& sols, const DepolProj& p,
                 const std::vector<double>& targets, double w);
void reorderByScore(Solutions& sols, const std::vector<double>& score);

void depolSetReport(const DepolSet& ds, const std::string& label, int nm,
                    Console& c);

void depolFromProfile(const DepolSet* ds, const std::vector<int>& mIdx,
                      const std::vector<double>& rq,
                      const std::vector<double>& wq,
                      const std::vector<double>& nq,
                      std::vector<double>& d11, std::vector<double>& d22,
                      std::vector<double>& delta);

}  // namespace csolve
