// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "console.hpp"
#include "export_service.hpp"
#include "json.hpp"
#include "mixture.hpp"
#include "parallel.hpp"
#include "platform_paths.hpp"
#include "plot.hpp"
#include "policy.hpp"
#include "process_memory.hpp"
#include "stage_name.hpp"
#include "view_model.hpp"
#include "workspace_json.hpp"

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
  ws_.status = "Готово";
  if (restoreState) loadState();
  poller_ = std::thread([this] { pollLoop(); });
}

Session::~Session() {
  stop_.store(true, std::memory_order_release);
  if (poller_.joinable()) poller_.join();
  {
    std::lock_guard<std::mutex> lk(mu_);
    saveState();
  }
  job_.join();
}

// ---- logging ------------------------------------------------------------

void Session::appendLogLocked(std::string text, bool warning) {
  log_.push_back(csolve::app::LogLine{std::move(text), warning});
  ++logTotal_;
  while (log_.size() > 5000) {
    log_.pop_front();
    ++logBase_;
  }
}

void Session::appendTextLocked(const std::string& text, bool warning) {
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t nl = text.find('\n', start);
    std::string line = text.substr(
        start, nl == std::string::npos ? std::string::npos : nl - start);
    if (!line.empty()) appendLogLocked(std::move(line), warning);
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
}

std::string Session::consoleLogTextLocked(bool warnings) const {
  std::string out;
  for (const csolve::app::LogLine& line : log_) {
    if (line.warning != warnings) continue;
    out += line.text;
    out += '\n';
  }
  return out;
}

// ---- poll loop ----------------------------------------------------------

