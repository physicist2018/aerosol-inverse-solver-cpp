// SPDX-License-Identifier: GPL-3.0-or-later
#include "export_service.hpp"

#include <filesystem>
#include <sstream>
#include <system_error>
#include <utility>

#include "console.hpp"
#include "platform_paths.hpp"
#include "plot.hpp"
#include "policy.hpp"

namespace fs = std::filesystem;

namespace csolve::app {

void exportResultJson(const RunResult& r, const Args& args,
                      const std::string& path, ExportOutcome& outcome) {
  std::ostringstream out, err;
  Console con(out, err, false);
  writeJsonResult(path, r.sols, r.profile, r.channels, r.g1, r.nonType,
                  args.sphereFracSet);
  outcome.out = out.str();
  outcome.err = err.str();
}

void exportResultPlots(const RunResult& r, Args args, const std::string& path,
                       ExportOutcome& outcome) {
  std::ostringstream out, err;
  Console con(out, err, false);
  args.noPlot = false;
  args.outDir.clear();
  args.out = path;
  args.plotFormat = "svg";
  args.report.clear();
  outcome.figures = exportPlots(r, args, con);
  std::error_code ec;
  outcome.saved = fs::exists(pathFromUtf8(path), ec);
  outcome.out = out.str();
  outcome.err = err.str();
}

void exportResultReport(const RunResult& r, Args args, const std::string& path,
                        const std::vector<ReportFigure>& savedFigures,
                        const std::string& logText, const std::string& warnText,
                        ExportOutcome& outcome) {
  std::ostringstream out, err;
  Console con(out, err, false);
  args.noPlot = false;
  args.report = path;
  args.out.clear();
  args.plotFormat = "svg";
  args.outDir.clear();

  // Prefer the plots already written to disk after the run (autoSaveSingle);
  // regenerate them next to the report only when they are missing.
  std::vector<ReportFigure> figures;
  bool reuse = !savedFigures.empty();
  std::error_code fec;
  for (const ReportFigure& f : savedFigures)
    if (!fs::exists(pathFromUtf8(f.path), fec)) {
      reuse = false;
      break;
    }
  if (reuse) {
    figures = savedFigures;
  } else {
    const fs::path parent = pathFromUtf8(path).parent_path();
    args.out = pathToUtf8(parent.empty() ? fs::path("csolve_result.svg")
                                         : parent / "csolve_result.svg");
    figures = exportPlots(r, args, con);
  }

  // Warnings produced while preparing the figures belong in the report's
  // warning section (this is what the desktop export has always done).
  std::string warnings = warnText;
  const std::string prepErr = err.str();
  if (!prepErr.empty()) {
    warnings += prepErr;
    if (warnings.back() != '\n') warnings += '\n';
  }

  exportReport(r, args, con, figures, logText, warnings);
  outcome.figures = figures;
  outcome.out = out.str();
  outcome.err = err.str();
}

void exportBatchReportDoc(const BatchResult& b, const std::string& path,
                          const std::string& logText,
                          const std::string& warnText, ExportOutcome& outcome) {
  std::ostringstream out, err;
  Console con(out, err, false);
  writeBatchReport(b, path, logText, warnText, con);
  outcome.out = out.str();
  outcome.err = err.str();
}

}  // namespace csolve::app