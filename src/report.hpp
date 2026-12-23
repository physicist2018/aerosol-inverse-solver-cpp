// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "profile.hpp"
#include "run_reporter.hpp"

namespace csolve {

void reportCondition(const Design& d, const Console& c);
void reportEnsembleSize(const Args& a, int nTot, const Console& c);
void reportSummary(const Args& a, const Solutions& sols,
                   const std::vector<double>& g1,
                   const std::vector<Channel>& ch, const Profile& p,
                   const Console& c);
void reportCumulativeVolume(const std::vector<double>& vCum,
                            const std::vector<double>& rGrid, bool monotone,
                            const Console& c);
void reportMoments(const Moments& m, const Console& c);
void reportModes(const Modes& m, double rSplit, ModesKind method,
                 const Console& c);
void reportDepolarization(const Profile& p, const Console& c);

// RunReporter wired to the console report functions above: passing it to
// computeRun() restores the classic console report at every report point.
RunReporter consoleRunReporter();

}  // namespace csolve
