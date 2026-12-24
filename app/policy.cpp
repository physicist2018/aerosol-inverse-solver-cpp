// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/policy.hpp"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "csolve/render/batch_report.hpp"
#include "csolve/core/common.hpp"
#include "csolve/app/export_service.hpp"
#include "csolve/data/json.hpp"
#include "csolve/core/mixture.hpp"
#include "csolve/app/platform_paths.hpp"
#include "csolve/render/plot.hpp"

namespace fs = std::filesystem;

namespace csolve::app {

namespace {

// Forces SVG where the desktop app does: the native backend only emits SVG,
// and reports embed SVG figures.
std::vector<std::string> forceSvgIfNeeded(Args& a, bool report) {
  std::vector<std::string> warnings;
  if (a.plotFormat.empty()) a.plotFormat = "svg";
  if (!a.noPlot && a.plotFormat != "svg") {
    a.plotFormat = "svg";
    warnings.push_back(
        "[warning] нативный бэкенд сохраняет SVG; формат переключён на svg");
  }
  if (report && a.plotFormat != "svg") {
    a.plotFormat = "svg";
    warnings.push_back(
        "[warning] отчёт использует SVG; формат графиков переключён на svg");
  }
  return warnings;
}

}  // namespace

void normalizeArgs(Args& a) {
  if (a.method == Method::Monotone) a.nonneg = true;
  if (a.sphereFracSet && isMixedType(a.type) && !std::isfinite(a.sphereFrac))
    a.sphereFrac = 0.5;
}

void validateAndNormalize(Args& a, std::vector<std::string>& warnings) {
  normalizeArgs(a);
  for (std::string& w :
       validateArgs(a, !a.tables.empty(), a.sphereFracSet))
    warnings.push_back(std::move(w));
  if (!a.tables.empty() && isMixedType(a.type))
    throw std::runtime_error(
        "Смесь sphere+... несовместима с внешним каталогом таблиц");
}

void prepareSingleRequest(Args& a, const MeasurementInput& input, bool demo,
                          std::vector<std::string>& warnings) {
  validateAndNormalize(a, warnings);
  if (!demo && input.channels.empty())
    throw std::runtime_error(
        "Нет измеренных каналов: заполните редактор JSON");
}

std::vector<std::string> prepareBatchArgs(Args& a, bool batchReport) {
  normalizeArgs(a);
  std::vector<std::string> warnings;
  if (batchReport && a.noPlot) {
    a.noPlot = false;
    warnings.push_back("Для отчёта включена запись графиков");
  }
  for (std::string& w : forceSvgIfNeeded(a, batchReport))
    warnings.push_back(std::move(w));

  std::error_code ec;
  fs::path cwd = fs::current_path(ec);
  if (ec) cwd = fs::path(".");
  a.batchOutDir = a.outDir.empty() ? pathToUtf8(cwd) : a.outDir;
  a.report.clear();
  return warnings;
}

Args autoSaveSingle(const RunResult& r, Args a, std::vector<ReportFigure>& figures,
                    Console& con) {
  normalizeArgs(a);
  a.noPlot = false;
  for (const std::string& w : forceSvgIfNeeded(a, false))
    con.warnf("{}\n", w);

  a.json = "result.json";
  a.out = "result." + plotFormatExt(a.plotFormat);
  a.report.clear();

  exportJson(r, a, con);
  figures = exportPlots(r, a, con);
  for (ReportFigure& f : figures)
    f.path = pathToUtf8(fs::absolute(fs::path(f.path)));
  return a;
}

void writeBatchReport(const BatchResult& b, const std::string& path,
                      const std::string& fallbackText,
                      const std::string& fallbackWarn, Console& con) {
  if (!b.report.has_value())
    throw std::runtime_error("Нет данных batch для отчёта");
  BatchReport rep = *b.report;
  if (rep.text.empty() && rep.warnings.empty()) {
    rep.text = fallbackText;
    rep.warnings = fallbackWarn;
  }
  writeReportDoc("", path, batchReportDoc(b.input, rep, batchReportTables(b.input, b)),
                 con);
}

}  // namespace csolve::app