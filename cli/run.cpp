// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "run.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "batch.hpp"
#include "batch_run.hpp"
#include "cli_args.hpp"
#include "console.hpp"
#include "export_service.hpp"
#include "json.hpp"
#include "report.hpp"
#include "report_doc.hpp"
#include "service.hpp"
#include "strutil.hpp"

#ifndef CSOLVE_VERSION
#define CSOLVE_VERSION "1.0.0"
#endif

namespace csolve {

namespace {

void run(const Args& a, Console& c, double tAll) {
  if (!a.batch.empty()) {
    app::runBatch(a, c);
    c.phase("total", tAll);
    return;
  }

  RunRequest req;
  req.args = a;
  req.demo = a.data.empty();
  req.tables = defaultTableRepositoryFactory();
  if (!req.demo) req.input = loadJsonInput(a.data);

  const RunResult r = computeRun(req, c, nullptr, {}, consoleRunReporter());

  if (!a.json.empty()) app::exportJson(r, a, c);
  const std::vector<ReportFigure> figures = app::exportPlots(r, a, c);
  c.phase("total", tAll);
  if (!a.report.empty())
    app::exportReport(r, a, c, figures, c.capturedOut(), c.capturedWarnings());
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
    // The native backend renders SVG only; any other plot format switches to
    // svg (including the default output extension).
    if (!a.noPlot && a.plotFormat != "svg") {
      c.warnf("[warning] the plot format switched from {} to svg\n",
              a.plotFormat.c_str());
      a.plotFormat = "svg";
      if (!a.out.empty()) {
        std::filesystem::path outPath(a.out);
        if (strutil::lower(outPath.extension().string()) != ".svg") {
          outPath.replace_extension(".svg");
          c.warnf("[warning] plot output renamed to {}\n",
                  outPath.string().c_str());
          a.out = outPath.string();
        }
      }
    }
    if (!a.report.empty() && !a.noPlot) {
      if (a.plotFormat != "svg") {
        c.warnf("[warning] --report: plot format switched from {} to svg\n",
                a.plotFormat.c_str());
        a.plotFormat = "svg";
      }
      if (!a.out.empty()) {
        std::filesystem::path outPath(a.out);
        if (strutil::lower(outPath.extension().string()) != ".svg") {
          outPath.replace_extension(".svg");
          c.warnf("[warning] --report: plot output renamed to {}\n",
                  outPath.string().c_str());
          a.out = outPath.string();
        }
      }
    }
    const double tAll = nowSec();
    run(a, c, tAll);
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}

}  // namespace csolve
