// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <vector>

namespace csolve {

struct Moments {
  double NCm3 = 0.0;
  double VolMeanUm3 = 0.0;
  double VolConcUm3PerCm3 = 0.0;
  double REffUm = 0.0;
  double RCovMinUm = 0.0;
  double RCovMaxUm = 0.0;
  double CovFrac = 0.0;
};

enum class ModesKind { Auto, Fit, Stat };
inline const char* modesKindName(ModesKind k) {
  switch (k) {
    case ModesKind::Auto:
      return "auto";
    case ModesKind::Fit:
      return "fit";
    default:
      return "stat";
  }
}

struct CsMode {
  double V = 0.0, Rm = 0.0, Sigma = 0.0;
  bool ok = false;
  std::string method;
};

struct Modes {
  CsMode fine, coarse, overall;
};

double qDvol(double r);
double lognormalVolume(double r, double v, double rg, double sigma);
double demoTrueDistribution(double r);
Moments sizeMoments(const std::vector<double>& nAvg,
                    const std::vector<double>& rGrid);
Modes modeAnalysis(const std::vector<double>& rGrid,
                   const std::vector<double>& fAvg, double rSplit,
                   const std::vector<double>& w, ModesKind method);

}  // namespace csolve
