// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "linalg.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace csolve {

namespace {

// Relative pivot floor for the LLT factor (diagonal of L, i.e. sqrt of the
// pivots). Rejecting below this keeps cond(aug) <= ~1e5, so the normal-equation
// solution retains ~1e-6 relative accuracy in double precision. Rank-deficient
// or near-singular windows fall back to the rank-revealing SVD.
constexpr double kPivotFloor = 1e-5;

// Thread-safe count of SVD fallbacks taken by the Cholesky backend.
std::atomic<long long> g_cholSvdFallbacks{0};

// Checks the smallest/largest pivot of a factor against a relative floor.
bool pivotsAcceptable(const Vec& diag, double floorRel) {
  double dmin = std::numeric_limits<double>::infinity();
  double dmax = 0.0;
  for (int i = 0; i < static_cast<int>(diag.size()); ++i) {
    const double d = std::abs(diag(i));
    dmin = std::min(dmin, d);
    dmax = std::max(dmax, d);
  }
  return dmax > 0.0 && dmin >= floorRel * dmax;
}

// Column-pivoting Householder QR least squares. Falls back to SVD when rank
// deficient or non-finite, to keep the minimum-norm solution of the SVD path.
Vec lstsqQrImpl(const Mat& a, const Vec& b) {
  const int m = static_cast<int>(a.rows());
  const int n = static_cast<int>(a.cols());
  Vec x = Vec::Zero(n);
  if (m <= 0 || n <= 0) return x;
  Eigen::ColPivHouseholderQR<Mat> qr(a);
  if (qr.rank() < n) return lstsq(a, b);
  x = qr.solve(b);
  if (!x.allFinite()) return lstsq(a, b);
  return x;
}

}  // namespace

void resetCholFallbackCount() {
  g_cholSvdFallbacks.store(0, std::memory_order_relaxed);
}

long long cholFallbackCount() {
  return g_cholSvdFallbacks.load(std::memory_order_relaxed);
}

void noteCholSvdFallback() {
  g_cholSvdFallbacks.fetch_add(1, std::memory_order_relaxed);
}

NormCond svdNormCond(const Mat& a) {
  const int m = static_cast<int>(a.rows());
  const int n = static_cast<int>(a.cols());
  NormCond out;
  if (m <= 0 || n <= 0) return out;

  Eigen::JacobiSVD<Mat> svd(a);
  const auto& sv = svd.singularValues();
  if (sv.size() == 0) {
    out.cond = std::numeric_limits<double>::quiet_NaN();
    return out;
  }
  out.norm = sv(0);
  if (!(out.norm > 0)) return out;

  const double rcond = kMachineEps * static_cast<double>(std::max(m, n));
  double smin = 0.0;
  int rank = 0;
  for (int k = 0; k < sv.size(); ++k) {
    if (sv(k) > rcond * out.norm && sv(k) > 0) {
      smin = sv(k);
      ++rank;
    } else {
      break;
    }
  }
  if (rank < std::min(m, n)) return out;  // rank deficient
  out.cond = out.norm / smin;
  return out;
}

std::optional<std::vector<double>> bandCholSolve(
    std::vector<double> band, int n, int kb, const std::vector<double>& b) {
  const int w = 2 * kb + 1;
  for (int i = 0; i < n; ++i) {
    const int j0 = (i - kb > 0) ? i - kb : 0;
    for (int j = j0; j <= i; ++j) {
      double s = band[static_cast<std::size_t>(i * w + (j - i + kb))];
      int k0 = (i - kb > 0) ? i - kb : 0;
      if (j - kb > k0) k0 = j - kb;
      for (int k = k0; k < j; ++k)
        s -= band[static_cast<std::size_t>(i * w + (k - i + kb))] *
             band[static_cast<std::size_t>(j * w + (k - j + kb))];
      if (j == i) {
        // A non-positive pivot means the system is not positive definite;
        // report failure instead of silently flooring the pivot, so the caller
        // can fall back or propagate NaN.
        if (!(s > 0)) return std::nullopt;
        band[static_cast<std::size_t>(i * w + kb)] = std::sqrt(s);
      } else {
        band[static_cast<std::size_t>(i * w + (j - i + kb))] =
            s / band[static_cast<std::size_t>(j * w + kb)];
      }
    }
  }
  std::vector<double> x(static_cast<std::size_t>(n), 0.0);
  for (int i = 0; i < n; ++i) {
    double s = b[static_cast<std::size_t>(i)];
    const int k0 = (i - kb > 0) ? i - kb : 0;
    for (int k = k0; k < i; ++k)
      s -= band[static_cast<std::size_t>(i * w + (k - i + kb))] *
           x[static_cast<std::size_t>(k)];
    x[static_cast<std::size_t>(i)] = s / band[static_cast<std::size_t>(i * w + kb)];
  }
  for (int i = n - 1; i >= 0; --i) {
    double s = x[static_cast<std::size_t>(i)];
    for (int k = i + 1; k < n && k <= i + kb; ++k)
      s -= band[static_cast<std::size_t>(k * w + (i - k + kb))] *
           x[static_cast<std::size_t>(k)];
    x[static_cast<std::size_t>(i)] = s / band[static_cast<std::size_t>(i * w + kb)];
  }
  return x;
}

