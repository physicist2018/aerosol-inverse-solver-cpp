// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Plain-text batch output writers (data layer): header files written once per
// run and per-altitude rows appended as the run progresses. Pure file I/O —
// no rendering — so the batch orchestration and any front-end share them.

#include <string>
#include <vector>

#include "args.hpp"
#include "batch.hpp"
#include "depol.hpp"
#include "mixture.hpp"
#include "profile.hpp"
#include "spectra.hpp"

namespace csolve {

void writeText(const std::string& path, const std::string& text);
void appendText(const std::string& path, const std::string& text);
std::string join(const std::vector<std::string>& v, const char* sep);

// Directory the batch run writes its files to.
std::string batchOutDir(const Args& a);

void writeBatchHeaders(const std::string& outDir, const BatchInput& b,
                       const DepolSet& ds, const std::vector<CommonWl>& common,
                       bool writeLidar, const MixtureData* mix);

double writeProfileFile(const std::string& outDir, double h, const BatchInput& b,
                        const std::vector<double>& g1, int rawCount,
                        const Profile& p, const std::vector<double>& calcWl,
                        const std::vector<double>& calcVals,
                        const std::vector<double>& measVals);

void writeSpectrumFile(const std::string& outDir, double h, const Spectra& sp);

}  // namespace csolve
