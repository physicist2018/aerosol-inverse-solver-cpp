// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "batch_report.hpp"

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"
#include "report_doc.hpp"

namespace csolve {

namespace {

double reportAt(const std::vector<double>& v, int i) {
  return i >= 0 && i < static_cast<int>(v.size())
             ? v[static_cast<std::size_t>(i)]
             : std::numeric_limits<double>::quiet_NaN();
}

// Tables of the batch report: microphysics/optics, log-normal modes and
// linear depolarization (the latter only when finite values exist). Shared by
// the in-run path (Metrics, fresh from emitProfile) and the export path
// (BatchResult, the in-memory mirror).
template <class M>
std::vector<ReportTable> batchReportTablesImpl(const BatchInput& b,
                                               const M& met) {
  std::vector<ReportTable> tables;
  ReportTable micro;
  micro.title =
      "Микрофизика и оптика по высотам (V — µm³/cm³; r — µm; N — cm⁻³; "
      "Err — %)";
  micro.headers = {"H, м", "V", "Vc", "Vf", "N", "reff", "Re(m)",
                   "Im(m)", "Err"};
  const bool withSfrac =
      static_cast<int>(met.sfVolMean.size()) == b.nAlt && b.nAlt > 0;
  if (withSfrac) micro.headers.push_back("sfrac (объём)");

  ReportTable modes;
  modes.title = "Параметры логнормальных мод";
  modes.headers = {"H, м", "rmf", "rmc", "rm", "σf", "σc", "σ"};

  for (int i = 0; i < b.nAlt; ++i) {
    std::vector<std::string> row = {
        formatG6(b.alt[static_cast<std::size_t>(i)]),
        reportNum(reportAt(met.V, i)),
        reportNum(reportAt(met.Vc, i)),
        reportNum(reportAt(met.Vf, i)),
        reportNum(reportAt(met.Nc, i)),
        reportNum(reportAt(met.reff, i)),
        reportNum(reportAt(met.mRe, i)),
        reportNum(reportAt(met.mIm, i)),
        reportNum(reportAt(met.err, i) * 100.0),
    };
    if (withSfrac) row.push_back(reportNum(reportAt(met.sfVolMean, i)));
    micro.rows.push_back(row);
    modes.rows.push_back({
        formatG6(b.alt[static_cast<std::size_t>(i)]),
        reportNum(reportAt(met.rmf, i)),
        reportNum(reportAt(met.rmc, i)),
        reportNum(reportAt(met.rmo, i)),
        reportNum(reportAt(met.sgf, i)),
        reportNum(reportAt(met.sgc, i)),
        reportNum(reportAt(met.sgo, i)),
    });
  }
  tables.push_back(micro);
  tables.push_back(modes);

  if (!anyFinite(met.dpol) && !anyFinite(met.dpolMeas)) return tables;

  ReportTable dep;
  dep.title = "Линейная деполяризация δ_l, %";
  dep.headers.push_back("H, м");
  for (double wl : met.dpolWl)
    dep.headers.push_back("δ_l(" + formatG6(wl * 1e3) + ")");
  for (double wl : met.dpolMeasWl)
    dep.headers.push_back("δ_l^meas(" + formatG6(wl * 1e3) + ")");
  for (int i = 0; i < b.nAlt; ++i) {
    std::vector<std::string> row;
    row.push_back(formatG6(b.alt[static_cast<std::size_t>(i)]));
    for (const auto& v : met.dpol) row.push_back(reportNum(reportAt(v, i)));
    for (const auto& v : met.dpolMeas)
      row.push_back(reportNum(reportAt(v, i)));
    dep.rows.push_back(row);
  }
  tables.push_back(dep);
  return tables;
}

}  // namespace

std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const Metrics& met) {
  return batchReportTablesImpl(b, met);
}

std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const BatchResult& r) {
  return batchReportTablesImpl(b, r);
}

ReportDoc batchReportDoc(const BatchInput& b, const BatchReport& rep,
                         const std::vector<ReportTable>& tables) {
  ReportDoc doc;
  doc.title = "aerosol-inverse-solver-cpp: пакетный отчёт по высотам";
  doc.meta = "Дата: " + rep.timestamp +
             "; входные данные: " + rep.inputPath +
             "; высот: " + std::to_string(b.nAlt) +
             "; таблицы: " + rep.sourceLabel;
  if (b.thinWindow > 0)
    doc.meta += "; усреднение по высоте: окно " + formatG6(b.thinWindow) +
                " м";
  doc.meta += "; метод: ";
  doc.meta += rep.method;
  doc.options = rep.options;
  doc.text = rep.text;
  doc.warnings = rep.warnings;
  doc.tables = tables;
  for (const BatchReportSection& s : rep.sections) {
    ReportSection rs;
    rs.title = s.title;
    for (const BatchReportFigure& f : s.figures)
      rs.figures.push_back({f.path, f.caption});
    doc.sections.push_back(std::move(rs));
  }
  return doc;
}

}  // namespace csolve
