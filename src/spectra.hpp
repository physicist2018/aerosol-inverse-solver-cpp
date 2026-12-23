// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "args.hpp"
#include "basis.hpp"
#include "console.hpp"
#include "depol.hpp"
#include "inverse.hpp"
#include "kernels.hpp"
#include "tables.hpp"

namespace csolve {

struct MixtureData;

struct WlPoint {
  double wlNm = 0.0;
  double value = std::numeric_limits<double>::quiet_NaN();
};

struct SpectrumSet {
  std::vector<std::vector<double>> curves;  // [solution][wavelength]
  std::vector<double> mean, low, high;
  std::vector<double> meanDist;
  std::vector<WlPoint> meas;
  std::vector<WlPoint> computed;
  std::string measName;

  [[nodiscard]] bool usable() const;
};

struct Spectra {
  std::vector<double> wlNm;
  std::optional<SpectrumSet> alpha, beta, lidar, delta;
  int g = 0;
};

struct SpectrumPanelRef {
  std::string suffix;
  std::string title;
  std::string ylabel;
  bool sciY = false;
  const SpectrumSet* set = nullptr;
};

// Cache of altitude-independent spectral cross-section columns evaluated on a
// fixed quadrature grid. Keyed by (table, wavelength); `nrq` guards against a
// grid resize. Shared across batch altitudes so each (table, wavelength)
// interpolation runs once per batch instead of once per altitude.
struct SpectraColumnsCache {
  struct Raw {
    std::vector<double> ext, back, s11, s22;
  };
  std::size_t nrq = 0;
  std::map<std::tuple<const Table*, long long>, Raw> cols;
};

std::vector<SpectrumPanelRef> spectrumPanels(const Spectra& sp);

// Table column with x clamped to the table range (warning once per table).
double spectrumColumn(const Table& t, const Spline& sp, double x, double wlUm,
                      Console* c);

std::optional<std::vector<double>> spectrumWavelengths(
    const Args& a, const std::vector<Channel>& ch,
    const std::vector<double>& depWl, const DepolSet* ds);

std::optional<Spectra> buildSpectra(const Args& a, const Solutions& sols,
                                    const std::vector<Geom>& geom,
                                    const std::vector<double>& rq,
                                    const std::vector<double>& wq,
                                    const DepolSet* ds, TableRepository& src,
                                    const std::vector<Channel>& ch,
                                    const std::vector<double>& g1,
                                    const std::vector<double>& depWl,
                                    const std::vector<double>& depVal,
                                    Console* con,
                                    SpectraColumnsCache* cache = nullptr);

std::optional<Spectra> buildSpectraMix(const Args& a, const Solutions& sols,
                                       const std::vector<Geom>& geom,
                                       const std::vector<double>& rq,
                                       const std::vector<double>& wq,
                                       const DepolSet* ds,
                                       const MixtureData* mix,
                                       const std::vector<Channel>& ch,
                                       const std::vector<double>& g1,
                                       const std::vector<double>& depWl,
                                       const std::vector<double>& depVal,
                                       Console* con,
                                       SpectraColumnsCache* cache = nullptr);

// Mean-spectrum ("hollow") points computed with the ensemble-averaged kernel.
struct SpectModel {
  const Table* sph = nullptr;
  const Table* non = nullptr;
  double sfrac = 0.0;
};

void applyMeanDistributionComputed(Spectra& sp, const Args& a,
                                   TableRepository* src, const MixtureData* mix,
                                   const std::vector<Channel>& ch,
                                   const std::vector<double>& depWl,
                                   const std::vector<double>& rq,
                                   const std::vector<double>& wq,
                                   const std::vector<double>& meanNq,
                                   const std::vector<SpectModel>& models,
                                   SpectraColumnsCache* cache = nullptr);

double volumeFraction(double p);

}  // namespace csolve
