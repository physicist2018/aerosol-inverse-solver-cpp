// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// GUI-agnostic orchestration shared by the desktop (Dear ImGui) and web
// front-ends. These helpers hold the "policy" that used to live inside
// gui::App: argument normalisation performed by the parameters form, batch
// output preparation, automatic result saving and the batch report writer.
// Both front-ends call exactly these functions so they stay in lock-step.

#include <string>
#include <vector>

#include "args.hpp"
#include "batch.hpp"
#include "console.hpp"
#include "report_doc.hpp"
#include "service.hpp"

namespace csolve::app {

// Idempotent normalisation applied before any run:
//   * monotone inversion always solves with non-negativity;
//   * an enabled sphere fraction without a finite value defaults to 0.5
//     (mirrors the parameters form).
void normalizeArgs(Args& a);

// Batch run preparation. Normalises the arguments, forces SVG when the
// internal backend or a report is used, resolves `batchOutDir` (current
// directory when `outDir` is empty) and clears a stale `report` path.
// Returns human-readable warnings to append to the log.
std::vector<std::string> prepareBatchArgs(Args& a, bool batchReport);

// Saves `result.json` and the plots (SVG when the internal backend is used) to
// the output directory exactly like the desktop app does after a single run.
// `figures` receives the produced figures with absolute paths so a later
// report can embed them. Returns the normalised arguments actually used.
Args autoSaveSingle(const RunResult& r, Args a, std::vector<ReportFigure>& figures,
                    Console& con);

// Writes a batch `.docx`/`.odt` report from an in-memory batch result. Falls
// back to `fallbackText` / `fallbackWarn` when the captured report text is
// empty (runs started before capture was enabled). Throws when the result has
// no report.
void writeBatchReport(const BatchResult& b, const std::string& path,
                      const std::string& fallbackText,
                      const std::string& fallbackWarn, Console& con);

}  // namespace csolve::app
