// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Central place for the small option/kind enums shared across the solver.
// Keeping them here avoids scattering the same "kind" types (and their
// helpers) over unrelated headers and cuts accidental header coupling.

namespace csolve {

// Cross-section channel kind (tables.hpp).
enum class ChKind { Alpha, Beta };

// Window basis (basis.hpp).
enum class BasisKind { Spline, Bins };

// Distribution the inverse problem is solved for (kernels.hpp). Kernel order
// 1 = dN/dlnr, 2 = dS/dlnr, 3 = dV/dlnr, 4 = d(r^4 N)/dlnr.
enum KernelOrder { kKernelNumber = 1, kKernelSurface = 2, kKernelVolume = 3,
                   kKernelFourth = 4 };
inline constexpr int kDefaultKernelOrder = kKernelVolume;

// Monotone-inversion method (monotone.hpp).
enum class Method { Monotone, Spline };

inline const char* methodName(Method m) {
  return m == Method::Monotone ? "monotone" : "spline";
}

// Log-normal mode estimation method (stats.hpp).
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

// Regularization-strength selection (inverse.hpp).
enum class GammaSelect { Fixed, CV, Err };

// Depolarization constraint mode (depol.hpp).
enum class DepolMode { Func, Rank };

// Plotting backend (plot.hpp).
enum class PlotBackend { Gnuplot, Internal };

// Linear solver used for the per-window least-squares systems (linalg.hpp):
//   Svd      - JacobiSVD least squares (rank revealing, safe default).
//   Cholesky - normal equations a^T a x = a^T b solved with Cholesky, with a
//              deterministic SVD fallback whenever the normal matrix is not
//              numerically positive definite (e.g. rank-deficient windows).
//   ColPivQR - column-pivoting Householder QR on the (augmented) system,
//              without forming normal equations; SVD fallback when rank
//              deficient.
enum class SolveBackend { Svd, Cholesky, ColPivQR };

// Stages reported to the GUI / progress listeners (progress.hpp).
enum class Stage { Prepare, Design, Scan, Output, Spectra, Done };

}  // namespace csolve
