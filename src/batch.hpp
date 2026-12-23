// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "depol.hpp"
#include "inverse.hpp"
#include "mixture.hpp"
#include "profile.hpp"
#include "progress.hpp"
#include "report_doc.hpp"
#include "tables.hpp"

namespace csolve {

struct BatchChannel {
  ChKind kind = ChKind::Beta;
  double wlUm = 0.0;
  std::string name;
};

struct BatchInput {
  std::vector<BatchChannel> ch;
  int nch = 0;
  std::vector<double> alt;
  std::vector<double> data;  // nAlt x nch, row-major
  int nAlt = 0;
  std::vector<double> depWl;
  std::vector<double> dep;  // nAlt x ndep, row-major
  int ndep = 0;
  double thinWindow = 0.0;
  std::vector<int> thinCounts;
};

BatchInput parseBatchTxt(const std::string& path);
// Same, from an in-memory document (`disp` is used in error messages).
BatchInput parseBatchText(const std::string& text, const std::string& disp);
// Serializes an edited profile back to the documented TXT format.
std::string batchText(const BatchInput& b);
BatchInput thinBatchAltitudes(const BatchInput& b, double w, Console& c);

struct CommonWl {
  double wl = 0.0;
  int ib = -1;
  int ia = -1;
};

std::vector<CommonWl> commonWavelengths(const BatchInput& b);
double lidarRatioValue(const std::vector<double>& gFit,
                       const std::vector<CommonWl>& common, int k);

// In-memory copy of one altitude, filled in addition to the output files.
struct BatchProfileResult {
  double alt = 0.0;
  std::vector<double> g1;
  int rawCount = 0;
  Profile profile;
  std::vector<double> calcWl, calcVals, measVals;
};

// One figure of the batch report; the rendered report embeds the image by path.
struct BatchReportFigure {
  std::string path;
  std::string caption;
};

// Figures sharing a common report heading.
struct BatchReportSection {
  std::string title;
  std::vector<BatchReportFigure> figures;
};

// Material the batch report is assembled from: the run-specific parts of the
// report metadata plus the captured console log and figure lists. Captured by
// runBatch when an in-memory result is requested; batchReportDoc() renders it
// into a ReportDoc at export time. Keeping it render-free lets BatchResult
// stay a pure data model.
struct BatchReport {
  std::string timestamp;
  std::string inputPath;
  std::string sourceLabel;
  std::string method;
  std::vector<std::string> options;
  std::string text;
  std::string warnings;
  std::vector<BatchReportSection> sections;
};

// In-memory copy of a batch run for interactive display. Files are still
// written by runBatch; this only mirrors the data that is useful to a GUI.
struct BatchResult {
  BatchInput input;
  std::vector<BatchProfileResult> profiles;
  int nAlt = 0, nch = 0, ndep = 0, nl = 0;
  std::vector<double> alt;
  std::vector<double> err, V, Vc, Vf, rmf, rmc, rmo, reff, Nc, sgf, sgc, sgo,
      mRe, mIm;
  std::vector<double> S;  // nl * nAlt, flattened by wavelength
  std::vector<std::vector<double>> dpol, dpolMeas;
  std::vector<double> dpolWl, dpolMeasWl;
  std::vector<double> commonWlNm;
  std::vector<double> sfNumMean, sfNumLow, sfNumHigh, sfVolMean, sfVolLow,
      sfVolHigh;

  // Directory the run wrote its files to.
  std::string outDir;
  // Report material assembled by the run. Present when an in-memory result is
  // requested, so the GUI/Web can export .docx/.odt after the run without
  // repeating the computation.
  std::optional<BatchReport> report;
};

// Per-altitude result columns accumulated while writing the output files and
// mirrored into BatchResult by runBatch.
struct Metrics {
  std::vector<double> err, V, Vc, Vf, rmf, rmc, rmo, reff, Nc, sgf, sgc, sgo,
      mRe, mIm;
  std::vector<double> S;  // nl * nAlt
  std::vector<std::vector<double>> dpol, dpolMeas;
  std::vector<double> dpolWl, dpolMeasWl;
  std::vector<double> sfNumMean, sfNumLow, sfNumHigh, sfVolMean, sfVolLow,
      sfVolHigh;
  int nAlt = 0, nl = 0;
};

Metrics newMetrics(const BatchInput& b, const DepolSet& ds, int nl,
                   const MixtureData* mix);

bool anyFinite(const std::vector<std::vector<double>>& vals);

void applyLidarConstraint(const Args& a, std::vector<Solutions>& per,
                          const std::vector<double>& alt, int nl, double w,
                          int maxIter,
                          const std::vector<std::vector<double>>& ratios,
                          const std::vector<std::vector<double>>& pen);

void runBatch(const Args& a, Console& c, BatchResult* out = nullptr,
              const CancelToken* cancel = nullptr,
              const ProgressFn& progress = {});

}  // namespace csolve
