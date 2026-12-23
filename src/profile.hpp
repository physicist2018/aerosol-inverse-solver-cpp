// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

#include "args.hpp"
#include "basis.hpp"
#include "depol.hpp"
#include "inverse.hpp"
#include "kernels.hpp"
#include "spectra.hpp"
#include "stats.hpp"
#include "tables.hpp"

namespace csolve {

struct MixtureData;

struct Profile {
  int nr = 0;
  std::vector<double> rGrid;
  std::vector<double> nAvg;
  std::vector<double> nAvgRaw;
  std::vector<double> nLow;
  std::vector<double> nHigh;
  std::vector<double> vCum;
  std::vector<std::vector<double>> nBest;
  int nBestCount = 0;
  double mRe = 0.0, mIm = 0.0;
  std::vector<double> gFit;
  Moments moments;
  Modes modes;
  std::vector<double> count;
  std::vector<double> deltaL;
  std::vector<double> deltaLwl;
  std::optional<Spectra> spectra;

  bool sfracMix = false;
  double sfracNum = std::numeric_limits<double>::quiet_NaN();
  double sfracNumLow = std::numeric_limits<double>::quiet_NaN();
  double sfracNumHigh = std::numeric_limits<double>::quiet_NaN();
  double sfracVol = std::numeric_limits<double>::quiet_NaN();
  double sfracVolLow = std::numeric_limits<double>::quiet_NaN();
  double sfracVolHigh = std::numeric_limits<double>::quiet_NaN();
};

// Altitude-independent scratch reused across batch altitudes: the profile and
// quadrature grids plus the spectral interpolation cache. Built once per batch
// so the per-altitude profile finalization does not rebuild them.
struct ProfileScratch {
  int nrOut = 0;
  double rMin = 0.0, rMax = 0.0;
  std::vector<double> rGrid;
  std::vector<double> rq;
  std::vector<double> wq;
  SpectraColumnsCache spectra;
};

// (Re)builds the grids in `s` for (rMin, rMax); clears the spectral cache when
// the parameters change. No-op when called again with the same parameters.
void initProfileScratch(const Args& a, double rMin, double rMax,
                        ProfileScratch& s);

Profile profileFinalize(const Args& a, const std::vector<Channel>& ch,
                        const std::vector<KTable>& kts, const Solutions& sols,
                        const std::vector<Geom>& geom, double rMin, double rMax,
                        const std::vector<double>& g1,
                        const DepolSet* ds = nullptr,
                        TableRepository* src = nullptr,
                        const MixtureData* mix = nullptr,
                        const std::vector<double>* depWl = nullptr,
                        const std::vector<double>* depVal = nullptr,
                        Console* con = nullptr,
                        ProfileScratch* scratch = nullptr);

}  // namespace csolve
