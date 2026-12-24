// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/export_service.hpp"

#include <filesystem>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

#include "csolve/core/console.hpp"
#include "csolve/data/json.hpp"
#include "csolve/core/mixture.hpp"
#include "csolve/app/platform_paths.hpp"
#include "csolve/render/plot.hpp"
#include "csolve/app/policy.hpp"

namespace fs = std::filesystem;

namespace csolve::app {

namespace {

std::string resolveOutPath(const std::string& dir, const std::string& path) {
  if (dir.empty() || path.empty() || std::filesystem::path(path).is_absolute())
    return path;
  return (std::filesystem::path(dir) / path).string();
}

void ensureParentDir(const std::string& path) {
  const auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
  }
}

ReportDoc singleReportDoc(const Args& a, const RunResult& r,
                          const std::vector<ReportFigure>& figures,
                          const std::string& consoleOut,
                          const std::string& warnings) {
  ReportDoc doc;
  doc.title = "aerosol-inverse-solver-cpp: результат восстановления";
  doc.meta = "Дата: " + reportTimestamp() +
             "; входные данные: " +
             (r.demo ? "демо-данные"
                     : (a.data.empty() ? "редактор измерений" : a.data));
  doc.options = appliedOptionLines(a);
  doc.text = consoleOut;
  doc.warnings = warnings;

  if (r.profile.sfracMix) {
    std::string nonType = r.nonType;
    if (nonType.empty()) splitMixType(a.type, nonType);
    ReportTable t;
    t.title = "Доля сфер (смесь sphere + " + nonType + ")";
    t.headers = {"величина", "значение"};
    t.rows = {
        {"доля сфер по концентрации (среднее)",
         reportNum(r.profile.sfracNum)},
        {"доля сфер по концентрации (диапазон)",
         reportNum(r.profile.sfracNumLow) + " … " +
             reportNum(r.profile.sfracNumHigh)},
        {"доля сфер по объёму (среднее)", reportNum(r.profile.sfracVol)},
        {"доля сфер по объёму (диапазон)",
         reportNum(r.profile.sfracVolLow) + " … " +
             reportNum(r.profile.sfracVolHigh)},
    };
    doc.tables.push_back(t);
  }
  if (!figures.empty()) doc.sections.push_back({"", figures});
  return doc;
}

}  // namespace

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

void exportJson(const RunResult& r, const Args& a, Console& c) {
  if (a.json.empty()) return;
  const std::string path = resolveOutPath(a.outDir, a.json);
  ensureParentDir(path);
  writeJsonResult(path, r.sols, r.profile, r.channels, r.g1, r.nonType,
                  a.sphereFracSet);
  c.printf("results saved: {}\n", path.c_str());
}

std::vector<ReportFigure> exportPlots(const RunResult& r, const Args& a,
                                      Console& c) {
  std::vector<ReportFigure> figures;
  if (a.noPlot) return figures;

  const std::string ext = plotFormatExt(a.plotFormat);
  std::string plotPath = a.out;
  if (plotPath.empty()) plotPath = "result." + ext;
  plotPath = resolveOutPath(a.outDir, plotPath);
  ensureParentDir(plotPath);
  PlotOptions po;
  po.fontSize = a.plotFontSize;
  po.bestLimit = a.plotBestLimit;
  po.con = &c;

  if (plotResults(po, plotPath, r.profile.rGrid, r.nTrue, r.profile.nAvg,
                  r.profile.nAvgRaw, r.profile.nLow, r.profile.nHigh,
                  r.profile.vCum, r.profile.nBest, r.profile.nBestCount,
                  r.channels, r.g1, r.profile.gFit, r.profile.mRe,
                  r.profile.mIm)) {
    figures.push_back(
        {plotPath,
         "Результат восстановления: dV/dln r, V(r) и сравнение "
         "коэффициентов"});
  }
  if (r.profile.spectra) {
    for (const auto& panel : spectrumPanels(*r.profile.spectra)) {
      const std::string sp = spectrumPlotPath(plotPath, panel.suffix, ext);
      if (plotSpectrumPanel(po, sp, r.profile.spectra->wlNm, panel,
                            std::numeric_limits<double>::quiet_NaN())) {
        figures.push_back({sp, panel.title});
      }
    }
  }
  return figures;
}

void exportReport(const RunResult& r, const Args& a, Console& c,
                  const std::vector<ReportFigure>& figures,
                  const std::string& consoleOut,
                  const std::string& warnings) {
  if (a.report.empty()) return;
  const ReportDoc doc =
      singleReportDoc(a, r, figures, consoleOut, warnings);
  writeReportDoc(a.outDir, a.report, doc, c);
}

}  // namespace csolve::app