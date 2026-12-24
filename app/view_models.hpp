// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Curated view models shared by every front-end (the desktop ImPlot code in
// gui/plot_views.cpp, the JSON view in webui/view_model.cpp and the SVG
// renderer used by the report). The data lives as plain vectors already
// scaled and masked to "ready-to-render" units (µm³/cm³ for distributions,
// non-positive/non-finite replaced by NaN for log axes); each front-end
// keeps only its rendering / serialisation step. plan §3.6 / §4.3 P3-3.

#include <string>
#include <vector>

#include "csolve/core/batch.hpp"
#include "csolve/core/inverse.hpp"
#include "csolve/core/service.hpp"

namespace csolve::app::view {

// Unit / masking primitives. Per-cm³ mirrors the existing web "perCm3"
// conversion in webui/view_model.cpp; maskNonPositive replaces values that
// would otherwise drop out of a log axis with NaN.
std::vector<double> toCm3(const std::vector<double>& v);
std::vector<double> maskNonPositive(const std::vector<double>& v);
bool anyFinite(const std::vector<double>& v);
bool anyFinite(const std::vector<std::vector<double>>& v);

// Channel labels for the batch coefficients plot; identical to the copies
// formerly in gui/plot_views.cpp and webui/view_model.cpp.
std::vector<std::string> batchChannelLabels(const csolve::BatchResult& b);

// Distribution view: rGrid, mean/low/high and the optional best-curve set are
// pre-scaled to µm³/cm³ and (when logY) masked; vcum/truth are pre-scaled
// (vcum always, truth only when present and finite). Fields match the
// DistributionView plan entry.
struct DistributionView {
  int n = 0;
  bool empty = false;
  std::vector<double> rGrid;
  std::vector<double> meanLow;
  std::vector<double> meanHigh;
  std::vector<double> mean;
  std::vector<double> raw;            // mean, µm³/cm³, unmasked
  std::vector<double> vCum;           // m^-3 (legacy web UI units; same as raw)
  std::vector<double> truth;          // µm³/cm³ (masked if logY)
  std::vector<std::vector<double>> bestCurves;  // µm³/cm³ (masked if logY)
  int bestCount = 0;                  // <0 → don't draw
  double mRe = 0.0, mIm = 0.0;
};

DistributionView distributionOf(const csolve::Profile& p,
                                const std::vector<double>& truth, bool logY,
                                bool showBest, int maxBest);

// Coefficients view: `measured` and `fitted` are pre-masked for log axes.
// `residuals` is |fitted - measured| / |measured| * 100 (NaN when measured is
// zero) — used by the GUI table.
struct CoefficientsView {
  std::vector<std::string> labels;
  std::vector<double> measured;
  std::vector<double> fitted;
  std::vector<double> residuals;
};

CoefficientsView coefficientsOf(const csolve::Profile& p,
                               const std::vector<double>& g1,
                               const std::vector<std::string>& labels,
                               bool logY);

// Diagnostics grid for one (m, showCond?) slice. `mList` enumerates the
// available models; `cond` (log10 of the conditioning number when showCond)
// and `norm` (the spectral norm otherwise) are populated on the matching
// r0 × r1 grid.
struct DiagnosticsView {
  std::vector<int> mList;
  std::vector<double> r0;
  std::vector<double> r1;
  std::vector<std::vector<double>> cond;
  std::vector<std::vector<double>> norm;
};

DiagnosticsView diagnosticsOf(const csolve::Design& d, int m, bool showCond);

// Per-altitude ensemble view: a batch profile is shown with the same
// helpers as a single run.
struct EnsembleView {
  csolve::Profile profile;
  csolve::Solutions sols;
  std::vector<double> g1;
  std::vector<std::string> channelLabels;
};

// Batch summary series: the per-altitude error/V/N/etc. curves plus the
// lidar S columns and the δ_l pairs. Mirrors what drawBatchSummary /
// batchSummaryJson used to assemble inline.
struct BatchSummaryView {
  std::vector<double> alt;
  std::vector<double> errPct;
  std::vector<double> V, Vc, Vf, rmf, rmc, reff, Nc, sgf, sgc, sgo;
  struct SColumn {
    std::string name;        // "S(450 нм)"
    std::vector<double> values;
  };
  std::vector<SColumn> sColumns;
  struct DpolSeries {
    std::string name;        // "δ расч 450 нм" / "δ изм 450 нм"
    std::vector<double> values;
  };
  std::vector<DpolSeries> dpolSeries;
  bool hasSfrac = false;
  std::vector<double> sfVolMean, sfVolLow, sfVolHigh;
};

BatchSummaryView batchSummaryOf(const csolve::BatchResult& b);

}  // namespace csolve::app::view
