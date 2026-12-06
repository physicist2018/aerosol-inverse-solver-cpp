// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <optional>
#include <vector>

#include <Eigen/Dense>

#include "common.hpp"

namespace csolve {

// Linear solver used for the per-window least-squares systems.
//   Svd      - JacobiSVD least squares (rank revealing, safe default).
//   Cholesky - normal equations a^T a x = a^T b solved with Cholesky, with a
//              deterministic SVD fallback whenever the normal matrix is not
//              numerically positive definite (e.g. rank-deficient windows).
//   ColPivQR - column-pivoting Householder QR on the (augmented) system,
//              without forming normal equations; SVD fallback when rank
//              deficient.
enum class SolveBackend { Svd, Cholesky, ColPivQR };

struct NormCond {
  double norm = 0.0;
  double cond = std::numeric_limits<double>::infinity();
};

// Spectral norm and condition number (s_max / s_min over the numerical rank).
NormCond svdNormCond(const Mat& a);

namespace detail {

// Least squares with the same rank cutoff as numpy lstsq(rcond=None).
template <typename MatT, typename VecT>
VecT lstsqImpl(const MatT& a, const VecT& b) {
  const int m = static_cast<int>(a.rows());
  const int n = static_cast<int>(a.cols());
  VecT x = VecT::Zero(n);
  if (m <= 0 || n <= 0) return x;

  Eigen::JacobiSVD<MatT> svd(a, Eigen::ComputeFullU | Eigen::ComputeFullV);
  const auto& sv = svd.singularValues();
  if (sv.size() == 0) return x;
  const double smax = sv(0);
  const double rcond = kMachineEps * static_cast<double>(std::max(m, n));
  int rank = 0;
  for (int k = 0; k < sv.size(); ++k) {
    if (sv(k) > rcond * smax && sv(k) != 0.0)
      ++rank;
    else
      break;
  }
  if (rank == 0) return x;

  const auto& U = svd.matrixU();
  const auto& V = svd.matrixV();
  for (int k = 0; k < rank; ++k)
    x += (U.col(k).dot(b) / sv(k)) * V.col(k);
  return x;
}

}  // namespace detail

inline Vec lstsq(const Mat& a, const Vec& b) { return detail::lstsqImpl(a, b); }
inline Eigen::VectorXd lstsq(const Eigen::MatrixXd& a,
                             const Eigen::VectorXd& b) {
  return detail::lstsqImpl(a, b);
}

// Least squares via column-pivoting Householder QR, without normal equations.
// Falls back to SVD when the matrix is rank deficient or the result is not
// finite, preserving the minimum-norm solution of the SVD path.
Vec lstsqQR(const Mat& a, const Vec& b);

// Normal equations M = a^T a (nu x nu) and rhs = a^T b for the least-squares
// system a x ~ b, where a is the (possibly weighted) augmented matrix.
void formNormalEq(const Mat& a, const Vec& b, Mat& M, Vec& rhs);

// Same, but with row weights w: M = a^T diag(w^2) a, rhs = a^T diag(w^2) b.
void formNormalEqWeighted(const Mat& a, const Vec& b, const Vec& w, Mat& M,
                          Vec& rhs);

// Solves the SPD system M x = rhs (LLT, then LDLT). Returns false when M is not
// numerically positive definite or is too ill-conditioned, so the caller can
// fall back to the rank-revealing SVD least squares.
bool solveSPD(const Mat& M, const Vec& rhs, Vec& x);

// Cholesky backend SVD-fallback accounting (thread-safe). The counter is
// incremented whenever the Cholesky path has to fall back to SVD (ill-conditioned
// normal matrix, rank-deficient active subset, etc.). Reset once per run and
// reported to the log/console.
void resetCholFallbackCount();
long long cholFallbackCount();
void noteCholSvdFallback();

// Non-negative least squares (Lawson-Hanson) operating on precomputed normal
// equations M = a^T a, rhs = a^T b. `a`, `b` are only used to fall back to the
// SVD least squares on singular active subsets.
Vec nnlsNormalEq(const Mat& a, const Vec& b, const Mat& M, const Vec& rhs);

// Backend-aware wrappers. `Cholesky` forms the normal equations and solves them
// with Cholesky, falling back to SVD whenever that is not safely possible.
Vec lstsqBackend(const Mat& a, const Vec& b, SolveBackend backend);
Vec nnlsBackend(const Mat& a, const Vec& b, SolveBackend backend);

// Cholesky solve for a symmetric positive-definite band matrix.
// band[i*(2*kb+1) + (j-i+kb)] = M[i][j]; factorized in place.
// Returns std::nullopt when a pivot is not positive (the system is not
// numerically SPD), so the caller can fall back or propagate NaN.
std::optional<std::vector<double>> bandCholSolve(std::vector<double> band, int n,
                                                 int kb,
                                                 const std::vector<double>& b);

// Non-negative least squares (Lawson-Hanson): min ||a x - b||, x >= 0.
Vec nnls(const Mat& a, const Vec& b);

// Non-negative least squares with QR solves on active subsets and an SVD
// fallback for rank-deficient subsets.
Vec nnlsQr(const Mat& a, const Vec& b);

}  // namespace csolve
