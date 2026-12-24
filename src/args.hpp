// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <limits>
#include <string>
#include <vector>

#include "depol.hpp"
#include "inverse.hpp"
#include "monotone.hpp"
#include "stats.hpp"

namespace csolve {

// Cback convention of table Beta columns: DSigma treats Cback as
// dSigma/dOmega, Pi4 as 4*pi*dSigma/dOmega, Auto picks the family default
// (see resolveCbackScale).
enum class CbackConv { Auto, DSigma, Pi4 };

struct Args {
  std::string data;
  std::string tables;
  std::string type = "agglomerate";
  bool tableExtrapolate = false;
  double tableRefWl = kTableRefWlUm;
  CbackConv tableCback = CbackConv::Auto;

  Method method = Method::Spline;
  int degree = 1;
  int nBasis = 7;
  int vBins = 0;
  int regOrder = 2;
  SolveBackend solver = SolveBackend::Cholesky;

  double r0Min = 0.05, r0Max = 0.3;
  int nr0 = 7;
  double r1Min = 0.45, r1Max = 3.0;
  int nr1 = 7;
  double minRatio = 4.0;
  double best = 50;

  double gammaMin = -7.0, gammaMax = 5.0;
  int ngamma = 41;
  GammaSelect gammaSelect = GammaSelect::Fixed;
  double gammaRel = 0.1;

  bool nonneg = true;
  bool noZeroBoundary = false;
  bool noSmooth = false;
  double smoothLam = 1e-4;
  double rSplit = 0.5;
  ModesKind modes = ModesKind::Stat;
  bool absolute = false;

  double dxMax = 0.1;
  int nrOut = 25;
  int quadOrder = 24;
  double logSpan = 0.1;
  int kernelOrder = kDefaultKernelOrder;
  int jobs = 0;

  bool hasMReal = false, hasMImag = false;
  double mReal = 0.0, mImag = 0.0;

  // Refined Im grid for the inverse scan. nMIm == 0 means "use only the
  // discrete table Im nodes" (default; byte-exact baseline). nMIm > 0 builds
  // a log-spaced Im grid of size nMIm between imMinAll and imMaxAll and uses
  // bilinear interpolation over the (mRe, mIm) tables for non-node points.
  // mImStep is an alternative explicit log-step; mutually exclusive with nMIm.
  int nMIm = 0;
  double mImStep = std::numeric_limits<double>::quiet_NaN();

  double noise = 0.0;
  int seed = 1;

  std::string outDir;
  std::string out;
  std::string json;
  std::string report;

  // Plotting (native SVG backend).
  std::string plotFormat = "svg";
  double plotFontSize = 12.0;
  int plotBestLimit = 0;
  bool noPlot = false;

  // Spectra alpha(lambda), beta(lambda), S(lambda), delta_l(lambda).
  bool spectra = true;
  int spectrumPoints = 40;
  double spectrumWlMin = 0.0;
  double spectrumWlMax = 0.0;

  // Measured depolarization constraint.
  bool depolRatioCons = true;
  bool depolRatioExplicit = false;
  double depolRatioW = 0.001;
  DepolMode depolRatioMode = DepolMode::Func;

  // Batch processing.
  std::string batch;
  std::string batchOutDir;
  double batchThin = 300.0;
  bool lidarRatioCons = false;
  double lidarRatioW = 1.0;
  int lidarRatioIter = 5;

  // Mixture sphere fraction.
  double sphereFrac = std::numeric_limits<double>::quiet_NaN();
  bool sphereFracSet = false;
  double sfracMin = 0.0, sfracMax = 1.0;
  int nSfrac = 11;

  bool help = false;
  bool version = false;
  std::vector<std::string> argv;

  [[nodiscard]] int bestCount(int nTot) const;
};

// Validates option values shared by the CLI and the GUI. `tablesExplicit`
// means an external --tables directory was chosen (the built-in type check is
// then skipped); `mixtureOptionsExplicit` means the user asked for sphere
// fraction options. Returns human-readable warnings (already prefixed).
std::vector<std::string> validateArgs(Args& a, bool tablesExplicit,
                                      bool mixtureOptionsExplicit);

// Scale applied to Beta/Cback table columns. An explicit --table-cback wins;
// Auto uses the table-family convention (familyCback4pi) and falls back to
// dsigma for external --tables, whose family is unknown.
double resolveCbackScale(const Args& a);

}  // namespace csolve