void Session::pollLoop() {
  while (!stop_.load(std::memory_order_acquire)) {
    {
      std::lock_guard<std::mutex> lk(mu_);
      for (csolve::app::LogLine& line : job_.takeLog())
        appendLogLocked(std::move(line.text), line.warning);

      if (job_.finished() && !jobDrained_) {
        job_.joinIfDone();
        auto r = job_.takeResult();
        auto b = job_.takeBatchResult();
        const std::string err = job_.error();
        jobDrained_ = true;
        const bool gotR = r.has_value();
        const bool gotB = b.has_value();
        if (gotR)
          finishSingleLocked(std::move(*r));
        else if (gotB)
          finishBatchLocked(std::move(*b));
        if (!err.empty()) {
          ws_.error = err;
          ws_.status = "Ошибка";
          appendTextLocked("error: " + err, true);
        } else if (!gotR && !gotB) {
          ws_.status = "Остановлено";
        }
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
  }
}

void Session::finishSingleLocked(csolve::RunResult r) {
  result_ = std::move(r);
  batchResult_.reset();
  lastSingleFigures_.clear();
  ws_.status = "Расчёт завершён";
  std::ostringstream out, err;
  csolve::Console con(out, err, false);
  try {
    const csolve::Args norm =
        csolve::app::autoSaveSingle(*result_, ws_.args, lastSingleFigures_, con);
    ws_.args.plotFormat = norm.plotFormat;
  } catch (const std::exception& e) {
    appendLogLocked("Не удалось сохранить результат: " + std::string(e.what()),
                    true);
  }
  appendTextLocked(out.str(), false);
  appendTextLocked(err.str(), true);
}

void Session::finishBatchLocked(csolve::BatchResult b) {
  batchResult_ = std::move(b);
  result_.reset();
  lastSingleFigures_.clear();
  ws_.status = "Batch завершён";
  if (!ws_.batchReport || !batchResult_->report.has_value()) return;

  fs::path dir = batchResult_->outDir.empty() ? fs::path(".")
                                              : fs::path(batchResult_->outDir);
  const fs::path file =
      dir / (ws_.batchReportOdt ? "batch_report.odt" : "batch_report.docx");
  std::ostringstream out, err;
  csolve::Console con(out, err, false);
  try {
    const std::string text = consoleLogTextLocked(false);
    const std::string warn = consoleLogTextLocked(true);
    csolve::app::writeBatchReport(*batchResult_, toUtf8(file), text, warn, con);
  } catch (const std::exception& e) {
    appendLogLocked("Не удалось сохранить отчёт batch: " +
                        std::string(e.what()),
                    true);
  }
  appendTextLocked(out.str(), false);
  appendTextLocked(err.str(), true);
}

// ---- state --------------------------------------------------------------

Json Session::state() {
  std::lock_guard<std::mutex> lk(mu_);
  // The same workspace document the desktop and the browser autosave use
  // (plan §3.7), without the view-only "ui" section. The key set is fixed:
  // args, measurement, batch, flags, paths, raw markers, batchDirty,
  // status, error.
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
    ws_.status = "JSON загружен";
    appendLogLocked("JSON загружен: " + path, false);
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
    ws_.status = "JSON сохранён";
    appendLogLocked("JSON сохранён: " + path, false);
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
    ws_.status = "Batch-профиль загружен";
    appendLogLocked("Batch загружен: " + path, false);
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
    ws_.status = "Batch-профиль сохранён";
    appendLogLocked("Batch сохранён: " + path, false);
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
    ws_.status = "JSON применён";
    appendLogLocked("JSON применён: " + disp, false);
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
    ws_.status = "Batch-текст применён";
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
    for (std::string& w : warnings) appendLogLocked(std::move(w), true);
    ws_.args = a;
    ws_.batchMode = false;
    jobDrained_ = false;
    ws_.status = "Расчёт запущен";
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
  if (haveText) {
    const std::string text = (ws_.batchRaw || !ws_.batchLoaded)
                                 ? batchText_
                                 : csolve::batchText(ws_.batch);
    try {
      std::error_code ec;
      const fs::path tmp =
          fs::temp_directory_path(ec) / "csolve_web_batch.txt";
      writeFile(tmp, text);
      a.batch = toUtf8(tmp);
    } catch (const std::exception& e) {
      err = e.what();
      return;
    }
  } else {
    a.batch = ws_.batchPath;
  }
  for (std::string& w : csolve::app::prepareBatchArgs(a, ws_.batchReport))
    warnings.push_back(std::move(w));
  for (std::string& w : warnings) appendLogLocked(std::move(w), true);

  ws_.args = a;
  ws_.batchMode = true;
  jobDrained_ = false;
  ws_.status = "Batch запущен";
  ws_.error.clear();
  result_.reset();
  batchResult_.reset();
  lastSingleFigures_.clear();
  job_.startBatch(ws_.args);
}

void Session::cancel() { job_.cancel(); }

void Session::clearLog() {
  std::lock_guard<std::mutex> lk(mu_);
  log_.clear();
  logBase_ = logTotal_;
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
  o["status"] = ws_.status;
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
  Json o = Json::object();
  o["seq"] = static_cast<double>(logTotal_);
  Json lines = Json::array();
  for (std::size_t i = 0; i < log_.size(); ++i) {
    const std::size_t seq = logBase_ + i;
    if (seq < since) continue;
    Json line = Json::object();
    line["seq"] = static_cast<double>(seq);
    line["text"] = log_[i].text;
    line["warning"] = log_[i].warning;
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
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultJson(*result_, ws_.args, path, outcome);
    appendLogLocked("Результат JSON: " + path, false);
    ws_.status = "JSON результата сохранён";
    Json o = Json::object();
    o["path"] = path;
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

Json Session::exportPlots(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  try {
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultPlots(*result_, ws_.args, path, outcome);
    appendTextLocked(outcome.out, false);
    appendTextLocked(outcome.err, true);
    if (!outcome.saved) appendLogLocked("Графики не сохранены: " + path, true);
    ws_.status = outcome.saved ? "Графики сохранены" : ws_.status;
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
  std::lock_guard<std::mutex> lk(mu_);
  if (!result_) {
    err = "Нет результата";
    return Json();
  }
  try {
    const std::string logText = consoleLogTextLocked(false);
    const std::string warnText = consoleLogTextLocked(true);
    csolve::app::ExportOutcome outcome;
    csolve::app::exportResultReport(*result_, ws_.args, path, lastSingleFigures_,
                                    logText, warnText, outcome);
    appendTextLocked(outcome.out, false);
    appendTextLocked(outcome.err, true);
    ws_.status = "Отчёт сохранён";
    Json o = Json::object();
    o["path"] = path;
    return o;
  } catch (const std::exception& e) {
    err = e.what();
    return Json();
  }
}

Json Session::exportBatchReport(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (!batchResult_ || !batchResult_->report.has_value()) {
    err = "Нет данных batch для отчёта";
    return Json();
  }
  try {
    std::string file = path;
    if (file.empty())
      file = ws_.batchReportOdt ? "batch_report.odt" : "batch_report.docx";
    const std::string logText = consoleLogTextLocked(false);
    const std::string warnText = consoleLogTextLocked(true);
    csolve::app::ExportOutcome outcome;
    csolve::app::exportBatchReportDoc(*batchResult_, file, logText, warnText,
                                      outcome);
    appendTextLocked(outcome.out, false);
    appendTextLocked(outcome.err, true);
    ws_.status = "Отчёт batch сохранён";
    appendLogLocked("Отчёт batch: " + file, false);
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
  } catch (...) {
    // A corrupt state file must not prevent the server from starting.
  }
}

void Session::saveState() {
  try {
    writeFile(statePath(), csolve::app::workspaceJsonText(ws_));
  } catch (...) {
  }
}

void Session::saveStateNow() {
  std::lock_guard<std::mutex> lk(mu_);
  saveState();
}

}  // namespace webui
