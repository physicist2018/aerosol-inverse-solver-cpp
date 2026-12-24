// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "csolve/core/console.hpp"
#include "csolve/app/export_service.hpp"
#include "csolve/data/json.hpp"
#include "csolve/core/mixture.hpp"
#include "csolve/core/parallel.hpp"
#include "csolve/app/platform_paths.hpp"
#include "csolve/render/plot.hpp"
#include "csolve/app/policy.hpp"
#include "csolve/app/process_memory.hpp"
#include "csolve/app/stage_name.hpp"
#include "view_model.hpp"
#include "csolve/app/workspace_json.hpp"

namespace fs = std::filesystem;

namespace webui {

namespace {

std::string toUtf8(const fs::path& p) {
  const std::u8string u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// Web-specific file helpers: `readFile` reports a missing/unreadable file as
// an empty document (the "файл не найден или пуст" check lives at the call
// site) and `writeFile` creates parent directories. The generic
// csolve::app::readTextFile/writeTextFile stay available for the rest of the
// layer; these two are slated for Phase 3 (JSON workspace persistence).
std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void writeFile(const fs::path& path, const std::string& text) {
  std::error_code ec;
  if (!path.parent_path().empty())
    fs::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("cannot write " + toUtf8(path));
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  if (!out) throw std::runtime_error("write failed: " + toUtf8(path));
}

fs::path statePath() { return csolve::app::configDir() / "web-state.json"; }

}  // namespace

Session::Session(bool restoreState) {
  job_.setStatus("Готово");
  if (restoreState) loadState();
  poller_ = std::thread([this] { pollLoop(); });
}

Session::~Session() {
  stop_.store(true, std::memory_order_release);
  if (poller_.joinable()) poller_.join();
  saveState();
  job_.join();
}

// ---- logging ------------------------------------------------------------
// Log + status are owned by csolve::app::RunController; the session just
// forwards the user-facing events to it and reads back through takeLogSince
// / status() when serving /api/log?since=N and /api/state (plan §3.5).

// ---- poll loop ----------------------------------------------------------

void Session::pollLoop() {
  while (!stop_.load(std::memory_order_acquire)) {
    // Drain log + drain a finished job under the lock; heavy I/O (auto-save,
    // batch report) is then performed outside it (plan §4.3 P3-6).
    bool runFinished = false;
    bool batchFinished = false;
    std::string jobErr;
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (job_.finished() && !jobDrained_) {
        job_.joinIfDone();
        std::optional<csolve::RunResult> r = job_.takeResult();
        std::optional<csolve::BatchResult> b = job_.takeBatchResult();
        jobErr = job_.error();
        jobDrained_ = true;
        runFinished = r.has_value();
        batchFinished = b.has_value();
        if (runFinished)
          result_ = std::move(*r);
        else if (batchFinished)
          batchResult_ = std::move(*b);
        if (runFinished)
          job_.setStatus("Расчёт завершён");
        else if (batchFinished)
          job_.setStatus("Batch завершён");
        if (!jobErr.empty()) {
          ws_.error = jobErr;
          job_.setStatus("Ошибка");
          job_.appendLogText("error: " + jobErr, true);
        } else if (!runFinished && !batchFinished) {
          job_.setStatus("Остановлено");
        }
      }
    }
    // Heavy I/O outside the lock. We re-take a snapshot of the result so a
    // concurrent startRun() that drops it (or a future cancel path that
    // mutates it) cannot invalidate the in-flight export.
    if (runFinished) {
      csolve::RunResult snapshot;
      bool have = false;
      {
        std::lock_guard<std::mutex> lk(mu_);
        if (result_) {
          snapshot = *result_;
          have = true;
        }
      }
      if (have) finishSingleAfter(snapshot);
    } else if (batchFinished) {
      csolve::BatchResult snapshot;
      bool have = false;
      {
        std::lock_guard<std::mutex> lk(mu_);
        if (batchResult_) {
          snapshot = *batchResult_;
          have = true;
        }
      }
      if (have) finishBatchAfter(snapshot);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
  }
}

void Session::finishSingleAfter(const csolve::RunResult& r) {
  // Snapshot args/figures under mu_, run auto-save outside, then publish the
  // figures back to the session. The result is already in result_; this call
  // only does the file work and reattaches the produced figures.
  csolve::Args norm;
  std::vector<csolve::ReportFigure> figures;
  std::string consoleOut, consoleErr;
  try {
    csolve::Args argsCopy;
    {
      std::lock_guard<std::mutex> lk(mu_);
      argsCopy = ws_.args;
    }
    std::ostringstream out, err;
    csolve::Console con(out, err, false);
    norm = csolve::app::autoSaveSingle(r, argsCopy, figures, con);
    consoleOut = out.str();
    consoleErr = err.str();
  } catch (const std::exception& e) {
    std::lock_guard<std::mutex> lk(mu_);
    job_.appendLog(
        "Не удалось сохранить результат: " + std::string(e.what()), true);
    if (!consoleOut.empty()) job_.appendLogText(consoleOut, false);
    if (!consoleErr.empty()) job_.appendLogText(consoleErr, true);
    return;
  }
  std::lock_guard<std::mutex> lk(mu_);
  lastSingleFigures_ = std::move(figures);
  ws_.args.plotFormat = norm.plotFormat;
  if (!consoleOut.empty()) job_.appendLogText(consoleOut, false);
  if (!consoleErr.empty()) job_.appendLogText(consoleErr, true);
}

void Session::finishBatchAfter(const csolve::BatchResult& b) {
  // Snapshot the relevant config under mu_, write the report outside.
  std::string outDir;
  bool wantReport = false;
  bool batchReportOdt = false;
  std::string logText;
  std::string warnText;
  {
    std::lock_guard<std::mutex> lk(mu_);
    outDir = b.outDir;
    wantReport = ws_.batchReport && b.report.has_value();
    batchReportOdt = ws_.batchReportOdt;
    if (wantReport) {
      logText = job_.consoleLogText(false);
      warnText = job_.consoleLogText(true);
    }
  }
  if (!wantReport) return;
  fs::path dir = outDir.empty() ? fs::path(".") : fs::path(outDir);
  const fs::path file = dir / (batchReportOdt ? "batch_report.odt"
                                               : "batch_report.docx");
  std::ostringstream out, err;
  std::string errMsg;
  try {
    csolve::Console con(out, err, false);
    csolve::app::writeBatchReport(b, toUtf8(file), logText, warnText, con);
  } catch (const std::exception& e) {
    errMsg = e.what();
  }
  std::lock_guard<std::mutex> lk(mu_);
  if (!errMsg.empty())
    job_.appendLog("Не удалось сохранить отчёт batch: " + errMsg, true);
  const std::string outStr = out.str();
  const std::string errStr = err.str();
  if (!outStr.empty()) job_.appendLogText(outStr, false);
  if (!errStr.empty()) job_.appendLogText(errStr, true);
}

// ---- state --------------------------------------------------------------

Json Session::state() {
  std::lock_guard<std::mutex> lk(mu_);
  // The same workspace document the desktop and the browser autosave use
  // (plan §3.7), without the view-only "ui" section. The key set is fixed:
  // args, measurement, batch, flags, paths, raw markers, batchDirty,
  // status, error. The status string is owned by the run controller; mirror
  // it onto ws_ so the persisted state still has the right value.
  ws_.status = job_.status();
  return csolve::app::workspaceToJson(ws_, false);
}

void Session::patchArgs(const Json& patch, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  csolve::app::applyArgs(patch, ws_.args);
}

void Session::setMeasurement(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  ws_.input = csolve::app::measurementFromJson(j);
  ws_.demo = ws_.input.channels.empty() ? ws_.demo : false;
}

void Session::setBatch(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  ws_.batch = csolve::app::batchFromJson(j);
  ws_.batchLoaded = true;
  ws_.batchDirty = true;
}

void Session::setFlags(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  ws_.demo = j.boolOr("demo", ws_.demo);
  ws_.batchMode = j.boolOr("batchMode", ws_.batchMode);
  ws_.batchReport = j.boolOr("batchReport", ws_.batchReport);
  ws_.batchReportOdt = j.boolOr("batchReportOdt", ws_.batchReportOdt);
  ws_.jsonPath = j.strOr("jsonPath", ws_.jsonPath);
  ws_.batchPath = j.strOr("batchPath", ws_.batchPath);
  ws_.jsonRaw = j.boolOr("jsonRaw", ws_.jsonRaw);
  ws_.batchRaw = j.boolOr("batchRaw", ws_.batchRaw);
}

void Session::setDemo(bool demo) {
  std::lock_guard<std::mutex> lk(mu_);
  ws_.demo = demo;
}

void Session::loadMeasurementFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text = readFile(path);
    if (text.empty())
      throw std::runtime_error("файл не найден или пуст: " + path);
    ws_.input = csolve::parseJsonInput(text, path);
    ws_.demo = false;
    ws_.jsonPath = path;
    ws_.args.data = path;
    job_.setStatus("JSON загружен");
    job_.appendLog("JSON загружен: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::saveMeasurementFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text =
        ws_.jsonRaw ? jsonText_ : csolve::measurementJsonText(ws_.input);
    writeFile(path, text);
    ws_.jsonPath = path;
    ws_.args.data = path;
    job_.setStatus("JSON сохранён");
    job_.appendLog("JSON сохранён: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::loadBatchFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text = readFile(path);
    if (text.empty())
      throw std::runtime_error("файл не найден или пуст: " + path);
    ws_.batch = csolve::parseBatchText(text, path);
    ws_.batchLoaded = true;
    ws_.batchDirty = false;
    ws_.batchRaw = false;
    ws_.batchPath = path;
    batchText_ = text;
    ws_.args.batch = path;
    job_.setStatus("Batch-профиль загружен");
    job_.appendLog("Batch загружен: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::saveBatchFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text = (ws_.batchRaw || !ws_.batchLoaded)
                                 ? batchText_
                                 : csolve::batchText(ws_.batch);
    writeFile(path, text);
    ws_.batchPath = path;
    ws_.args.batch = path;
    job_.setStatus("Batch-профиль сохранён");
    job_.appendLog("Batch сохранён: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::parseMeasurementText(const std::string& text,
                                   const std::string& disp, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    ws_.input = csolve::parseJsonInput(text, disp);
    ws_.demo = false;
    job_.setStatus("JSON применён");
    job_.appendLog("JSON применён: " + disp, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

std::string Session::measurementText() {
  std::lock_guard<std::mutex> lk(mu_);
  return csolve::measurementJsonText(ws_.input);
}

void Session::parseBatchText(const std::string& text, const std::string& disp,
                             std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    ws_.batch = csolve::parseBatchText(text, disp);
    ws_.batchLoaded = true;
    ws_.batchDirty = false;
    batchText_ = text;
    job_.setStatus("Batch-текст применён");
  } catch (const std::exception& e) {
    err = e.what();
  }
}

std::string Session::batchTextOut() {
  std::lock_guard<std::mutex> lk(mu_);
  return ws_.batchLoaded || !batchText_.empty() ? csolve::batchText(ws_.batch)
                                             : batchText_;
}

// ---- run ----------------------------------------------------------------

void Session::startRun(bool batch, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (job_.running()) {
    err = "Расчёт уже выполняется";
    return;
  }
  csolve::Args a = ws_.args;

  std::vector<std::string> warnings;
  try {
    if (batch) {
      csolve::app::validateAndNormalize(a, warnings);
    } else {
      csolve::app::prepareSingleRequest(a, ws_.input, ws_.demo, warnings);
    }
  } catch (const std::exception& e) {
    err = e.what();
    return;
  }

  if (!batch) {
    for (std::string& w : warnings) job_.appendLog(std::move(w), true);
    ws_.args = a;
    ws_.batchMode = false;
    jobDrained_ = false;
    job_.setStatus("Расчёт запущен");
    ws_.error.clear();
    // Drop any previous results immediately: a new run invalidates every tab.
    result_.reset();
    batchResult_.reset();
    lastSingleFigures_.clear();
    job_.startSingle(ws_.args, ws_.input, ws_.demo);
    return;
  }

  const bool haveText = ws_.batchLoaded || !batchText_.empty();
  if (!haveText && ws_.batchPath.empty()) {
    err = "Не выбран batch-профиль";
    return;
  }
  // When we have the batch in memory (loaded from file or pasted into the
  // text editor) skip the temp-file round-trip and hand the parsed input
  // straight to the controller (plan P3-5).
  csolve::BatchInput inMemory;
  bool useInMemory = false;
  if (haveText) {
    const std::string text = (ws_.batchRaw || !ws_.batchLoaded)
                                 ? batchText_
                                 : csolve::batchText(ws_.batch);
    try {
      inMemory = csolve::parseBatchText(text, ws_.batchPath.empty()
                                                  ? std::string("веб-редактор")
                                                  : ws_.batchPath);
      useInMemory = true;
      a.batch = ws_.batchPath.empty() ? std::string("веб-редактор") : ws_.batchPath;
    } catch (const std::exception& e) {
      err = e.what();
      return;
    }
  } else {
    a.batch = ws_.batchPath;
  }
  for (std::string& w : csolve::app::prepareBatchArgs(a, ws_.batchReport))
    warnings.push_back(std::move(w));
  for (std::string& w : warnings) job_.appendLog(std::move(w), true);

  ws_.args = a;
  ws_.batchMode = true;
  jobDrained_ = false;
  job_.setStatus("Batch запущен");
  ws_.error.clear();
  result_.reset();
  batchResult_.reset();
  lastSingleFigures_.clear();
  if (useInMemory) {
    job_.startBatchFrom(ws_.args, std::move(inMemory));
  } else {
    job_.startBatch(ws_.args);
  }
}

void Session::cancel() { job_.cancel(); }

void Session::clearLog() {
  std::lock_guard<std::mutex> lk(mu_);
  job_.clearLog();
}

Json Session::status() {
  std::lock_guard<std::mutex> lk(mu_);
  const csolve::Progress p = job_.progress();
  Json o = Json::object();
  o["running"] = job_.running();
  o["stage"] =
      csolve::app::stageName(p.stage, csolve::app::StageNameStyle::Web);
  o["fraction"] = p.fraction;
  o["message"] = p.message;
  o["status"] = job_.status();
  o["error"] = ws_.error;
  o["memory"] = static_cast<double>(csolve::app::processMemoryBytes());
  o["threads"] = static_cast<double>(csolve::resolveJobs(ws_.args.jobs));
  o["activeWorkers"] = static_cast<double>(csolve::activeWorkerCount());
  o["hasSingle"] = result_.has_value();
  o["hasBatch"] = batchResult_.has_value();
  o["batchMode"] = ws_.batchMode;
  o["demo"] = ws_.demo;
  return o;
}

Json Session::log(std::size_t since) {
  std::lock_guard<std::mutex> lk(mu_);
  // The controller owns the log; ask it for everything appended since `since`.
  // peekLogSince leaves the deque intact so subsequent calls can still see
  // the same lines.
  const auto entries = job_.peekLogSince(since);
  Json o = Json::object();
  o["seq"] = static_cast<double>(job_.logTotal());
  Json lines = Json::array();
  for (const csolve::app::LogLine& l : entries) {
    Json line = Json::object();
    line["seq"] = static_cast<double>(l.seq);
    line["text"] = l.text;
    line["warning"] = l.warning;
    lines.push(std::move(line));
  }
  o["lines"] = std::move(lines);
  return o;
}

// ---- result views -------------------------------------------------------

Json Session::distribution(bool logY, bool showBest, int maxBest,
                           std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return distributionJson(*result_, logY, showBest, maxBest);
}

Json Session::coefficients(bool logY, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return coefficientsJson(*result_, logY);
}

Json Session::moments(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return momentsJson(*result_);
}

Json Session::depol(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return depolJson(*result_);
}

Json Session::spectra(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return spectraJson(*result_);
}

Json Session::ensemble(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return ensembleJson(*result_);
}

Json Session::ensembleCurve(int index, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return ensembleCurveJson(*result_, index);
}

Json Session::diagnosticsModels(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return diagnosticsModelsJson(*result_);
}

Json Session::diagnostics(int m, bool showCond, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  return diagnosticsJson(*result_, m, showCond);
}

Json Session::batchTable(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!batchResult_) {
    err = "Нет результата batch";
    return Json();
  }
  return batchTableJson(*batchResult_);
}

Json Session::batchAltitude(int index, bool distLogY, bool coefLogY,
                            bool showBest, int maxBest, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!batchResult_) {
    err = "Нет результата batch";
    return Json();
  }
  return batchAltitudeJson(*batchResult_, index, distLogY, coefLogY, showBest,
                           maxBest);
}

Json Session::batchSummary(std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!batchResult_) {
    err = "Нет результата batch";
    return Json();
  }
  return batchSummaryJson(*batchResult_);
}

// ---- exports ------------------------------------------------------------

Json Session::exportJson(const std::string& path, std::string& err) {
  csolve::RunResult r;
  csolve::Args argsCopy;
  bool have = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!result_) {
      err = "Нет результата";
      return Json();
    }
    r = *result_;
    argsCopy = ws_.args;
    have = true;
  }
  if (!have) return Json();
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultJson(r, argsCopy, path, outcome);
    std::lock_guard<std::mutex> lk(mu_);
    job_.appendLog("Результат JSON: " + path, false);
    job_.setStatus("JSON результата сохранён");
    Json o = Json::object();
    o["path"] = path;
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

Json Session::exportPlots(const std::string& path, std::string& err) {
  csolve::RunResult r;
  csolve::Args argsCopy;
  bool have = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!result_) {
      err = "Нет результата";
      return Json();
    }
    r = *result_;
    argsCopy = ws_.args;
    have = true;
  }
  if (!have) return Json();
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultPlots(r, argsCopy, path, outcome);
    std::lock_guard<std::mutex> lk(mu_);
    job_.appendLogText(outcome.out, false);
    job_.appendLogText(outcome.err, true);
    if (!outcome.saved) job_.appendLog("Графики не сохранены: " + path, true);
    job_.setStatus(outcome.saved ? "Графики сохранены" : job_.status());
    Json o = Json::object();
    o["path"] = path;
    o["saved"] = outcome.saved;
    o["figures"] = outcome.figures.size();
    Json files = Json::array();
    for (const csolve::ReportFigure& f : outcome.figures) files.push(f.path);
    o["files"] = std::move(files);
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

Json Session::exportReport(const std::string& path, std::string& err) {
  csolve::RunResult r;
  csolve::Args argsCopy;
  std::vector<csolve::ReportFigure> figures;
  std::string logText, warnText;
  bool have = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!result_) {
      err = "Нет результата";
      return Json();
    }
    r = *result_;
    argsCopy = ws_.args;
    figures = lastSingleFigures_;
    logText = job_.consoleLogText(false);
    warnText = job_.consoleLogText(true);
    have = true;
  }
  if (!have) return Json();
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultReport(r, argsCopy, path, figures, logText, warnText,
                                    outcome);
    std::lock_guard<std::mutex> lk(mu_);
    job_.appendLogText(outcome.out, false);
    job_.appendLogText(outcome.err, true);
    job_.setStatus("Отчёт сохранён");
    Json o = Json::object();
    o["path"] = path;
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

