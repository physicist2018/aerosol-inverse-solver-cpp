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

}  // namespace csolve
