// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "args.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>

#include "common.hpp"
#include "mixture.hpp"

namespace csolve {

int Args::bestCount(int nTot) const {
  int g = static_cast<int>(std::lround(best));
  if (best < 1) g = static_cast<int>(std::lround(static_cast<double>(nTot) * best));
  if (g < 1) g = 1;
  if (g > nTot) g = nTot;
  return g;
}

namespace {

[[noreturn]] void bad(const std::string& msg) { throw std::runtime_error(msg); }

}  // namespace

std::vector<std::string> validateArgs(Args& a, bool tablesExplicit,
                                      bool mixtureOptionsExplicit) {
  std::vector<std::string> warnings;
  if (a.method == Method::Monotone && !a.nonneg)
    bad("option --no-nonneg is incompatible with --method monotone");
  if (a.nr0 < 1) bad("option --nr0 must be >= 1");
  if (a.nr1 < 1) bad("option --nr1 must be >= 1");
  if (a.nrOut < 2) bad("option --nr-out must be >= 2");
  if (a.quadOrder < 1) bad("option --quad-order must be >= 1");
  if (a.ngamma < 1) bad("option --ngamma must be >= 1");
  if (a.nMIm < 0) bad("option --nmim must be >= 0 (0 = table nodes only)");
  if (a.nMIm > 0 && std::isfinite(a.mImStep))
    bad("options --nmim and --mim-step are mutually exclusive");
  if (std::isfinite(a.mImStep) && !(a.mImStep > 0))
    bad("option --mim-step must be > 0 when set");
  if (!(a.r0Min > 0)) bad("option --r0-min must be > 0");
  if (!(a.dxMax > 0)) bad("option --dx-max must be > 0");
  if (!(a.logSpan > 0)) bad("option --log-span must be > 0");
  if (!(a.gammaRel >= 0)) bad("option --gamma-rel must be >= 0");
  if (!isFinite(a.best) || !(a.best > 0))
    bad("option --best must be a finite number > 0");
  if (a.best > 1 && a.best != std::trunc(a.best)) {
    const double rounded = std::round(a.best);
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "[warning] --best=%g is not an integer; rounding to %g\n",
                  a.best, rounded);
    warnings.emplace_back(buf);
    a.best = rounded;
  }
  if (a.nBasis < 1) bad("option --n-basis must be >= 1");
  if (a.nBasis > kMaxUnknowns)
    bad("option --n-basis must be <= " + std::to_string(kMaxUnknowns) +
        " (stack solve matrix limit)");

  static const std::set<std::string> types = {
      "sphere", "spheroid", "agglomerate", "agglomerate-cs",
      "sphere+spheroid", "sphere+agglomerate"};
  if (a.type.rfind("sphere+", 0) == 0 && !isMixedType(a.type))
    bad("unsupported mixture --type '" + a.type +
        "' (allowed: sphere+spheroid, sphere+agglomerate)");
  if (!tablesExplicit && !types.count(a.type))
    bad("unknown built-in table set '" + a.type + "'");

  const bool mixed = isMixedType(a.type);
  if (!mixed && mixtureOptionsExplicit)
    bad("options --sphere-frac/--sfrac-min/--sfrac-max/--n-sfrac require a "
        "mixture --type (sphere+...)");
  if (mixed && a.tableCback != CbackConv::Auto)
    warnings.emplace_back(
        "[warning] --table-cback is ignored for mixture --type: mixture "
        "kernels use per-family Cback conventions\n");
  if (a.sphereFracSet && !(a.sphereFrac >= 0 && a.sphereFrac <= 1))
    bad("option --sphere-frac must be between 0 and 1");
  if (!(a.sfracMin >= 0 && a.sfracMin <= 1))
    bad("option --sfrac-min must be between 0 and 1");
  if (!(a.sfracMax >= 0 && a.sfracMax <= 1))
    bad("option --sfrac-max must be between 0 and 1");
  if (a.sfracMax < a.sfracMin)
    bad("option --sfrac-max must be >= --sfrac-min");
  if (!(a.batchThin >= 0) || !isFinite(a.batchThin))
    bad("option --batch-thin must be finite and >= 0");
  if (a.jobs < 0) bad("option --jobs must be >= 0");
  if (a.lidarRatioIter < 1) bad("option --lidar-ratio-iter must be >= 1");
  if (!(a.lidarRatioW >= 0)) bad("option --lidar-ratio-w must be >= 0");
  if (!(a.depolRatioW >= 0)) bad("option --depol-ratio-w must be >= 0");
  if (a.plotFontSize != 0 && !(a.plotFontSize >= 4 && a.plotFontSize <= 72))
    bad("option --plot-font-size must be 0 or between 4 and 72");
  if (a.plotBestLimit < 0)
    bad("option --plot-best-limit must be >= 0");
  if (a.spectrumWlMin < 0 || a.spectrumWlMax < 0)
    bad("options --spectrum-wl-min/--spectrum-wl-max must be >= 0");
  if (a.spectrumWlMin > 0 && a.spectrumWlMax > 0 &&
      !(a.spectrumWlMax > a.spectrumWlMin))
    bad("option --spectrum-wl-max must be greater than --spectrum-wl-min");
  return warnings;
}

double resolveCbackScale(const Args& a) {
  switch (a.tableCback) {
    case CbackConv::Pi4:
      return 1.0 / (4.0 * kPi);
    case CbackConv::DSigma:
      return 1.0;
    default:
      // External --tables: the family convention is unknown, keep the
      // historical dsigma default.
      if (!a.tables.empty()) return 1.0;
      return familyCback4pi(a.type) ? 1.0 / (4.0 * kPi) : 1.0;
  }
}

}  // namespace csolve