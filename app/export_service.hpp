// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Export operations shared by every front-end. The desktop app and the
// browser clients used to duplicate this logic (result JSON, plots, single
// report, batch report); both call these helpers now. The functions capture
// the solver console output into `outcome.out`/`outcome.err` instead of
// printing it, so the caller decides how it reaches the run log.

#include <string>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/core/batch.hpp"
#include "csolve/render/report_doc.hpp"
#include "csolve/core/service.hpp"

namespace csolve::app {

struct ExportOutcome {
  std::string out;  // captured console output (normal stream)
  std::string err;  // captured console output (warning stream)
  std::vector<ReportFigure> figures;
  std::vector<std::string> files;
  bool saved = false;
};

// Single-run export primitives shared by every front-end. They write files and
// print the same progress lines on `c` that the CLI has always produced.
// `exportPlots` returns the figures it produced so a report can embed them.
void exportJson(const RunResult& r, const Args& a, Console& c);
std::vector<ReportFigure> exportPlots(const RunResult& r, const Args& a,
                                      Console& c);
void exportReport(const RunResult& r, const Args& a, Console& c,
                  const std::vector<ReportFigure>& figures,
                  const std::string& consoleOut, const std::string& warnings);

// Writes `result.json` for a finished single run (same content the CLI
// writes). Throws on I/O errors.
void exportResultJson(const RunResult& r, const Args& args,
                      const std::string& path, ExportOutcome& outcome);

// Writes the result plots to `path` (SVG, like the native backend always
// does). `outcome.saved` reports whether the file exists afterwards and
// `outcome.figures` lists everything produced.
void exportResultPlots(const RunResult& r, Args args, const std::string& path,
                       ExportOutcome& outcome);

// Writes the single-run report to `path`, reusing `savedFigures` (the plots
// written by autoSaveSingle) when they still exist on disk and regenerating
// them next to the report otherwise. `logText`/`warnText` are the run log
// snippets embedded in the document.
void exportResultReport(const RunResult& r, Args args, const std::string& path,
                        const std::vector<ReportFigure>& savedFigures,
                        const std::string& logText,
                        const std::string& warnText, ExportOutcome& outcome);

// Writes the batch `.docx`/`.odt` report built by the batch run; falls back
// to `logText`/`warnText` when the run captured no report text. Throws when
// the batch result carries no report.
void exportBatchReportDoc(const BatchResult& b, const std::string& path,
                          const std::string& logText,
                          const std::string& warnText, ExportOutcome& outcome);

}  // namespace csolve::app