// SPDX-License-Identifier: GPL-3.0-or-later
//
// App actions: starting runs, saving results and exporting JSON / plots /
// reports, plus dialog-result dispatch. Split out of app.cpp.
#include "app.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "app_detail.hpp"
#include "common.hpp"
#include "console.hpp"
#include "mixture.hpp"
#include "plot.hpp"
#include "plot_views.hpp"
#include "process_memory.hpp"
#include "settings.hpp"

namespace gui {

namespace {

namespace fs = std::filesystem;

}  // namespace

void App::startSingle() {
  if (job_.running()) return;
  csolve::Args a = args_;
  try {
    for (const std::string& warning :
         csolve::validateArgs(a, !a.tables.empty(), a.sphereFracSet))
      addLog(warning, true);
  } catch (const std::exception& e) {
    setError(e.what());
    return;
  }
  if (!a.tables.empty() && csolve::isMixedType(a.type)) {
    setError("Смесь sphere+... несовместима с внешним каталогом таблиц");
    return;
  }
  if (!demo_ && input_.channels.empty()) {
    setError("Нет измеренных каналов: заполните редактор JSON");
    return;
  }
  args_ = a;
  lastSingleFigures_.clear();
  jobDrained_ = false;
  status_ = "Расчёт запущен";
  resetMemoryPeak();
  job_.startSingle(args_, input_, demo_);
}

void App::startBatch() {
  if (job_.running()) return;
  csolve::Args a = args_;
  try {
    for (const std::string& warning :
         csolve::validateArgs(a, !a.tables.empty(), a.sphereFracSet))
      addLog(warning, true);
  } catch (const std::exception& e) {
    setError(e.what());
    return;
  }
  if (!a.tables.empty() && csolve::isMixedType(a.type)) {
    setError("Смесь sphere+... несовместима с внешним каталогом таблиц");
    return;
  }

  bool haveText = batchLoaded_ || !batchText_.empty();
  if (!haveText && batchPath_.empty()) {
    setError("Не выбран batch-профиль");
    return;
  }
  if (haveText) {
    std::string text = (batchRaw_ || !batchLoaded_)
                           ? batchText_
                           : csolve::batchText(batchInput_);
    try {
      const fs::path tmp = fs::temp_directory_path() / "csolve_gui_batch.txt";
      writeTextFile(pathToUtf8(tmp), text);
      a.batch = pathToUtf8(tmp);
    } catch (const std::exception& e) {
      setError(e.what());
      return;
    }
  } else {
    a.batch = batchPath_;
  }

  if (a.outDir.empty()) {
    std::error_code ec;
    fs::path cwd = fs::current_path(ec);
    if (ec) cwd = ".";
    a.batchOutDir = pathToUtf8(cwd);
  } else {
    a.batchOutDir = a.outDir;
  }
  if (a.plotFormat.empty()) a.plotFormat = "svg";
  if (!a.noPlot && a.plotting == "internal" && a.plotFormat != "svg") {
    addLog("[warning] внутренний бэкенд сохраняет SVG; формат переключён на svg",
           true);
    a.plotFormat = "svg";
  }
  if (batchReport_ && a.plotFormat != "svg") {
    // Report figures are embedded into .docx/.odt, which requires SVG.
    addLog("[warning] отчёт batch использует SVG; формат графиков переключён",
           true);
    a.plotFormat = "svg";
  }
  a.report.clear();

  args_ = a;
  lastSingleFigures_.clear();
  jobDrained_ = false;
  status_ = "Batch запущен";
  resetMemoryPeak();
  job_.startBatch(args_);
}

void App::loadJsonFile(const std::string& path) {
  try {
    const std::string text = readTextFile(path);
    input_ = csolve::parseJsonInput(text, path);
    demo_ = false;
    jsonPath_ = path;
    args_.data = path;
    jsonText_ = csolve::measurementJsonText(input_);
    status_ = "JSON загружен";
    addLog("JSON загружен: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::saveJsonFile(const std::string& path) {
  try {
    const std::string text =
        jsonRaw_ ? jsonText_ : csolve::measurementJsonText(input_);
    writeTextFile(path, text);
    jsonPath_ = path;
    args_.data = path;
    status_ = "JSON сохранён";
    addLog("JSON сохранён: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::loadBatchFile(const std::string& path) {
  try {
    const std::string text = readTextFile(path);
    batchInput_ = csolve::parseBatchText(text, path);
    batchLoaded_ = true;
    batchDirty_ = false;
    batchRaw_ = false;
    batchPath_ = path;
    batchText_ = text;
    args_.batch = path;
    status_ = "Batch-профиль загружен";
    addLog("Batch загружен: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::saveBatchFile(const std::string& path) {
  try {
    const std::string text = (batchRaw_ || !batchLoaded_)
                                 ? batchText_
                                 : csolve::batchText(batchInput_);
    writeTextFile(path, text);
    batchPath_ = path;
    args_.batch = path;
    status_ = "Batch-профиль сохранён";
    addLog("Batch сохранён: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::applyJsonText() {
  try {
    input_ = csolve::parseJsonInput(jsonText_, "редактор JSON");
    demo_ = false;
    status_ = "JSON применён";
    addLog("JSON применён из текстового редактора");
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::applyBatchText() {
  try {
    batchInput_ = csolve::parseBatchText(batchText_, "редактор batch");
    batchLoaded_ = true;
    batchDirty_ = false;
    status_ = "Batch-текст применён";
    addLog("Batch-текст применён");
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::refreshJsonText() {
  jsonText_ = csolve::measurementJsonText(input_);
}

void App::refreshBatchText() {
  try {
    batchText_ = csolve::batchText(batchInput_);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::saveSingleResult() {
  if (!result_ || selfTest_) return;

  csolve::Args a = args_;
  if (a.plotting.empty()) a.plotting = "internal";
  if (a.plotFormat.empty()) a.plotFormat = "svg";
  if (a.plotting == "internal" && a.plotFormat != "svg") {
    addLog(
        "[warning] внутренний бэкенд сохраняет SVG; формат переключён на svg",
        true);
    a.plotFormat = "svg";
    args_.plotFormat = "svg";
  }
  a.json = "result.json";
  a.out = "result." + csolve::plotFormatExt(a.plotFormat);
  a.report.clear();
  a.noPlot = false;

  std::ostringstream out, err;
  csolve::Console con(out, err, false);
  try {
    csolve::exportJson(*result_, a, con);
    lastSingleFigures_ = csolve::exportPlots(*result_, a, con);
    // Store absolute paths so a later report can embed these exact files
    // regardless of the current working directory.
    for (csolve::ReportFigure& f : lastSingleFigures_)
      f.path = pathToUtf8(fs::absolute(pathFromUtf8(f.path)));
  } catch (const std::exception& e) {
    addLog("Не удалось сохранить результат: " + std::string(e.what()), true);
    return;
  }
  if (!out.str().empty()) addLog(out.str());
  if (!err.str().empty()) addLog(err.str(), true);
  status_ = "Результат сохранён";
}

void App::exportJsonResult(const std::string& path) {
  if (!result_) return;
  try {
    csolve::writeJsonResult(path, result_->sols, result_->profile,
                            result_->channels, result_->g1, result_->nonType,
                            args_.sphereFracSet);
    status_ = "JSON результата сохранён";
    addLog("Результат JSON: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::exportPlotsResult(const std::string& path) {
  if (!result_) return;
  try {
    std::ostringstream out, err;
    csolve::Console con(out, err, false);
    csolve::Args a = args_;
    a.noPlot = false;
    a.outDir.clear();
    a.out = path;
    a.plotFormat = "svg";
    a.plotting =
        csolve::internalPlottingAvailable() ? "internal" : "gnuplot";
    if (!csolve::internalPlottingAvailable())
      addLog("[warning] внутренний SVG-бэкенд недоступен; используется gnuplot",
             true);
    a.report.clear();
    csolve::exportPlots(*result_, a, con);
    std::error_code ec;
    if (!fs::exists(pathFromUtf8(path), ec))
      addLog("Графики не сохранены: " + path, true);
    else
      status_ = "Графики сохранены";
    addLog(out.str());
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::exportReportResult(const std::string& path) {
  if (!result_) return;
  try {
    std::ostringstream out, err;
    csolve::Console con(out, err, false);
    csolve::Args a = args_;
    a.noPlot = false;
    a.report = path;
    a.out.clear();
    a.plotFormat = "svg";
    a.plotting =
        csolve::internalPlottingAvailable() ? "internal" : "gnuplot";
    if (!csolve::internalPlottingAvailable())
      addLog("[warning] внутренний SVG-бэкенд недоступен; используется gnuplot",
             true);
    a.outDir.clear();

    // Prefer the plots already written to disk after the run (the "write plots
    // to files" option); regenerate only when they are missing.
    std::vector<csolve::ReportFigure> figures;
    bool reuse = !lastSingleFigures_.empty();
    std::error_code fec;
    for (const csolve::ReportFigure& f : lastSingleFigures_)
      if (!fs::exists(pathFromUtf8(f.path), fec)) {
        reuse = false;
        break;
      }
    if (reuse) {
      figures = lastSingleFigures_;
    } else {
      const fs::path parent = pathFromUtf8(path).parent_path();
      a.out = pathToUtf8(parent.empty() ? fs::path("csolve_result.svg")
                                        : parent / "csolve_result.svg");
      figures = csolve::exportPlots(*result_, a, con);
    }
    std::string logText, warnText;
    for (const LogLine& line : log_) {
      std::string& dst = line.warning ? warnText : logText;
      dst += line.text;
      dst += '\n';
    }
    if (!err.str().empty()) {
      warnText += err.str();
      if (warnText.back() != '\n') warnText += '\n';
    }
    csolve::exportReport(*result_, a, con, figures, logText, warnText);
    addLog(out.str());
    status_ = "Отчёт сохранён";
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

std::string App::batchReportFileName() const {
  return batchReportOdt_ ? "batch_report.odt" : "batch_report.docx";
}

void App::exportBatchReportResult(const std::string& path) {
  if (!batchResult_ || !batchResult_->report.has_value()) {
    addLog("Нет данных batch для отчёта", true);
    return;
  }
  try {
    csolve::ReportDoc doc = *batchResult_->report;
    // The worker captures the log; fall back to the GUI log for runs started
    // before capture was enabled.
    if (doc.text.empty() && doc.warnings.empty()) {
      for (const LogLine& line : log_) {
        std::string& dst = line.warning ? doc.warnings : doc.text;
        dst += line.text;
        dst += '\n';
      }
    }
    std::ostringstream out, err;
    csolve::Console con(out, err, false);
    // The path already carries the output directory chosen by the user, so no
    // extra base directory is applied here.
    csolve::writeReportDoc("", path, doc, con);
    addLog(out.str());
    if (!err.str().empty()) addLog(err.str(), true);
    status_ = "Отчёт batch сохранён";
    addLog("Отчёт batch: " + path);
  } catch (const std::exception& e) {
    setError(e.what());
  }
}

void App::handleDialogResult() {
  if (pending_ != PendingDialog::None && !dialog_.isOpen())
    pending_ = PendingDialog::None;
  if (!dialog_.draw()) return;
  const std::string path = dialog_.path();
  switch (pending_) {
    case PendingDialog::OpenJson:
      loadJsonFile(path);
      break;
    case PendingDialog::SaveJson:
      saveJsonFile(path);
      break;
    case PendingDialog::OpenBatch:
      loadBatchFile(path);
      break;
    case PendingDialog::SaveBatch:
      saveBatchFile(path);
      break;
    case PendingDialog::TablesDir:
      args_.tables = path;
      break;
    case PendingDialog::OutDir:
      args_.outDir = path;
      break;
    case PendingDialog::ExportJson:
      exportJsonResult(path);
      break;
    case PendingDialog::ExportPlots:
      exportPlotsResult(path);
      break;
    case PendingDialog::ExportReport:
      exportReportResult(path);
      break;
    case PendingDialog::ExportBatchReport:
      exportBatchReportResult(path);
      break;
    case PendingDialog::None:
      break;
  }
  pending_ = PendingDialog::None;
}

}  // namespace gui
