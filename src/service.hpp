// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "kernels.hpp"
#include "measurement.hpp"
#include "profile.hpp"
#include "progress.hpp"
#include "run_reporter.hpp"
#include "tables.hpp"

namespace csolve {

// Forward model: synthetic coefficients for a size distribution dV/dlnr,
// integrated with the same kernels/quadrature as the inversion design.
std::vector<double> forwardMeasurements(const KTable& kt,
                                        const std::vector<double>& rRange,
                                        int order, double span,
                                        const std::function<double(double)>& dVdlnr);

// Input for a single (non-batch) run. `input` is ignored in demo mode, where
// synthetic channels/coefficients are generated from args.
struct RunRequest {
  Args args;
  MeasurementInput input;
  bool demo = false;
  // Table repository factory (files / embedded tables). Must be set by the
  // caller; computeRun fails fast when it is null.
  std::shared_ptr<TableRepositoryFactory> tables;
};

// Everything the GUI needs to display and export a single run. Only the
// geometry / ensemble counts of the design are kept around once the heavy
// matrices are released; see DesignSummary in design.hpp.
struct RunResult {
  Solutions sols;
  Profile profile;
  DesignSummary designSummary;
  std::vector<Channel> channels;
  std::vector<double> g1;
  std::vector<double> nTrue;  // demo truth, empty for measured input
  std::vector<double> depWl;
  std::vector<double> depVal;
  bool demo = false;
  std::string nonType;
  double r1MaxEff = 0.0;
  double tPrepare = 0.0, tDesign = 0.0, tScan = 0.0, tOutput = 0.0;
};

// Runs the inversion pipeline without writing files. Throws on invalid input;
// throws RunCancelled when `cancel` is triggered. `rep` receives the
// intermediate results at the historical report points; pass
// consoleRunReporter() to restore the classic console report.
RunResult computeRun(const RunRequest& req, Console& con,
                     const CancelToken* cancel = nullptr,
                     const ProgressFn& progress = {},
                     const RunReporter& rep = {});

}  // namespace csolve
