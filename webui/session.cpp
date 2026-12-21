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
#include "json.hpp"
#include "mixture.hpp"
#include "parallel.hpp"
#include "plot.hpp"
#include "process_memory.hpp"
#include "settings.hpp"
#include "state_json.hpp"
#include "tasks.hpp"
#include "view_model.hpp"

namespace fs = std::filesystem;

namespace webui {

namespace {

std::string toUtf8(const fs::path& p) {
  const std::u8string u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

const char* stageName(csolve::Stage s) {
  switch (s) {
    case csolve::Stage::Prepare:
      return "Подготовка";
    case csolve::Stage::Design:
      return "Построение матриц";
    case csolve::Stage::Scan:
      return "Перебор решений";
    case csolve::Stage::Output:
      return "Профиль";
    case csolve::Stage::Spectra:
      return "Спектры";
    default:
      return "Готово";
  }
}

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

fs::path statePath() { return gui::configDir() / "web-state.json"; }

}  // namespace

Session::Session(bool restoreState) {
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
  log_.push_back(gui::LogLine{std::move(text), warning});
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
  for (const gui::LogLine& line : log_) {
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
      for (gui::LogLine& line : job_.takeLog())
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
          error_ = err;
          status_ = "Ошибка";
          appendTextLocked("error: " + err, true);
        } else if (!gotR && !gotB) {
          status_ = "Остановлено";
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
  status_ = "Расчёт завершён";
  std::ostringstream out, err;
  csolve::Console con(out, err, false);
  try {
    const csolve::Args norm =
        csolve::app::autoSaveSingle(*result_, args_, lastSingleFigures_, con);
    args_.plotFormat = norm.plotFormat;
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
  status_ = "Batch завершён";
  if (!batchReport_ || !batchResult_->report.has_value()) return;

  fs::path dir = batchResult_->outDir.empty() ? fs::path(".")
                                              : fs::path(batchResult_->outDir);
  const fs::path file =
      dir / (batchReportOdt_ ? "batch_report.odt" : "batch_report.docx");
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
  Json o = Json::object();
  o["args"] = argsToJson(args_);
  o["measurement"] = measurementToJson(input_);
  o["batch"] = batchToJson(batchInput_);
  o["demo"] = demo_;
  o["batchMode"] = batchMode_;
  o["batchReport"] = batchReport_;
  o["batchReportOdt"] = batchReportOdt_;
  o["jsonPath"] = jsonPath_;
  o["batchPath"] = batchPath_;
  o["jsonRaw"] = jsonRaw_;
  o["batchRaw"] = batchRaw_;
  o["batchLoaded"] = batchLoaded_;
  o["batchDirty"] = batchDirty_;
  o["status"] = status_;
  o["error"] = error_;
  return o;
}

void Session::patchArgs(const Json& patch, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  applyArgs(patch, args_);
}

void Session::setMeasurement(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  input_ = measurementFromJson(j);
  demo_ = input_.channels.empty() ? demo_ : false;
}

void Session::setBatch(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  batchInput_ = batchFromJson(j);
  batchLoaded_ = true;
  batchDirty_ = true;
}

void Session::setFlags(const Json& j, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  (void)err;
  demo_ = j.boolOr("demo", demo_);
  batchMode_ = j.boolOr("batchMode", batchMode_);
  batchReport_ = j.boolOr("batchReport", batchReport_);
  batchReportOdt_ = j.boolOr("batchReportOdt", batchReportOdt_);
  jsonPath_ = j.strOr("jsonPath", jsonPath_);
  batchPath_ = j.strOr("batchPath", batchPath_);
  jsonRaw_ = j.boolOr("jsonRaw", jsonRaw_);
  batchRaw_ = j.boolOr("batchRaw", batchRaw_);
}

void Session::setDemo(bool demo) {
  std::lock_guard<std::mutex> lk(mu_);
  demo_ = demo;
}

void Session::loadMeasurementFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text = readFile(path);
    if (text.empty())
      throw std::runtime_error("файл не найден или пуст: " + path);
    input_ = csolve::parseJsonInput(text, path);
    demo_ = false;
    jsonPath_ = path;
    args_.data = path;
    status_ = "JSON загружен";
    appendLogLocked("JSON загружен: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::saveMeasurementFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text =
        jsonRaw_ ? jsonText_ : csolve::measurementJsonText(input_);
    writeFile(path, text);
    jsonPath_ = path;
    args_.data = path;
    status_ = "JSON сохранён";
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
    batchInput_ = csolve::parseBatchText(text, path);
    batchLoaded_ = true;
    batchDirty_ = false;
    batchRaw_ = false;
    batchPath_ = path;
    batchText_ = text;
    args_.batch = path;
    status_ = "Batch-профиль загружен";
    appendLogLocked("Batch загружен: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::saveBatchFile(const std::string& path, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    const std::string text = (batchRaw_ || !batchLoaded_)
                                 ? batchText_
                                 : csolve::batchText(batchInput_);
    writeFile(path, text);
    batchPath_ = path;
    args_.batch = path;
    status_ = "Batch-профиль сохранён";
    appendLogLocked("Batch сохранён: " + path, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

void Session::parseMeasurementText(const std::string& text,
                                   const std::string& disp, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    input_ = csolve::parseJsonInput(text, disp);
    demo_ = false;
    status_ = "JSON применён";
    appendLogLocked("JSON применён: " + disp, false);
  } catch (const std::exception& e) {
    err = e.what();
  }
}

std::string Session::measurementText() {
  std::lock_guard<std::mutex> lk(mu_);
  return csolve::measurementJsonText(input_);
}

void Session::parseBatchText(const std::string& text, const std::string& disp,
                             std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  try {
    batchInput_ = csolve::parseBatchText(text, disp);
    batchLoaded_ = true;
    batchDirty_ = false;
    batchText_ = text;
    status_ = "Batch-текст применён";
  } catch (const std::exception& e) {
    err = e.what();
  }
}

std::string Session::batchTextOut() {
  std::lock_guard<std::mutex> lk(mu_);
  return batchLoaded_ || !batchText_.empty() ? csolve::batchText(batchInput_)
                                             : batchText_;
}

// ---- run ----------------------------------------------------------------

void Session::startRun(bool batch, std::string& err) {
  std::lock_guard<std::mutex> lk(mu_);
  if (job_.running()) {
    err = "Расчёт уже выполняется";
    return;
  }
  csolve::Args a = args_;
  csolve::app::normalizeArgs(a);

  std::vector<std::string> warnings;
  try {
    for (std::string& w :
         csolve::validateArgs(a, !a.tables.empty(), a.sphereFracSet))
      warnings.push_back(std::move(w));
  } catch (const std::exception& e) {
    err = e.what();
    return;
  }
  if (!a.tables.empty() && csolve::isMixedType(a.type)) {
    err = "Смесь sphere+... несовместима с внешним каталогом таблиц";
    return;
  }

  if (!batch) {
    if (!demo_ && input_.channels.empty()) {
      err = "Нет измеренных каналов: заполните редактор JSON";
      return;
    }
    for (std::string& w : warnings) appendLogLocked(std::move(w), true);
    args_ = a;
    batchMode_ = false;
    jobDrained_ = false;
    status_ = "Расчёт запущен";
    error_.clear();
    // Drop any previous results immediately: a new run invalidates every tab.
    result_.reset();
    batchResult_.reset();
    lastSingleFigures_.clear();
    job_.startSingle(args_, input_, demo_);
    return;
  }

  const bool haveText = batchLoaded_ || !batchText_.empty();
  if (!haveText && batchPath_.empty()) {
    err = "Не выбран batch-профиль";
    return;
  }
  if (haveText) {
    const std::string text = (batchRaw_ || !batchLoaded_)
                                 ? batchText_
                                 : csolve::batchText(batchInput_);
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
    a.batch = batchPath_;
  }
  for (std::string& w : csolve::app::prepareBatchArgs(a, batchReport_))
    warnings.push_back(std::move(w));
  for (std::string& w : warnings) appendLogLocked(std::move(w), true);

  args_ = a;
  batchMode_ = true;
  jobDrained_ = false;
  status_ = "Batch запущен";
  error_.clear();
  result_.reset();
  batchResult_.reset();
  lastSingleFigures_.clear();
  job_.startBatch(args_);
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
  o["stage"] = stageName(p.stage);
  o["fraction"] = p.fraction;
  o["message"] = p.message;
  o["status"] = status_;
  o["error"] = error_;
  o["memory"] = static_cast<double>(gui::processMemoryBytes());
  o["threads"] = static_cast<double>(csolve::resolveJobs(args_.jobs));
  o["activeWorkers"] = static_cast<double>(csolve::activeWorkerCount());
  o["hasSingle"] = result_.has_value();
  o["hasBatch"] = batchResult_.has_value();
  o["batchMode"] = batchMode_;
  o["demo"] = demo_;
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
    csolve::writeJsonResult(path, result_->sols, result_->profile,
                            result_->channels, result_->g1, result_->nonType,
                            args_.sphereFracSet);
    appendLogLocked("Результат JSON: " + path, false);
    status_ = "JSON результата сохранён";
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
    std::ostringstream out, errs;
    csolve::Console con(out, errs, false);
    csolve::Args a = args_;
    a.noPlot = false;
    a.outDir.clear();
    a.out = path;
    a.plotFormat = "svg";
    a.report.clear();
    const auto figures = csolve::exportPlots(*result_, a, con);
    appendTextLocked(out.str(), false);
    appendTextLocked(errs.str(), true);
    std::error_code ec;
    const bool saved = fs::exists(fs::path(path), ec);
    if (!saved) appendLogLocked("Графики не сохранены: " + path, true);
    status_ = saved ? "Графики сохранены" : status_;
    Json o = Json::object();
    o["path"] = path;
    o["saved"] = saved;
    o["figures"] = figures.size();
    Json files = Json::array();
    for (const csolve::ReportFigure& f : figures) files.push(f.path);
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
    std::ostringstream out, errs;
    csolve::Console con(out, errs, false);
    csolve::Args a = args_;
    a.noPlot = false;
    a.report = path;
    a.out.clear();
    a.plotFormat = "svg";
    a.outDir.clear();

    std::vector<csolve::ReportFigure> figures;
    bool reuse = !lastSingleFigures_.empty();
    std::error_code fec;
    for (const csolve::ReportFigure& f : lastSingleFigures_)
      if (!fs::exists(fs::path(f.path), fec)) {
        reuse = false;
        break;
      }
    if (reuse) {
      figures = lastSingleFigures_;
    } else {
      const fs::path parent = fs::path(path).parent_path();
      a.out = toUtf8(parent.empty() ? fs::path("csolve_result.svg")
                                    : parent / "csolve_result.svg");
      figures = csolve::exportPlots(*result_, a, con);
    }
    const std::string logText = consoleLogTextLocked(false);
    const std::string warnText = consoleLogTextLocked(true);
    csolve::exportReport(*result_, a, con, figures, logText, warnText);
    appendTextLocked(out.str(), false);
    appendTextLocked(errs.str(), true);
    status_ = "Отчёт сохранён";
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
    std::ostringstream out, errs;
    csolve::Console con(out, errs, false);
    std::string file = path;
    if (file.empty())
      file = batchReportOdt_ ? "batch_report.odt" : "batch_report.docx";
    const std::string logText = consoleLogTextLocked(false);
    const std::string warnText = consoleLogTextLocked(true);
    csolve::app::writeBatchReport(*batchResult_, file, logText, warnText, con);
    appendTextLocked(out.str(), false);
    appendTextLocked(errs.str(), true);
    status_ = "Отчёт batch сохранён";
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
    Json j = Json::parse(readFile(p));
    if (!j.isObject()) return;
    if (const Json* v = j.find("args")) applyArgs(*v, args_);
    if (const Json* v = j.find("measurement"))
      input_ = measurementFromJson(*v);
    if (const Json* v = j.find("batch")) batchInput_ = batchFromJson(*v);
    demo_ = j.boolOr("demo", demo_);
    batchMode_ = j.boolOr("batchMode", batchMode_);
    batchReport_ = j.boolOr("batchReport", batchReport_);
    batchReportOdt_ = j.boolOr("batchReportOdt", batchReportOdt_);
    jsonPath_ = j.strOr("jsonPath", jsonPath_);
    batchPath_ = j.strOr("batchPath", batchPath_);
    jsonRaw_ = j.boolOr("jsonRaw", jsonRaw_);
    batchRaw_ = j.boolOr("batchRaw", batchRaw_);
    batchLoaded_ = j.boolOr("batchLoaded", batchLoaded_);
  } catch (...) {
    // A corrupt state file must not prevent the server from starting.
  }
}

void Session::saveState() {
  try {
    Json j = Json::object();
    j["args"] = argsToJson(args_);
    j["measurement"] = measurementToJson(input_);
    j["batch"] = batchToJson(batchInput_);
    j["demo"] = demo_;
    j["batchMode"] = batchMode_;
    j["batchReport"] = batchReport_;
    j["batchReportOdt"] = batchReportOdt_;
    j["jsonPath"] = jsonPath_;
    j["batchPath"] = batchPath_;
    j["jsonRaw"] = jsonRaw_;
    j["batchRaw"] = batchRaw_;
    j["batchLoaded"] = batchLoaded_;
    writeFile(statePath(), j.dump(2));
  } catch (...) {
  }
}

void Session::saveStateNow() {
  std::lock_guard<std::mutex> lk(mu_);
  saveState();
}

}  // namespace webui
