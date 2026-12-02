// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "stats.hpp"

#include <cmath>
#include <limits>

#include <Eigen/Dense>

#include "common.hpp"
#include "linalg.hpp"

namespace csolve {

double qDvol(double r) { return 3.0 / (4.0 * kPi * r * r * r * r); }

double lognormalVolume(double r, double v, double rg, double sigma) {
  const double s = std::log(sigma);
  const double z = std::log(r / rg);
  return v / (std::sqrt(2.0 * kPi) * s) * std::exp(-(z * z) / (2.0 * s * s));
}

double demoTrueDistribution(double r) {
  return lognormalVolume(r, 4.0e7, 0.15, 1.5) +
         lognormalVolume(r, 6.0e7, 1.2, 1.7);
}

Moments sizeMoments(const std::vector<double>& nAvg,
                    const std::vector<double>& rGrid) {
  const int n = static_cast<int>(nAvg.size());
  std::vector<double> f(static_cast<std::size_t>(n), 0.0);
  std::vector<double> lnr(static_cast<std::size_t>(n), 0.0);
  std::vector<double> fr(static_cast<std::size_t>(n), 0.0);
  std::vector<double> nq(static_cast<std::size_t>(n), 0.0);
  int cov = 0;
  double rlo = std::numeric_limits<double>::quiet_NaN();
  double rhi = std::numeric_limits<double>::quiet_NaN();
  for (int i = 0; i < n; ++i) {
    lnr[static_cast<std::size_t>(i)] = std::log(rGrid[static_cast<std::size_t>(i)]);
    if (isFinite(nAvg[static_cast<std::size_t>(i)])) {
      double v = nAvg[static_cast<std::size_t>(i)];
      if (v < 0) v = 0.0;
      f[static_cast<std::size_t>(i)] = v;
      fr[static_cast<std::size_t>(i)] = v / rGrid[static_cast<std::size_t>(i)];
      nq[static_cast<std::size_t>(i)] = v * qDvol(rGrid[static_cast<std::size_t>(i)]);
      ++cov;
      if (cov == 1 || rGrid[static_cast<std::size_t>(i)] < rlo) rlo = rGrid[static_cast<std::size_t>(i)];
      if (cov == 1 || rGrid[static_cast<std::size_t>(i)] > rhi) rhi = rGrid[static_cast<std::size_t>(i)];
    }
  }
  const double vConc = trapz(f, lnr);
  const double mLn1 = trapz(fr, lnr);
  const double nNum = trapz(nq, rGrid);

  Moments m;
  m.VolConcUm3PerCm3 = vConc / kCm3PerM3;
  m.NCm3 = nNum / kCm3PerM3;
  m.VolMeanUm3 = (nNum > 0) ? vConc / nNum
                            : std::numeric_limits<double>::quiet_NaN();
  m.REffUm = (mLn1 > 0) ? vConc / mLn1
                        : std::numeric_limits<double>::quiet_NaN();
  m.RCovMinUm = rlo;
  m.RCovMaxUm = rhi;
  m.CovFrac = (n > 0) ? static_cast<double>(cov) / n : 0.0;
  return m;
}

namespace {

CsMode fitLognormalLn(const std::vector<double>& x, const std::vector<double>& y,
                      const std::vector<double>* w) {
  CsMode out;
  out.V = out.Rm = out.Sigma = std::numeric_limits<double>::quiet_NaN();
  out.ok = false;
  const int n = static_cast<int>(x.size());
  if (n < 3) return out;

  Eigen::MatrixXd a = Eigen::MatrixXd::Zero(n, 3);
  Eigen::VectorXd b = Eigen::VectorXd::Zero(n);
  for (int i = 0; i < n; ++i) {
    double sw = 1.0;
    if (w) {
      if ((*w)[static_cast<std::size_t>(i)] <= 0) continue;
      sw = std::sqrt((*w)[static_cast<std::size_t>(i)]);
    }
    a(i, 0) = sw;
    a(i, 1) = sw * x[static_cast<std::size_t>(i)];
    a(i, 2) = sw * x[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(i)];
    b(i) = sw * y[static_cast<std::size_t>(i)];
  }
  const Eigen::VectorXd coef = lstsq(a, b);
  const double ca = coef(0), cb = coef(1), cc = coef(2);
  if (cc >= 0 || !isFinite(cc)) return out;
  const double mu = -cb / (2.0 * cc);
  const double s2 = -1.0 / (2.0 * cc);
  const double s = std::sqrt(s2);
  const double v = std::exp(ca - cb * cb / (4.0 * cc)) *
                   std::sqrt(2.0 * kPi) * s;
  if (!(v > 0) || !isFinite(v) || !isFinite(mu)) return out;
  out.V = v;
  out.Rm = std::exp(mu);
  out.Sigma = std::exp(s);
  out.ok = true;
  out.method = "fit";
  return out;
}

CsMode analyze(const std::vector<double>& r, const std::vector<double>& f,
               const std::vector<double>* w, int n, ModesKind method) {
  CsMode out;
  out.V = out.Rm = out.Sigma = std::numeric_limits<double>::quiet_NaN();
  out.ok = false;
  out.method = "insufficient points";
  if (n < 3) return out;

  std::vector<double> fr(static_cast<std::size_t>(n), 0.0);
  std::vector<double> lnr(static_cast<std::size_t>(n), 0.0);
  for (int i = 0; i < n; ++i) {
    if (f[static_cast<std::size_t>(i)] > 0) fr[static_cast<std::size_t>(i)] = f[static_cast<std::size_t>(i)];
    lnr[static_cast<std::size_t>(i)] = std::log(r[static_cast<std::size_t>(i)]);
  }
  const double v = trapz(fr, lnr);
  if (!(v > 0) || !isFinite(v)) {
    out.method = "no positive volume";
    return out;
  }
  out.V = v;

  std::vector<int> pos;
  for (int i = 0; i < n; ++i)
    if (f[static_cast<std::size_t>(i)] > 0) pos.push_back(i);
  const int np = static_cast<int>(pos.size());
  if (np < 3) {
    out.method = "few points with F > 0";
    return out;
  }

  if (method != ModesKind::Stat) {
    std::vector<double> x(static_cast<std::size_t>(np)), y(static_cast<std::size_t>(np));
    std::vector<double> wsub(static_cast<std::size_t>(np), 0.0);
    for (int k = 0; k < np; ++k) {
      x[static_cast<std::size_t>(k)] = std::log(r[static_cast<std::size_t>(pos[static_cast<std::size_t>(k)])]);
      y[static_cast<std::size_t>(k)] = std::log(f[static_cast<std::size_t>(pos[static_cast<std::size_t>(k)])]);
      if (w) wsub[static_cast<std::size_t>(k)] = (*w)[static_cast<std::size_t>(pos[static_cast<std::size_t>(k)])];
    }
    const CsMode fit = fitLognormalLn(x, y, w ? &wsub : nullptr);
    if (fit.ok) {
      out.Rm = fit.Rm;
      out.Sigma = fit.Sigma;
      out.ok = true;
      out.method = "fit";
      return out;
    }
  }

  std::vector<double> xf(static_cast<std::size_t>(np)), yf(static_cast<std::size_t>(np));
  for (int k = 0; k < np; ++k) {
    xf[static_cast<std::size_t>(k)] = std::log(r[static_cast<std::size_t>(pos[static_cast<std::size_t>(k)])]);
    yf[static_cast<std::size_t>(k)] = f[static_cast<std::size_t>(pos[static_cast<std::size_t>(k)])];
  }
  double wsum = 0.0;
  for (int k = 0; k < np; ++k) wsum += yf[static_cast<std::size_t>(k)];
  double mu = 0.0;
  for (int k = 0; k < np; ++k) mu += yf[static_cast<std::size_t>(k)] * xf[static_cast<std::size_t>(k)];
  mu /= wsum;
  double s2 = 0.0;
  for (int k = 0; k < np; ++k) {
    const double d = xf[static_cast<std::size_t>(k)] - mu;
    s2 += yf[static_cast<std::size_t>(k)] * d * d;
  }
  s2 /= wsum;
  if (!(s2 > 0) || !isFinite(s2)) s2 = 0.0;
  out.Rm = std::exp(mu);
  out.Sigma = std::exp(std::sqrt(s2));
  out.ok = true;
  out.method = "moments";
  return out;
}

CsMode analyzeFiltered(const std::vector<double>& rGrid,
                       const std::vector<double>& f, const std::vector<double>* w,
                       int n, double lo, double hi, ModesKind method) {
  int cnt = 0;
  for (int i = 0; i < n; ++i)
    if (rGrid[static_cast<std::size_t>(i)] >= lo &&
        rGrid[static_cast<std::size_t>(i)] <= hi)
      ++cnt;
  std::vector<double> r(static_cast<std::size_t>(cnt)), fv(static_cast<std::size_t>(cnt));
  std::vector<double> wv(static_cast<std::size_t>(cnt), 0.0);
  int k = 0;
  for (int i = 0; i < n; ++i) {
    if (rGrid[static_cast<std::size_t>(i)] < lo || rGrid[static_cast<std::size_t>(i)] > hi)
      continue;
    r[static_cast<std::size_t>(k)] = rGrid[static_cast<std::size_t>(i)];
    fv[static_cast<std::size_t>(k)] = f[static_cast<std::size_t>(i)];
    if (w) wv[static_cast<std::size_t>(k)] = (*w)[static_cast<std::size_t>(i)];
    ++k;
  }
  return analyze(r, fv, w ? &wv : nullptr, cnt, method);
}

}  // namespace

Modes modeAnalysis(const std::vector<double>& rGrid,
                   const std::vector<double>& fAvg, double rSplit,
                   const std::vector<double>& w, ModesKind method) {
  Modes out;
  const int n = static_cast<int>(rGrid.size());
  std::vector<double> r, f;
  std::vector<double> wv;
  const bool hasW = !w.empty();
  for (int i = 0; i < n; ++i) {
    if (!isFinite(fAvg[static_cast<std::size_t>(i)])) continue;
    r.push_back(rGrid[static_cast<std::size_t>(i)]);
    f.push_back(fAvg[static_cast<std::size_t>(i)]);
    if (hasW) wv.push_back(w[static_cast<std::size_t>(i)]);
  }
  const int cnt = static_cast<int>(r.size());
  if (cnt < 4) {
    CsMode bad;
    bad.V = bad.Rm = bad.Sigma = std::numeric_limits<double>::quiet_NaN();
    bad.ok = false;
    bad.method = "insufficient points";
    out.fine = out.coarse = out.overall = bad;
    return out;
  }
  double r0 = r[0], r1 = r[0];
  for (int i = 1; i < cnt; ++i) {
    r0 = std::min(r0, r[static_cast<std::size_t>(i)]);
    r1 = std::max(r1, r[static_cast<std::size_t>(i)]);
  }
  const std::vector<double>* wp = hasW ? &wv : nullptr;
  out.fine = analyzeFiltered(r, f, wp, cnt, r0, rSplit, method);
  out.coarse = analyzeFiltered(r, f, wp, cnt, rSplit, r1, method);
  out.overall = analyzeFiltered(r, f, wp, cnt, r0, r1, method);
  return out;
}

}  // namespace csolve
