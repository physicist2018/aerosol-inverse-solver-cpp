// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "basis.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "common.hpp"

namespace csolve {

std::pair<std::vector<double>, std::vector<double>> glNodesWeights(int order) {
  std::vector<double> x(static_cast<std::size_t>(std::max(order, 0)), 0.0);
  std::vector<double> w(x.size(), 0.0);
  const int n = order;
  if (n <= 0) return {x, w};
  for (int i = 0; i < n; ++i) {
    double z = std::cos(kPi * (static_cast<double>(i) + 0.75) /
                        (static_cast<double>(n) + 0.5));
    for (int it = 0; it < 100; ++it) {
      double p1 = 1.0, p2 = 0.0;
      for (int j = 1; j <= n; ++j) {
        const double p3 = p2;
        p2 = p1;
        p1 = ((2.0 * j - 1.0) * z * p2 - (j - 1.0) * p3) / j;
      }
      const double pp = n * (z * p1 - p2) / (z * z - 1.0);
      const double z1 = z;
      z = z1 - p1 / pp;
      if (std::abs(z - z1) <= 1e-16) break;
    }
    double p1 = 1.0, p2 = 0.0;
    for (int j = 1; j <= n; ++j) {
      const double p3 = p2;
      p2 = p1;
      p1 = ((2.0 * j - 1.0) * z * p2 - (j - 1.0) * p3) / j;
    }
    const double pp = n * (z * p1 - p2) / (z * z - 1.0);
    x[static_cast<std::size_t>(n - 1 - i)] = z;
    w[static_cast<std::size_t>(n - 1 - i)] = 2.0 / ((1.0 - z * z) * pp * pp);
  }
  return {x, w};
}

int findSpan(const std::vector<double>& knots, int nbf, int p, double u) {
  const int n = nbf - 1;
  if (u <= knots[static_cast<std::size_t>(p)]) return p;
  if (u >= knots[static_cast<std::size_t>(n + 1)]) return n;
  int low = p, high = n + 1;
  int mid = (low + high) / 2;
  while (u < knots[static_cast<std::size_t>(mid)] ||
         u >= knots[static_cast<std::size_t>(mid + 1)]) {
    if (u < knots[static_cast<std::size_t>(mid)])
      high = mid;
    else
      low = mid;
    mid = (low + high) / 2;
  }
  return mid;
}

int bsplineLocalSpan(const std::vector<double>& knots, int p, double t,
                     double* N) {
  const int nbf = static_cast<int>(knots.size()) - p - 1;
  if (nbf <= 0) return -1;
  if (p + 1 > 16) throw std::runtime_error("B-spline degree too large");
  double u = t;
  if (u >= knots[static_cast<std::size_t>(nbf)])
    u = std::nextafter(knots[static_cast<std::size_t>(nbf)],
                       -std::numeric_limits<double>::infinity());
  if (u < knots[static_cast<std::size_t>(p)]) u = knots[static_cast<std::size_t>(p)];
  const int span = findSpan(knots, nbf, p, u);

  double left[17] = {0.0};
  double right[17] = {0.0};
  N[0] = 1.0;
  for (int j = 1; j <= p; ++j) {
    left[j] = u - knots[static_cast<std::size_t>(span + 1 - j)];
    right[j] = knots[static_cast<std::size_t>(span + j)] - u;
    double saved = 0.0;
    for (int r = 0; r < j; ++r) {
      const double denom = right[r + 1] + left[j - r];
      double temp = 0.0;
      if (denom != 0.0) temp = N[r] / denom;
      N[r] = saved + right[r + 1] * temp;
      saved = left[j - r] * temp;
    }
    N[j] = saved;
  }
  return span;
}

std::vector<double> bsplineValues(const std::vector<double>& knots, int p,
                                  double t) {
  const int nbf = static_cast<int>(knots.size()) - p - 1;
  if (nbf <= 0) return {};
  std::vector<double> out(static_cast<std::size_t>(nbf), 0.0);
  double N[17] = {0.0};
  const int span = bsplineLocalSpan(knots, p, t, N);
  for (int j = 0; j <= p; ++j) {
    const int idx = span - p + j;
    if (idx >= 0 && idx < nbf) out[static_cast<std::size_t>(idx)] = N[j];
  }
  return out;
}

std::vector<double> localBasis(const std::vector<double>& knots, int q,
                               double u, int i0, int m) {
  std::vector<double> out(static_cast<std::size_t>(m), 0.0);
  const int nbfq = static_cast<int>(knots.size()) - q - 1;
  double uu = u;
  if (uu >= knots[static_cast<std::size_t>(nbfq)])
    uu = std::nextafter(knots[static_cast<std::size_t>(nbfq)],
                        -std::numeric_limits<double>::infinity());
  if (uu < knots[static_cast<std::size_t>(q)]) uu = knots[static_cast<std::size_t>(q)];
  const int sq = findSpan(knots, nbfq, q, uu);

  double N[17] = {0.0};
  double left[17] = {0.0};
  double right[17] = {0.0};
  N[0] = 1.0;
  for (int j = 1; j <= q; ++j) {
    left[j] = uu - knots[static_cast<std::size_t>(sq + 1 - j)];
    right[j] = knots[static_cast<std::size_t>(sq + j)] - uu;
    double saved = 0.0;
    for (int r = 0; r < j; ++r) {
      const double denom = right[r + 1] + left[j - r];
      double temp = 0.0;
      if (denom != 0.0) temp = N[r] / denom;
      N[r] = saved + right[r + 1] * temp;
      saved = left[j - r] * temp;
    }
    N[j] = saved;
  }
  for (int j = 0; j <= q; ++j) {
    const int idx = sq - q + j;
    if (idx >= i0 && idx < i0 + m)
      out[static_cast<std::size_t>(idx - i0)] = N[j];
  }
  return out;
}

std::vector<double> localDeriv(const std::vector<double>& knots, int p,
                               int deriv, double u, int i0, int m) {
  if (deriv <= 0) return localBasis(knots, p, u, i0, m);
  std::vector<double> out(static_cast<std::size_t>(m), 0.0);
  if (deriv > p) return out;
  const std::vector<double> v = localDeriv(knots, p - 1, deriv - 1, u, i0, m + 1);
  for (int k = 0; k < m; ++k) {
    const int i = i0 + k;
    const double den1 = knots[static_cast<std::size_t>(i + p)] -
                        knots[static_cast<std::size_t>(i)];
    const double den2 = knots[static_cast<std::size_t>(i + p + 1)] -
                        knots[static_cast<std::size_t>(i + 1)];
    double d1 = 0.0, d2 = 0.0;
    if (den1 > 0) d1 = v[static_cast<std::size_t>(k)] / den1;
    if (den2 > 0) d2 = v[static_cast<std::size_t>(k + 1)] / den2;
    out[static_cast<std::size_t>(k)] = static_cast<double>(p) * (d1 - d2);
  }
  return out;
}

std::pair<std::vector<double>, int> bsplineDerivWindow(
    const std::vector<double>& knots, int p, int deriv, double t) {
  const int nbf = static_cast<int>(knots.size()) - p - 1;
  double u = t;
  if (u >= knots[static_cast<std::size_t>(nbf)])
    u = std::nextafter(knots[static_cast<std::size_t>(nbf)],
                       -std::numeric_limits<double>::infinity());
  if (u < knots[static_cast<std::size_t>(p)]) u = knots[static_cast<std::size_t>(p)];
  const int s = findSpan(knots, nbf, p, u);
  return {localDeriv(knots, p, deriv, u, s - p, p + 1), s};
}

std::pair<std::vector<double>, std::vector<double>> quadratureGrid(
    const std::vector<double>& breaks, int order, double maxLogSpan) {
  std::vector<double> nodes, weights;
  const auto [gx, gw] = glNodesWeights(order);
  for (std::size_t i = 0; i + 1 < breaks.size(); ++i) {
    const double a = breaks[i], b = breaks[i + 1];
    if (!(b > a)) continue;
    int nSeg = static_cast<int>(std::ceil(std::log(b / a) / maxLogSpan));
    if (nSeg < 1) nSeg = 1;
    const std::vector<double> bounds = linspace(std::log(a), std::log(b), nSeg + 1);
    for (int k = 0; k < nSeg; ++k) {
      const double aa = std::exp(bounds[static_cast<std::size_t>(k)]);
      const double bb = std::exp(bounds[static_cast<std::size_t>(k + 1)]);
      const double mid = 0.5 * (bb + aa);
      const double half = 0.5 * (bb - aa);
      for (int q = 0; q < order; ++q) {
        nodes.push_back(half * gx[static_cast<std::size_t>(q)] + mid);
        weights.push_back(half * gw[static_cast<std::size_t>(q)]);
      }
    }
  }
  return {nodes, weights};
}

Geom geomBuild(double r0, double r1, int degree, int nBasis, bool interiorOnly,
               int order, double maxLogSpan) {
  const int pInternal = nBasis - degree - 1;
  if (pInternal < 0)
    throw std::runtime_error("expected n_basis >= degree + 1");
  if (interiorOnly && nBasis < 3)
    throw std::runtime_error(
        "boundary conditions n(r0)=n(r1)=0 require n_basis >= 3");

  const int nk = nBasis + degree + 1;
  std::vector<double> knots(static_cast<std::size_t>(nk), 0.0);
  for (int i = 0; i <= degree; ++i) {
    knots[static_cast<std::size_t>(i)] = r0;
    knots[static_cast<std::size_t>(nk - 1 - i)] = r1;
  }
  if (pInternal > 0) {
    const std::vector<double> inter = geomspace(r0, r1, pInternal + 2);
    for (int i = 0; i < pInternal; ++i)
      knots[static_cast<std::size_t>(degree + 1 + i)] = inter[static_cast<std::size_t>(i + 1)];
  }

  std::vector<double> breaks;
  breaks.reserve(static_cast<std::size_t>(nk));
  for (int i = 0; i < nk; ++i)
    if (breaks.empty() || knots[static_cast<std::size_t>(i)] != breaks.back())
      breaks.push_back(knots[static_cast<std::size_t>(i)]);

  auto [nodes, weights] = quadratureGrid(breaks, order, maxLogSpan);

  int nu = nBasis;
  if (interiorOnly) nu -= 2;
  std::vector<double> values(static_cast<std::size_t>(nodes.size() * nu), 0.0);
  const int off = interiorOnly ? 1 : 0;
  for (std::size_t q = 0; q < nodes.size(); ++q) {
    const std::vector<double> full = bsplineValues(knots, degree, nodes[q]);
    for (int i = 0; i < nu; ++i)
      values[q * static_cast<std::size_t>(nu) + static_cast<std::size_t>(i)] =
          full[static_cast<std::size_t>(off + i)];
  }

  Geom g;
  g.kind = BasisKind::Spline;
  g.degree = degree;
  g.nBasis = nBasis;
  g.nUnknown = nu;
  g.interiorOnly = interiorOnly;
  g.r0 = r0;
  g.r1 = r1;
  g.knots = std::move(knots);
  g.nodes = std::move(nodes);
  g.weights = std::move(weights);
  g.values = std::move(values);
  return g;
}

Geom geomBuildBins(double r0, double r1, int bins, int order,
                   double maxLogSpan) {
  if (bins < 1)
    throw std::runtime_error(
        "the monotone method needs at least one bin (--v-bins >= 1)");
  if (!(r1 > r0) || !(r0 > 0))
    throw std::runtime_error("invalid window for the monotone method");
  Geom g;
  g.kind = BasisKind::Bins;
  g.r0 = r0;
  g.r1 = r1;
  g.nBasis = bins;
  g.nUnknown = bins;
  g.binEdges = geomspace(r0, r1, bins + 1);
  g.invBinW.assign(static_cast<std::size_t>(bins), 0.0);
  for (int k = 0; k < bins; ++k) {
    const double dln = std::log(g.binEdges[static_cast<std::size_t>(k + 1)] /
                                g.binEdges[static_cast<std::size_t>(k)]);
    if (!(dln > 0) || !isFinite(dln))
      throw std::runtime_error("degenerate size bin");
    g.invBinW[static_cast<std::size_t>(k)] = 1.0 / dln;
  }
  for (int k = 0; k < bins; ++k) {
    auto [nodes, weights] = quadratureGrid(
        {g.binEdges[static_cast<std::size_t>(k)],
         g.binEdges[static_cast<std::size_t>(k + 1)]},
        order, maxLogSpan);
    for (std::size_t q = 0; q < nodes.size(); ++q) {
      g.nodes.push_back(nodes[q]);
      g.weights.push_back(weights[q]);
      g.nodeBin.push_back(k);
    }
  }
  return g;
}

int binIndexAt(const std::vector<double>& edges, double r) {
  const int n = static_cast<int>(edges.size());
  if (n < 2 || r < edges[0] || r > edges[static_cast<std::size_t>(n - 1)]) return -1;
  return findInterval(edges, r);
}

}  // namespace csolve