Json Session::exportBatchReport(const std::string& path, std::string& err) {
  csolve::BatchResult b;
  std::string logText, warnText;
  bool batchReportOdt = false;
  bool have = false;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (!batchResult_ || !batchResult_->report.has_value()) {
      err = "Нет данных batch для отчёта";
      return Json();
    }
    b = *batchResult_;
    batchReportOdt = ws_.batchReportOdt;
    logText = job_.consoleLogText(false);
    warnText = job_.consoleLogText(true);
    have = true;
  }
  if (!have) return Json();
  std::string file = path;
  if (file.empty()) file = batchReportOdt ? "batch_report.odt" : "batch_report.docx";
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportBatchReportDoc(b, file, logText, warnText, outcome);
    std::lock_guard<std::mutex> lk(mu_);
    job_.appendLogText(outcome.out, false);
    job_.appendLogText(outcome.err, true);
    job_.setStatus("Отчёт batch сохранён");
    job_.appendLog("Отчёт batch: " + file, false);
    Json o = Json::object();
    o["path"] = file;
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

// ---- persistence --------------------------------------------------------

void Session::loadState() {
  try {
    const fs::path p = statePath();
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    // The shared workspace document: one schema for every UI (plan §3.7).
    csolve::app::applyWorkspaceJson(Json::parse(readFile(p)), ws_);
    // Mirror the restored status into the run controller so /api/status and
    // the user-visible banner pick it up immediately.
    job_.setStatus(ws_.status);
  } catch (...) {
    // A corrupt state file must not prevent the server from starting.
  }
}

void Session::saveState() {
  // The state document is captured under mu_ (the only place that mutates
  // ws_) and written outside it; this is the same P3-6 pattern the export
  // methods use so the destructor and explicit saveStateNow() calls do not
  // block other request threads.
  std::string text;
  try {
    {
      std::lock_guard<std::mutex> lk(mu_);
      ws_.status = job_.status();
      text = csolve::app::workspaceJsonText(ws_);
    }
    writeFile(statePath(), text);
  } catch (...) {
  }
}

void Session::saveStateNow() {
  // Snapshot under the lock, write outside (same P3-6 pattern).
  std::string text;
  try {
    {
      std::lock_guard<std::mutex> lk(mu_);
      ws_.status = job_.status();
      text = csolve::app::workspaceJsonText(ws_);
    }
    writeFile(statePath(), text);
  } catch (...) {
  }
}

}  // namespace webui
