// SPDX-License-Identifier: GPL-3.0-or-later
#include "tasks.hpp"

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "common.hpp"
#include "mixture.hpp"
#include "plot.hpp"

namespace fs = std::filesystem;

namespace csolve::app {

namespace {

std::string toUtf8(const fs::path& p) {
  const std::u8string u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// Forces SVG where the desktop app does: the internal backend only emits SVG,
// and reports embed SVG figures.
std::vector<std::string> forceSvgIfNeeded(Args& a, bool report) {
  std::vector<std::string> warnings;
  if (a.plotFormat.empty()) a.plotFormat = "svg";
  if (!a.noPlot && a.plotting == "internal" && a.plotFormat != "svg") {
    a.plotFormat = "svg";
    warnings.push_back(
        "[warning] внутренний бэкенд сохраняет SVG; формат переключён на svg");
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
  a.batchOutDir = a.outDir.empty() ? toUtf8(cwd) : a.outDir;
  a.report.clear();
  return warnings;
}

Args autoSaveSingle(const RunResult& r, Args a, std::vector<ReportFigure>& figures,
                    Console& con) {
  normalizeArgs(a);
  if (a.plotting.empty()) a.plotting = "internal";
  a.noPlot = false;
  for (const std::string& w : forceSvgIfNeeded(a, false))
    con.warnf("{}\n", w);

  a.json = "result.json";
  a.out = "result." + plotFormatExt(a.plotFormat);
  a.report.clear();

  exportJson(r, a, con);
  figures = exportPlots(r, a, con);
  for (ReportFigure& f : figures)
    f.path = toUtf8(fs::absolute(fs::path(f.path)));
  return a;
}

void writeBatchReport(const BatchResult& b, const std::string& path,
                      const std::string& fallbackText,
                      const std::string& fallbackWarn, Console& con) {
  if (!b.report.has_value())
    throw std::runtime_error("Нет данных batch для отчёта");
  ReportDoc doc = *b.report;
  if (doc.text.empty() && doc.warnings.empty()) {
    doc.text = fallbackText;
    doc.warnings = fallbackWarn;
  }
  writeReportDoc("", path, doc, con);
}

}  // namespace csolve::app
