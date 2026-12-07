// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Internal declarations shared by the batch-processing translation units. The
// public API stays in batch.hpp; everything here is implementation detail used
// by runBatch and the split-out .cpp files.

#include <string>
#include <vector>

#include "batch.hpp"
#include "common.hpp"
#include "depol.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "mixture.hpp"
#include "profile.hpp"
#include "report_doc.hpp"

namespace csolve {

// Per-altitude result columns accumulated while writing the output files and
// mirrored into BatchResult by runBatch.
struct Metrics {
  std::vector<double> err, V, Vc, Vf, rmf, rmc, rmo, reff, Nc, sgf, sgc, sgo,
      mRe, mIm;
  std::vector<double> S;  // nl * nAlt
  std::vector<std::vector<double>> dpol, dpolMeas;
  std::vector<double> dpolWl, dpolMeasWl;
  std::vector<double> sfNumMean, sfNumLow, sfNumHigh, sfVolMean, sfVolLow,
      sfVolHigh;
  int nAlt = 0, nl = 0;
};

Metrics newMetrics(const BatchInput& b, const DepolSet& ds, int nl,
                   const MixtureData* mix);

std::string batchOutDir(const Args& a);

void writeBatchHeaders(const std::string& outDir, const BatchInput& b,
                       const DepolSet& ds, const std::vector<CommonWl>& common,
                       bool writeLidar, const MixtureData* mix);

void emitProfile(const Args& a, const std::string& outDir, double h,
                 const BatchInput& b, const std::vector<Channel>& solveCh,
                 const std::vector<double>& g1, const Solutions& sols,
                 const std::vector<KTable>& kts,
                 const std::vector<double>& mre,
                 const std::vector<double>& mim,
                 const std::vector<Geom>& geom, double r0Min, double r1Max,
                 const std::vector<CommonWl>& common, int nl, bool writeLidar,
                 Metrics& met, int hi, const DepolSet& ds, TableSource& src,
                 const MixtureData* mix,
                 std::vector<ReportFigure>* reportFigures, BatchResult* out,
                 Console& c, ProfileScratch* scratch);

bool anyFinite(const std::vector<std::vector<double>>& vals);

std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const Metrics& met);

void applyLidarConstraint(const Args& a, std::vector<Solutions>& per,
                          const std::vector<double>& alt, int nl, double w,
                          int maxIter,
                          const std::vector<std::vector<double>>& ratios,
                          const std::vector<std::vector<double>>& pen);

}  // namespace csolve
