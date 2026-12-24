// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Curated, Plotly-ready views of a run/batch result. These mirror what the
// desktop ImPlot code in gui/plot_views.cpp draws, but return JSON instead of
// drawing. Heavy internal data (design matrices, per-solution spectra) stays on
// the server; the browser only receives what a chart/table needs.

#include "csolve/core/batch.hpp"
#include "json_value.hpp"
#include "csolve/core/service.hpp"

namespace webui {

Json distributionJson(const csolve::RunResult& r, bool logY, bool showBest,
                      int maxBest);
Json coefficientsJson(const csolve::RunResult& r, bool logY);
Json momentsJson(const csolve::RunResult& r);
Json depolJson(const csolve::RunResult& r);
Json spectraJson(const csolve::RunResult& r);

Json ensembleJson(const csolve::RunResult& r);
Json ensembleCurveJson(const csolve::RunResult& r, int index);
Json diagnosticsModelsJson(const csolve::RunResult& r);
Json diagnosticsJson(const csolve::RunResult& r, int m, bool showCond);

Json batchTableJson(const csolve::BatchResult& b);
Json batchAltitudeJson(const csolve::BatchResult& b, int index, bool distLogY,
                       bool coefLogY, bool showBest, int maxBest);
Json batchSummaryJson(const csolve::BatchResult& b);

}  // namespace webui