template <typename SolveFn>
Vec nnlsImpl(const Mat& a, const Vec& b, SolveFn solve) {
  const int m = static_cast<int>(a.rows());
  const int n = static_cast<int>(a.cols());
  Vec x = Vec::Zero(n);
  if (n <= 0) return x;

  std::vector<bool> passive(static_cast<std::size_t>(n), false);
  std::vector<int> cols(static_cast<std::size_t>(n), 0);

  double g0 = 0.0;
  for (int j = 0; j < n; ++j) {
    const double s = a.col(j).dot(b);
    if (std::abs(s) > g0) g0 = std::abs(s);
  }
  if (g0 == 0.0) g0 = 1.0;
  const double tol = 1e-12 * g0;
  const int maxIter = 3 * n + 10;

  for (int iter = 0; iter < maxIter; ++iter) {
    const Vec res = b - a * x;
    int best = -1;
    double bestv = tol;
    for (int j = 0; j < n; ++j) {
      if (passive[static_cast<std::size_t>(j)]) continue;
      const double s = a.col(j).dot(res);
      if (s > bestv) {
        bestv = s;
        best = j;
      }
    }
    if (best < 0) break;
    passive[static_cast<std::size_t>(best)] = true;

    for (int inner = 0; inner < maxIter; ++inner) {
      int np = 0;
      for (int j = 0; j < n; ++j)
        if (passive[static_cast<std::size_t>(j)]) cols[static_cast<std::size_t>(np++)] = j;

      Mat sub(m, np);
      for (int i = 0; i < m; ++i)
        for (int k = 0; k < np; ++k)
          sub(i, k) = a(i, cols[static_cast<std::size_t>(k)]);
      const Vec z = solve(sub, b);

      bool allpos = true;
      double alpha = 1.0;
      for (int k = 0; k < np; ++k) {
        const int j = cols[static_cast<std::size_t>(k)];
        if (z(k) <= 0.0) {
          allpos = false;
          const double denom = x(j) - z(k);
          if (denom > 0) {
            const double r = x(j) / denom;
            if (r < alpha) alpha = r;
          } else {
            alpha = 0.0;
          }
        }
      }
      if (allpos) {
        for (int k = 0; k < np; ++k) x(cols[static_cast<std::size_t>(k)]) = z(k);
        break;
      }
      for (int k = 0; k < np; ++k) {
        const int j = cols[static_cast<std::size_t>(k)];
        x(j) += alpha * (z(k) - x(j));
      }
      for (int j = 0; j < n; ++j)
        if (passive[static_cast<std::size_t>(j)] && x(j) <= 1e-14)
          passive[static_cast<std::size_t>(j)] = false;
    }
  }
  return x;
}

Vec lstsqQR(const Mat& a, const Vec& b) { return lstsqQrImpl(a, b); }

Vec nnls(const Mat& a, const Vec& b) {
  return nnlsImpl(a, b,
                  [](const Mat& A, const Vec& B) { return lstsq(A, B); });
}

Vec nnlsQr(const Mat& a, const Vec& b) {
  return nnlsImpl(a, b,
                  [](const Mat& A, const Vec& B) { return lstsqQrImpl(A, B); });
}

void formNormalEq(const Mat& a, const Vec& b, Mat& M, Vec& rhs) {
  const int n = static_cast<int>(a.cols());
  M = Mat::Zero(n, n);
  rhs = Vec::Zero(n);
  if (n <= 0) return;
  M = a.transpose() * a;
  rhs = a.transpose() * b;
}

void formNormalEqWeighted(const Mat& a, const Vec& b, const Vec& w, Mat& M,
                          Vec& rhs) {
  const int n = static_cast<int>(a.cols());
  M = Mat::Zero(n, n);
  rhs = Vec::Zero(n);
  if (n <= 0) return;
  Mat aw = a;
  Vec bw = b;
  for (int j = 0; j < static_cast<int>(a.rows()); ++j) {
    aw.row(j) *= w(j);
    bw(j) *= w(j);
  }
  M = aw.transpose() * aw;
  rhs = aw.transpose() * bw;
}

bool solveSPD(const Mat& M, const Vec& rhs, Vec& x) {
  const int n = static_cast<int>(M.rows());
  if (n <= 0) {
    x = Vec::Zero(n);
    return true;
  }
  if (static_cast<int>(M.cols()) != n ||
      static_cast<int>(rhs.size()) != n)
    return false;

  {
    Eigen::LLT<Mat> llt(M);
    if (llt.info() == Eigen::Success) {
      Mat L = llt.matrixL();
      Vec d = L.diagonal();
      if (pivotsAcceptable(d, kPivotFloor)) {
        x = llt.solve(rhs);
        if (x.allFinite()) return true;
      }
    }
  }
  {
    Eigen::LDLT<Mat> ldlt(M);
    if (ldlt.info() == Eigen::Success && ldlt.isPositive()) {
      Vec d = ldlt.vectorD();
      bool allPositive = true;
      for (int i = 0; i < n; ++i)
        if (!(d(i) > 0.0)) allPositive = false;
      if (allPositive && pivotsAcceptable(d, kPivotFloor * kPivotFloor)) {
        x = ldlt.solve(rhs);
        if (x.allFinite()) return true;
      }
    }
  }
  return false;
}

