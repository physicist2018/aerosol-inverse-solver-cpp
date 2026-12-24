// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// GUI-agnostic orchestration shared by every front-end (CLI adapters, the
// desktop Dear ImGui app and the browser/WebView clients). These helpers hold
// the "policy" that used to live inside gui::App: argument normalisation
// performed by the parameters form, batch output preparation, automatic
// result saving and the batch report writer. All front-ends call exactly
// these functions so they stay in lock-step.

#include <string>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/core/batch.hpp"
#include "csolve/core/console.hpp"
#include "csolve/data/json.hpp"
#include "csolve/render/report_doc.hpp"
#include "csolve/core/service.hpp"

namespace csolve::app {

// Idempotent normalisation applied to a validated argument set:
//   * monotone inversion always solves with non-negativity;
//   * an enabled sphere fraction without a finite value defaults to 0.5
//     (mirrors the parameters form).
void normalizeArgs(Args& a);

// The single documented run policy of the UI front-ends, in order:
//   1. normalizeArgs() — mirrors what both parameters forms already do;
//   2. validateArgs() — remaining invalid options throw exactly as before;
//   3. the mixture + external-tables check.
// Warnings collected along the way are appended to `warnings`; they are
// filled before any throw so a caller can log them either way. (CLI parsing
// keeps its historical validate-only order inside parseArgs(); for its
// inputs the two orders are equivalent.)
void validateAndNormalize(Args& a, std::vector<std::string>& warnings);

// Single-run request: validateAndNormalize() plus the "measured channels"
// check (skipped in demo mode). Throws std::runtime_error with the exact
// messages the GUI and web front-ends have always shown.
void prepareSingleRequest(Args& a, const MeasurementInput& input, bool demo,
                          std::vector<std::string>& warnings);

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