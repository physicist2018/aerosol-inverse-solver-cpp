// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// CLI driver for the shared csolve_app layer. Every policy decision (SVG
// switching, batch output directory, validate/normalize) flows through
// csolve::app::prepareSingleRequest / prepareBatchArgs so the desktop and
// browser front-ends stay in lock-step with the CLI (plan §4.3 P3-7).
#include "run.hpp"

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "csolve/core/batch.hpp"
#include "csolve/app/batch_run.hpp"
#include "cli_args.hpp"
#include "csolve/core/console.hpp"
#include "csolve/app/export_service.hpp"
#include "csolve/data/json.hpp"
#include "csolve/app/policy.hpp"
#include "csolve/render/report.hpp"
#include "csolve/render/report_doc.hpp"
#include "csolve/core/service.hpp"

#ifndef CSOLVE_VERSION
#define CSOLVE_VERSION "1.0.0"
#endif

namespace csolve {

namespace {

void runSingle(const Args& a, Console& c, double tAll) {
  // prepareSingleRequest validates and normalises the argument set, mirroring
  // what the GUI/web parameters form does. Demo mode keeps the empty input
  // path; otherwise the caller has already parsed a.data via loadJsonInput.
  Args norm = a;
  std::vector<std::string> warnings;
  const bool demo = a.data.empty();
  csolve::MeasurementInput input;
  if (!demo) input = loadJsonInput(a.data);
  csolve::app::prepareSingleRequest(norm, input, demo, warnings);
  for (const std::string& w : warnings) c.warnf("{}\n", w);

  RunRequest req;
  req.args = norm;
  req.demo = demo;
  req.input = input;
  req.tables = defaultTableRepositoryFactory();

  const RunResult r = computeRun(req, c, nullptr, {}, consoleRunReporter());

  if (!norm.json.empty()) app::exportJson(r, norm, c);
  const std::vector<ReportFigure> figures = app::exportPlots(r, norm, c);
  c.phase("total", tAll);
  if (!norm.report.empty())
    app::exportReport(r, norm, c, figures, c.capturedOut(), c.capturedWarnings());
}

void runBatch(const Args& a, Console& c, double tAll) {
  // prepareBatchArgs drives the same SVG policy the desktop and web UIs use,
  // so the CLI no longer needs its own switch warnings. The helper also
  // resets `batchOutDir` from `outDir` (which is the right thing for the
  // GUI forms that only track `outDir`), but in the CLI `--batch-out-dir`
  // maps straight to `Args::batchOutDir`, so we restore it after the call.
  Args norm = a;
  const std::vector<std::string> warnings =
      csolve::app::prepareBatchArgs(norm, /*batchReport=*/false);
  for (const std::string& w : warnings) c.warnf("{}\n", w);
  norm.batchOutDir = a.batchOutDir;

  csolve::app::runBatch(norm, c);
  c.phase("total", tAll);
}

}  // namespace

int runMain(const std::vector<std::string>& argv) {
  try {
    Args a = parseArgs(argv);
    if (a.version) {
      std::cout << "aerosol-inverse-solver-cpp " << CSOLVE_VERSION << "\n";
      return 0;
    }
    if (a.help) {
      std::cout << usageText();
      return 0;
    }
    const bool timing = std::getenv("CSOLVE_TIME") != nullptr;
    std::ostringstream capOut, capErr;
    const bool capture = !a.report.empty();
    Console c(std::cout, std::cerr, timing, capture ? &capOut : nullptr,
              capture ? &capErr : nullptr);
    const double tAll = nowSec();
    if (!a.batch.empty()) {
      runBatch(a, c, tAll);
    } else {
      runSingle(a, c, tAll);
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "ошибка: " << e.what() << "\n";
    return 1;
  }
}

}  // namespace csolve
