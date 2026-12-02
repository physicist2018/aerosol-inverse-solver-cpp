// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

#include <Eigen/Dense>

#include "common.hpp"

namespace csolve {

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

  const auto U = svd.matrixU();
  const auto V = svd.matrixV();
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

// Cholesky solve for a symmetric positive-definite band matrix.
// band[i*(2*kb+1) + (j-i+kb)] = M[i][j]; factorized in place.
std::vector<double> bandCholSolve(std::vector<double> band, int n, int kb,
                                  const std::vector<double>& b);

// Non-negative least squares (Lawson-Hanson): min ||a x - b||, x >= 0.
Vec nnls(const Mat& a, const Vec& b);

}  // namespace csolve
