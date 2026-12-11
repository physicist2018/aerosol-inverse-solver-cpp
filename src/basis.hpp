// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <utility>
#include <vector>

#include "types.hpp"

namespace csolve {

std::pair<std::vector<double>, std::vector<double>> glNodesWeights(int order);

int findSpan(const std::vector<double>& knots, int nbf, int p, double u);
std::vector<double> bsplineValues(const std::vector<double>& knots, int p,
                                  double t);
// Non-allocating sibling of bsplineValues: writes the p+1 non-zero B-spline
// values at t into N[0..p] (N must hold at least p+1 entries; 17 is safe) and
// returns the knot span, so the values belong to basis indices
// [span - p, span]. Returns -1 when there are no basis functions.
int bsplineLocalSpan(const std::vector<double>& knots, int p, double t,
                     double* N);
std::vector<double> localBasis(const std::vector<double>& knots, int q,
                               double u, int i0, int m);
std::vector<double> localDeriv(const std::vector<double>& knots, int p,
                               int deriv, double u, int i0, int m);
// Returns the p+1 local derivative values and the knot span index.
std::pair<std::vector<double>, int> bsplineDerivWindow(
    const std::vector<double>& knots, int p, int deriv, double t);

// Composite Gauss-Legendre quadrature over the given breakpoints, splitting so
// that every sub-interval is at most maxLogSpan wide in ln r.
std::pair<std::vector<double>, std::vector<double>> quadratureGrid(
    const std::vector<double>& breaks, int order, double maxLogSpan);

// Basis, quadrature and window geometry for [r0, r1].
struct Geom {
  BasisKind kind = BasisKind::Spline;
  int degree = 0;
  int nBasis = 0;
  int nUnknown = 0;
  bool interiorOnly = false;
  double r0 = 0.0, r1 = 0.0;
  std::vector<double> knots;
  std::vector<double> nodes;
  std::vector<double> weights;
  std::vector<double> values;  // nNodes x nUnknown (Spline only)
  std::vector<double> binEdges;
  std::vector<double> invBinW;
  std::vector<int> nodeBin;

  [[nodiscard]] int nNodes() const { return static_cast<int>(nodes.size()); }
};

Geom geomBuild(double r0, double r1, int degree, int nBasis, bool interiorOnly,
               int order, double maxLogSpan);
Geom geomBuildBins(double r0, double r1, int bins, int order, double maxLogSpan);

int binIndexAt(const std::vector<double>& edges, double r);

}  // namespace csolve
