// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "inverse.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "basis.hpp"
#include "depol.hpp"
#include "linalg.hpp"
#include "monotone.hpp"
#include "parallel.hpp"

namespace csolve {

int nLrows(int nu, int order) {
  switch (order) {
    case 0:
      return nu;
    case 1:
      return std::max(nu - 1, 0);
    default:
      return std::max(nu - 2, 0);
  }
}

void regRowInto(Vec& row, int k, int order, double gamma) {
  row.setZero();
  switch (order) {
    case 0:
      row(k) = gamma;
      break;
    case 1:
      row(k) = gamma;
      row(k + 1) = -gamma;
      break;
    default:
      row(k) = gamma;
      row(k + 1) = -2.0 * gamma;
      row(k + 2) = gamma;
      break;
  }
}

namespace {

void buildAug(const Mat& a, double gamma, const Vec& weights, const Vec& g1n,
              const std::vector<double>& extra, int nExtra, int order, Mat& aug,
              Vec& rhs) {
  const int nch = static_cast<int>(a.rows());
  const int nu = static_cast<int>(a.cols());
  const int nL = nLrows(nu, order);
  aug = Mat::Zero(nch + nL + nExtra, nu);
  rhs = Vec::Zero(nch + nL + nExtra);
  for (int j = 0; j < nch; ++j) {
    aug.row(j) = weights(j) * a.row(j);
    rhs(j) = weights(j) * g1n(j);
  }
  for (int k = 0; k < nL; ++k) {
    aug.row(nch + k).setZero();
    switch (order) {
      case 0:
        aug(nch + k, k) = gamma;
        break;
      case 1:
        aug(nch + k, k) = gamma;
        aug(nch + k, k + 1) = -gamma;
        break;
      default:
        aug(nch + k, k) = gamma;
        aug(nch + k, k + 1) = -2.0 * gamma;
        aug(nch + k, k + 2) = gamma;
        break;
    }
  }
  for (int k = 0; k < nExtra; ++k) {
    for (int i = 0; i < nu; ++i)
      aug(nch + nL + k, i) = extra[static_cast<std::size_t>(k * nu + i)];
    rhs(nch + nL + k) = 0.0;
  }
}

void buildAug(const Mat& a, double gamma, const Vec& weights, const Vec& g1n,
              int order, Mat& aug, Vec& rhs) {
  buildAug(a, gamma, weights, g1n, {}, 0, order, aug, rhs);
}

// Unit smoothness operator D (regOrder 0/1/2) with D^T D, so that the normal
// matrix of [W A; gamma D] is G + gamma^2 * DtD.
Mat regNormalMat(int nu, int order) {
  const int nL = nLrows(nu, order);
  Mat M = Mat::Zero(nu, nu);
  Vec row = Vec::Zero(nu);
  for (int k = 0; k < nL; ++k) {
    regRowInto(row, k, order, 1.0);
    for (int i = 0; i < nu; ++i) {
      const double ri = row(i);
      if (ri == 0.0) continue;
      for (int j = 0; j < nu; ++j) M(i, j) += ri * row(j);
    }
  }
  return M;
}

double residualErr(const Mat& a, const Vec& c, const Vec& g1n) {
  const int nch = static_cast<int>(a.rows());
  double sum = 0.0;
  for (int j = 0; j < nch; ++j)
    sum += std::abs(a.row(j).dot(c) - g1n(j)) / g1n(j);
  return sum / nch;
}

double cvBruteforce(const Mat& a, double gamma, const Vec& weights,
                    const Vec& g1n, bool nonneg, int order,
                    SolveBackend backend) {
  const int nch = static_cast<int>(a.rows());
  const int nu = static_cast<int>(a.cols());
  const int nL = nLrows(nu, order);
  double total = 0.0;
  for (int skip = 0; skip < nch; ++skip) {
    Mat aug = Mat::Zero(nch - 1 + nL, nu);
    Vec rhs = Vec::Zero(nch - 1 + nL);
    int r = 0;
    for (int j = 0; j < nch; ++j) {
      if (j == skip) continue;
      aug.row(r) = weights(j) * a.row(j);
      rhs(r) = weights(j) * g1n(j);
      ++r;
    }
    for (int k = 0; k < nL; ++k) {
      aug.row(nch - 1 + k).setZero();
      switch (order) {
        case 0:
          aug(nch - 1 + k, k) = gamma;
          break;
        case 1:
          aug(nch - 1 + k, k) = gamma;
          aug(nch - 1 + k, k + 1) = -gamma;
          break;
        default:
          aug(nch - 1 + k, k) = gamma;
          aug(nch - 1 + k, k + 1) = -2.0 * gamma;
          aug(nch - 1 + k, k + 2) = gamma;
          break;
      }
    }
    const Vec c =
        nonneg ? nnlsBackend(aug, rhs, backend) : lstsqBackend(aug, rhs, backend);
    const double pred = a.row(skip).dot(c);
    total += std::abs(pred - g1n(skip)) / g1n(skip);
  }
  return total;
}

double cvClosed(const Mat& a, double gamma, const Vec& weights, const Vec& g1n,
                int order, bool& ok, SolveBackend backend) {
  const int nch = static_cast<int>(a.rows());
  const int nu = static_cast<int>(a.cols());
  const int nL = nLrows(nu, order);
  const int rows = nch + nL;
  ok = true;
  if (nu <= 0 || rows <= 0) return 0.0;

  Mat aug;
  Vec rhs;
  buildAug(a, gamma, weights, g1n, order, aug, rhs);

  // Fast path: leverage h_jj = a_j^T M^{-1} a_j from the normal equations.
  if (backend == SolveBackend::Cholesky) {
    Mat M;
    Vec b;
    formNormalEq(aug, rhs, M, b);
    Vec c;
    if (solveSPD(M, b, c)) {
      double score = 0.0;
      Vec y;
      Vec aj = Vec::Zero(nu);
      for (int j = 0; j < nch; ++j) {
        for (int i = 0; i < nu; ++i) aj(i) = a(j, i);
        if (!solveSPD(M, aj, y)) {
          ok = false;
          break;
        }
        const double lev = aj.dot(y);
        const double denom = 1.0 - weights(j) * weights(j) * lev;
        const double pred = a.row(j).dot(c);
        if (!(denom > 0)) {
          ok = false;
          break;
        }
        score += std::abs((g1n(j) - pred) / denom) / g1n(j);
      }
      if (ok) return score;
      ok = true;  // fall through to the SVD-based closed form
    }
  }

  Eigen::JacobiSVD<Mat> svd(aug, Eigen::ComputeFullV);
  const auto& sv = svd.singularValues();
  if (sv.size() == 0) {
    ok = false;
    return 0.0;
  }
  const double smax = sv(0);
  const double cutoff = kMachineEps * std::max(rows, nu) * smax;
  std::vector<int> keep;
  for (int p = 0; p < sv.size(); ++p)
    if (sv(p) > cutoff && sv(p) != 0) keep.push_back(p);

  const Vec c = lstsq(aug, rhs);
  const auto V = svd.matrixV();

  double score = 0.0;
  for (int j = 0; j < nch; ++j) {
    double lev = 0.0;
    for (int p : keep) {
      const double q = V.col(p).dot(a.row(j).transpose());
      lev += (q / sv(p)) * (q / sv(p));
    }
    const double denom = 1.0 - weights(j) * weights(j) * lev;
    const double pred = a.row(j).dot(c);
    if (!(denom > 0)) {
      ok = false;
      break;
    }
    score += std::abs((g1n(j) - pred) / denom) / g1n(j);
  }
  return score;
}

void sortSolutions(std::vector<Solution>& sol) {
  std::stable_sort(sol.begin(), sol.end(), [](const Solution& x,
                                              const Solution& y) {
    return compareFloats(x.err, y.err) < 0;
  });
}

}  // namespace

Vec solveGamma(const Mat& a, double gamma, const Vec& weights, const Vec& g1n,
               bool nonneg, int order, SolveBackend backend) {
  Mat aug;
  Vec rhs;
  buildAug(a, gamma, weights, g1n, order, aug, rhs);
  return nonneg ? nnlsBackend(aug, rhs, backend)
                : lstsqBackend(aug, rhs, backend);
}

Vec solveGammaRows(const Mat& a, double gamma, const Vec& weights,
                   const Vec& g1n, bool nonneg,
                   const std::vector<double>& extra, int nExtra, int order,
                   SolveBackend backend) {
  Mat aug;
  Vec rhs;
  buildAug(a, gamma, weights, g1n, extra, nExtra, order, aug, rhs);
  return nonneg ? nnlsBackend(aug, rhs, backend)
                : lstsqBackend(aug, rhs, backend);
}

Solutions scanVariants(const Design& d, const std::vector<double>& g1,
                       GammaSelect gammaSel, double gammaRel, double gammaMin,
                       double gammaMax, int nGamma, bool nonneg, bool relative,
                       Console& con, const DepolCons* dc,
                       const CancelToken* cancel, const FractionFn& progress,
                       int jobs, SolveBackend backend) {
  Solutions out;
  out.monotone = d.monotone;
  out.bins = d.bins;
  out.regOrder = d.regOrder;
  out.kernelOrder = d.kernelOrder;
  if (d.nW == 0 || d.nM == 0) return out;

  const int nch = static_cast<int>(g1.size());
  for (int j = 0; j < nch; ++j)
    if (!(g1[static_cast<std::size_t>(j)] > 0))
      throw std::runtime_error("all measured coefficients g1 must be positive");

  double scale = g1[0];
  for (int j = 1; j < nch; ++j) scale = std::max(scale, g1[static_cast<std::size_t>(j)]);

  Vec g1n = Vec::Zero(nch);
  Vec weights = Vec::Zero(nch);
  for (int j = 0; j < nch; ++j) {
    g1n(j) = g1[static_cast<std::size_t>(j)] / scale;
    weights(j) = relative ? 1.0 / g1n(j) : 1.0;
  }

  nonneg = nonneg || d.monotone;
  if (d.nu > nch && !d.monotone)
    con.warnf(
        "[warning] unknowns per window (%d) exceed measurements (%d): the "
        "solution relies mainly on regularization\n",
        d.nu, nch);

  const int nu = d.nu;
  // Bounded solve matrices (Mat/Vec) live on the stack; reject oversized
  // problems up front instead of overflowing the fixed storage in release
  // builds. The augmented system has nch + nLrows + nExtra rows.
  const int nExtraMax = dc != nullptr ? dc->maxExtraRows() : 0;
  if (nch > kMaxChannels || nu > kMaxUnknowns ||
      nch + nLrows(nu, d.regOrder) + nExtraMax > kMaxRows)
    throw std::runtime_error(
        "problem size exceeds the stack solve matrix limits (channels <= " +
        std::to_string(kMaxChannels) + ", unknowns <= " +
        std::to_string(kMaxUnknowns) + ", rows <= " +
        std::to_string(kMaxRows) + ")");
  std::vector<double> grel;
  if (gammaSel == GammaSelect::Fixed) {
    grel.push_back(gammaRel);
  } else {
    const int ng = std::max(nGamma, 1);
    const std::vector<double> lin = linspace(gammaMin, gammaMax, ng);
    grel.resize(static_cast<std::size_t>(ng));
    for (int k = 0; k < ng; ++k)
      grel[static_cast<std::size_t>(k)] = std::pow(10.0, lin[static_cast<std::size_t>(k)]);
  }

  // Unit smoothness operator D^T D; shared by every window (same nu/order).
  Mat regDtD;
  if (backend == SolveBackend::Cholesky) regDtD = regNormalMat(nu, d.regOrder);

  const int nm = d.nM, nw = d.nW;
  const int total = nm * nw;
  out.sol.assign(static_cast<std::size_t>(total), Solution{});
  out.n = total;
  out.scale = scale;

  parallelFor(
      total, jobs, cancel,
      [&](int t) {
    const int im = t / nw, iw = t % nw;
    Mat A = Mat::Zero(nch, nu);
    const double* blk = d.block(im, iw);
    for (int j = 0; j < nch; ++j)
      for (int i = 0; i < nu; ++i)
        A(j, i) = blk[j * nu + i];
    const double s0 = d.s0[static_cast<std::size_t>(im * nw + iw)];

    // Precompute the data-dependent part of the normal equations once per
    // window: M(gamma) = G + gamma^2 * DtD, rhs = b0. This removes the SVD from
    // the per-gamma sweep and makes the Cholesky inner solves cheap.
    const bool ne = (backend == SolveBackend::Cholesky);
    Mat G;
    Vec b0;
    if (ne) formNormalEqWeighted(A, g1n, weights, G, b0);

    auto solveAt = [&](double gam) -> Vec {
      if (!ne) return solveGamma(A, gam, weights, g1n, nonneg, d.regOrder, backend);
      Mat M = G;
      if (gam != 0.0) M += (gam * gam) * regDtD;
      if (!nonneg) {
        Vec x;
        if (solveSPD(M, b0, x)) return x;
        noteCholSvdFallback();
        return solveGamma(A, gam, weights, g1n, false, d.regOrder);
      }
      Mat aug;
      Vec rhs;
      buildAug(A, gam, weights, g1n, d.regOrder, aug, rhs);
      Vec probe;
      if (!solveSPD(M, b0, probe)) {
        noteCholSvdFallback();
        return nnls(aug, rhs);
      }
      return nnlsNormalEq(aug, rhs, M, b0);
    };

    double gamma = 0.0;
    Vec cNorm = Vec::Zero(nu);
    if (gammaSel == GammaSelect::Fixed) {
      gamma = grel[0] * s0;
      cNorm = solveAt(gamma);
    } else {
      double best = std::numeric_limits<double>::infinity();
      for (double gr : grel) {
        throwIfCancelled(cancel);
        const double gk = gr * s0;
        double score = 0.0;
        if (gammaSel == GammaSelect::CV) {
          // Scoring backend: QR when the user chose QR (stable, no normal
          // equations), SVD for svd/chol. The LOO curve is flat near its
          // minimum, so coupling chol to SVD keeps gamma selection identical to
          // the baseline and avoids the cond^2 noise of normal equations. The
          // final solution below always uses `backend`.
          const SolveBackend scoreBackend =
              (backend == SolveBackend::ColPivQR) ? SolveBackend::ColPivQR
                                                  : SolveBackend::Svd;
          if (nonneg) {
            score = cvBruteforce(A, gk, weights, g1n, true, d.regOrder,
                                 scoreBackend);
          } else {
            bool ok = false;
            const double sc =
                cvClosed(A, gk, weights, g1n, d.regOrder, ok, scoreBackend);
            score = ok ? sc
                       : cvBruteforce(A, gk, weights, g1n, false, d.regOrder,
                                      scoreBackend);
          }
        } else {
          const Vec cv = solveAt(gk);
          score = residualErr(A, cv, g1n);
        }
        if (score < best) {
          best = score;
          gamma = gk;
        }
      }
      cNorm = solveAt(gamma);
    }

    Vec cAbs = cNorm * scale;
    if (nonneg)
      for (int i = 0; i < nu; ++i)
        if (cAbs(i) < 0) cAbs(i) = 0;
    if (dc != nullptr) {
      const auto rows = dc->rows(im, iw, std::vector<double>(cAbs.data(), cAbs.data() + nu));
      const int nExtra = static_cast<int>(rows.size()) / std::max(nu, 1);
      if (nExtra > 0) {
        const Vec c2 = solveGammaRows(A, gamma, weights, g1n, nonneg, rows,
                                      nExtra, d.regOrder, backend);
        cAbs = c2 * scale;
        if (nonneg)
          for (int i = 0; i < nu; ++i)
            if (cAbs(i) < 0) cAbs(i) = 0;
      }
    }
    Vec gfit = A * cAbs;
    double err = 0.0;
    for (int j = 0; j < nch; ++j)
      err += std::abs(gfit(j) - g1[static_cast<std::size_t>(j)]) /
             g1[static_cast<std::size_t>(j)];
    err /= nch;

    Solution& so = out.sol[static_cast<std::size_t>(t)];
    so.mRe = d.mRe[static_cast<std::size_t>(im)];
    so.mIm = d.mIm[static_cast<std::size_t>(im)];
    so.mIdx = im;
    so.degree = d.degree[static_cast<std::size_t>(iw)];
    so.bins = d.bins;
    so.r0 = d.r0[static_cast<std::size_t>(iw)];
    so.r1 = d.r1[static_cast<std::size_t>(iw)];
    so.gamma = gamma;
    so.C.assign(cAbs.data(), cAbs.data() + nu);
    so.nu = nu;
    so.geomIndex = iw;
    so.err = err;
    so.gFit.assign(gfit.data(), gfit.data() + nch);
    so.id = t;
    so.sfrac = d.sfrac.empty()
                   ? std::numeric_limits<double>::quiet_NaN()
                   : d.sfrac[static_cast<std::size_t>(im)];
      },
      progress, 0.0, 1.0);

  sortSolutions(out.sol);
  return out;
}

}  // namespace csolve