Vec nnlsNormalEq(const Mat& a, const Vec& b, const Mat& M, const Vec& rhs) {
  const int m = static_cast<int>(a.rows());
  const int n = static_cast<int>(a.cols());
  Vec x = Vec::Zero(n);
  if (n <= 0) return x;

  std::vector<bool> passive(static_cast<std::size_t>(n), false);
  std::vector<int> cols(static_cast<std::size_t>(n), 0);

  double g0 = 0.0;
  for (int j = 0; j < n; ++j)
    if (std::abs(rhs(j)) > g0) g0 = std::abs(rhs(j));
  if (g0 == 0.0) g0 = 1.0;
  const double tol = 1e-12 * g0;
  const int maxIter = 3 * n + 10;

  for (int iter = 0; iter < maxIter; ++iter) {
    // Gradient of ||a x - b||^2 / 2 is a^T (a x - b) = M x - rhs, so the
    // largest positive component of rhs - M x suggests the next passive column.
    const Vec grad = rhs - M * x;
    int best = -1;
    double bestv = tol;
    for (int j = 0; j < n; ++j) {
      if (passive[static_cast<std::size_t>(j)]) continue;
      if (grad(j) > bestv) {
        bestv = grad(j);
        best = j;
      }
    }
    if (best < 0) break;
    passive[static_cast<std::size_t>(best)] = true;

    for (int inner = 0; inner < maxIter; ++inner) {
      int np = 0;
      for (int j = 0; j < n; ++j)
        if (passive[static_cast<std::size_t>(j)]) cols[static_cast<std::size_t>(np++)] = j;

      Mat subM = Mat::Zero(np, np);
      Vec subR = Vec::Zero(np);
      for (int r2 = 0; r2 < np; ++r2) {
        const int jr = cols[static_cast<std::size_t>(r2)];
        subR(r2) = rhs(jr);
        for (int c2 = 0; c2 < np; ++c2) {
          const int jc = cols[static_cast<std::size_t>(c2)];
          subM(r2, c2) = M(jr, jc);
        }
      }

      Vec z;
      if (!solveSPD(subM, subR, z)) {
        noteCholSvdFallback();
        Mat sub(m, np);
        for (int i = 0; i < m; ++i)
          for (int k = 0; k < np; ++k)
            sub(i, k) = a(i, cols[static_cast<std::size_t>(k)]);
        z = lstsq(sub, b);
      }

      bool allpos = true;
      double alpha = 1.0;
      for (int k = 0; k < np; ++k) {
        const int j = cols[static_cast<std::size_t>(k)];
        if (z(k) <= 0.0) {
          allpos = false;
          const double denom = x(j) - z(k);
          if (denom > 0) {
            const double r = x(j) / denom;
            if (r < alpha) alpha = r;
          } else {
            alpha = 0.0;
          }
        }
      }
      if (allpos) {
        for (int k = 0; k < np; ++k) x(cols[static_cast<std::size_t>(k)]) = z(k);
        break;
      }
      for (int k = 0; k < np; ++k) {
        const int j = cols[static_cast<std::size_t>(k)];
        x(j) += alpha * (z(k) - x(j));
      }
      for (int j = 0; j < n; ++j)
        if (passive[static_cast<std::size_t>(j)] && x(j) <= 1e-14)
          passive[static_cast<std::size_t>(j)] = false;
    }
  }
  return x;
}

Vec lstsqBackend(const Mat& a, const Vec& b, SolveBackend backend) {
  if (backend == SolveBackend::Svd) return lstsq(a, b);
  if (backend == SolveBackend::ColPivQR) return lstsqQR(a, b);
  Mat M;
  Vec rhs;
  formNormalEq(a, b, M, rhs);
  Vec x;
  if (solveSPD(M, rhs, x)) return x;
  noteCholSvdFallback();
  return lstsq(a, b);
}

Vec nnlsBackend(const Mat& a, const Vec& b, SolveBackend backend) {
  if (backend == SolveBackend::Svd) return nnls(a, b);
  if (backend == SolveBackend::ColPivQR) {
    // Rank-deficient systems go straight to SVD so the minimum-norm behaviour
    // matches the SVD backend instead of a pivoted but non-minimum solution.
    Eigen::ColPivHouseholderQR<Mat> qr(a);
    if (qr.rank() < static_cast<int>(a.cols())) return nnls(a, b);
    return nnlsQr(a, b);
  }
  Mat M;
  Vec rhs;
  formNormalEq(a, b, M, rhs);
  Vec probe;
  if (!solveSPD(M, rhs, probe)) {
    noteCholSvdFallback();
    return nnls(a, b);
  }
  return nnlsNormalEq(a, b, M, rhs);
}

}  // namespace csolve
