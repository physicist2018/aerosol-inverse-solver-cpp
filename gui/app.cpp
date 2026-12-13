// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.hpp"

#include "app_detail.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "common.hpp"
#include "console.hpp"
#include "mixture.hpp"
#include "parallel.hpp"
#include "plot.hpp"
#include "plot_views.hpp"
#include "process_memory.hpp"
#include "settings.hpp"

namespace gui {

namespace fs = std::filesystem;

const char* stageName(csolve::Stage s) {
  switch (s) {
    case csolve::Stage::Prepare:
      return "Подготовка таблиц";
    case csolve::Stage::Design:
      return "Построение матриц";
    case csolve::Stage::Scan:
      return "Сканирование решений";
    case csolve::Stage::Output:
      return "Расчёт результатов";
    case csolve::Stage::Spectra:
      return "Спектры";
    case csolve::Stage::Done:
      return "Готово";
  }
  return "";
}

std::string readTextFile(const std::string& path) {
  std::ifstream in(pathFromUtf8(path), std::ios::binary);
  if (!in) throw std::runtime_error("failed to open file: " + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void writeTextFile(const std::string& path, const std::string& text) {
  // Write to a temporary file and rename, so a crash or disk-full cannot
  // corrupt an existing document.
  const fs::path finalPath = pathFromUtf8(path);
  fs::path tmpPath = finalPath;
  tmpPath += ".tmp";
  std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("failed to open file for writing: " + path);
  out << text;
  out.close();
  if (!out) {
    std::error_code ec;
    fs::remove(tmpPath, ec);
    throw std::runtime_error("failed to write file: " + path);
  }
  std::error_code ec;
  fs::rename(tmpPath, finalPath, ec);
  if (ec) {
    std::error_code ecRemove;
    fs::remove(tmpPath, ecRemove);
    throw std::runtime_error("failed to replace file: " + path + ": " +
                             ec.message());
  }
}

int typeIndex(const std::string& type) {
  static const char* types[] = {"sphere",          "spheroid",
                                "agglomerate",     "agglomerate-cs",
                                "sphere+spheroid", "sphere+agglomerate"};
  for (int i = 0; i < IM_ARRAYSIZE(types); ++i)
    if (type == types[i]) return i;
  return 2;
}

std::string batchColumnName(const csolve::BatchChannel& ch) {
  if (!ch.name.empty()) return ch.name;
  return std::string(ch.kind == csolve::ChKind::Beta ? "b" : "a") +
         csolve::formatG6(ch.wlUm * 1e3);
}

// Path input with a trailing "…" button. ImGui draws an InputText label to the
// right of the frame, so the frame width must reserve room for the label, the
// button and the spacing between them. Without that reservation the label and
// button are pushed outside a narrow panel (the button disappears completely
// with the wider default font on Windows). On very narrow panels the label
// moves above the field so the button stays visible. Returns true when the
// browse button was pressed.
bool pathField(const char* label, std::string* value, const char* id) {
  const ImGuiStyle& style = ImGui::GetStyle();
  const float buttonW = ImGui::GetFrameHeight();
  const float reserve = style.ItemInnerSpacing.x + ImGui::CalcTextSize(label).x +
                        style.ItemSpacing.x + buttonW;
  const std::string buttonId = std::string("…##") + id;
  const float avail = ImGui::GetContentRegionAvail().x;

  if (avail >= reserve + 96.0f) {
    ImGui::SetNextItemWidth(-reserve);
    ImGui::InputText(label, value);
  } else {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-(style.ItemSpacing.x + buttonW));
    ImGui::InputText((std::string("##") + id).c_str(), value);
  }
  ImGui::SameLine();
  return ImGui::Button(buttonId.c_str(), ImVec2(buttonW, 0));
}

// Tooltip for the menu item submitted just above. Disabled items only report
// hovering with ImGuiHoveredFlags_AllowWhenDisabled.
void menuItemHint(bool available, const char* hint, const char* disabledHint) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("%s", available ? hint : disabledHint);
}

App::App(bool loadSettings) {
  args_.noPlot = true;  // the GUI draws plots itself; batch file plots opt-in
  args_.plotting = "internal";
  args_.plotFormat = "svg";
  jsonText_ = csolve::measurementJsonText(input_);
  if (loadSettings) loadSettingsFromDisk();
}

void App::shutdown() {
  job_.join();
  saveSettingsToDisk();
}

void App::loadSettingsFromDisk() {
  GuiSettings s;
  s.args = args_;
  s.input = input_;
  s.demo = demo_;
  s.batchMode = batchMode_;
  s.jsonPath = jsonPath_;
  s.batchPath = batchPath_;
  s.distLogY = distLogY_;
  s.coefLogY = coefLogY_;
  s.showBest = showBest_;
  s.showCond = showCond_;
  s.logAutoScroll = logAutoScroll_;
  s.maxBest = maxBest_;
  s.selectedSolution = selectedSolution_;
  s.selectedAlt = selectedAlt_;
  s.selectedM = selectedM_;
  s.batchReport = batchReport_;
  s.batchReportOdt = batchReportOdt_;

  std::string error;
  if (!loadSettings(s, &error)) {
    if (!error.empty())
      addLog("Не удалось загрузить настройки: " + error, true);
    return;
  }

  args_ = s.args;
  input_ = s.input;
  for (csolve::Channel& ch : input_.channels) {
    ch.tab = nullptr;
    if (!(ch.refWlUm > 0.0)) ch.refWlUm = csolve::kTableRefWlUm;
    if (!(ch.cbackScale > 0.0)) ch.cbackScale = 1.0;
  }
  if (input_.g1.size() < input_.channels.size())
    input_.g1.resize(input_.channels.size(), 0.0);
  if (input_.depVal.size() < input_.depWl.size())
    input_.depVal.resize(input_.depWl.size(),
                         std::numeric_limits<double>::quiet_NaN());

  demo_ = s.demo;
  batchMode_ = s.batchMode;
  batchReport_ = s.batchReport;
  batchReportOdt_ = s.batchReportOdt;
  jsonPath_ = s.jsonPath;
  batchPath_ = s.batchPath;
  if (jsonPath_.empty()) jsonPath_ = args_.data;
  if (batchPath_.empty()) batchPath_ = args_.batch;
  args_.data = jsonPath_;
  args_.batch = batchPath_;

  distLogY_ = s.distLogY;
  coefLogY_ = s.coefLogY;
  showBest_ = s.showBest;
  showCond_ = s.showCond;
  logAutoScroll_ = s.logAutoScroll;
  maxBest_ = s.maxBest;
  selectedSolution_ = s.selectedSolution;
  selectedAlt_ = s.selectedAlt;
  selectedM_ = s.selectedM;

  jsonText_ = csolve::measurementJsonText(input_);

  if (!batchPath_.empty()) {
    try {
      const std::string text = readTextFile(batchPath_);
      batchInput_ = csolve::parseBatchText(text, batchPath_);
      batchLoaded_ = true;
      batchText_ = text;
    } catch (const std::exception& e) {
      addLog("Не удалось восстановить batch-профиль: " +
                 std::string(e.what()),
             true);
    }
  }

  if (!demo_ && input_.channels.empty() && !jsonPath_.empty()) {
    try {
      const std::string text = readTextFile(jsonPath_);
      input_ = csolve::parseJsonInput(text, jsonPath_);
      jsonText_ = csolve::measurementJsonText(input_);
    } catch (const std::exception& e) {
      addLog("Не удалось восстановить JSON измерений: " +
                 std::string(e.what()),
             true);
    }
  }

  addLog("Настройки восстановлены");
}

void App::saveSettingsToDisk() {
  if (selfTest_) return;
  GuiSettings s;
  s.args = args_;
  s.input = input_;
  s.demo = demo_;
  s.batchMode = batchMode_;
  s.jsonPath = jsonPath_;
  s.batchPath = batchPath_;
  s.distLogY = distLogY_;
  s.coefLogY = coefLogY_;
  s.showBest = showBest_;
  s.showCond = showCond_;
  s.logAutoScroll = logAutoScroll_;
  s.maxBest = maxBest_;
  s.selectedSolution = selectedSolution_;
  s.selectedAlt = selectedAlt_;
  s.selectedM = selectedM_;
  s.batchReport = batchReport_;
  s.batchReportOdt = batchReportOdt_;
  s.args.data = jsonPath_;
  s.args.batch = batchPath_;

  std::string error;
  if (!saveSettings(s, &error)) {
    if (!settingsErrorLogged_) {
      addLog("Не удалось сохранить настройки: " + error, true);
      settingsErrorLogged_ = true;
    }
  } else {
    settingsErrorLogged_ = false;
  }
}

void App::startSelfTest() {
  selfTest_ = true;
  batchMode_ = false;
  demo_ = true;
  args_.type = "agglomerate";
  args_.nr0 = 2;
  args_.nr1 = 2;
  args_.ngamma = 1;
  args_.nrOut = 5;
  args_.spectra = false;
  args_.noPlot = true;
  startSingle();
}

bool App::selfTestFinished() const {
  return selfTest_ && !job_.running() && jobDrained_ &&
         (result_.has_value() || !error_.empty());
}

void App::setFontWarning(const std::string& text) {
  if (!text.empty()) addLog(text, true);
}

void App::addLog(std::string text, bool warning) {
  log_.push_back(LogLine{std::move(text), warning});
  while (log_.size() > 5000) log_.pop_front();
}

void App::setError(const std::string& text) {
  error_ = text;
  errorPopup_ = true;
  status_ = "Ошибка";
  addLog("error: " + text, true);
}

void App::drainJob() {
  for (LogLine& line : job_.takeLog()) log_.push_back(std::move(line));
  while (log_.size() > 5000) log_.pop_front();

  if (!job_.finished() || jobDrained_) return;
  job_.joinIfDone();
  bool got = false;
  // The editors (JSON / batch file) are left alone: a finished run must not
  // pull the user out of them. Same rule as in the web UI.
  const bool inEditor =
      activeTab_ == ResultTab::Json || activeTab_ == ResultTab::BatchFile;
  if (auto r = job_.takeResult()) {
    result_ = std::move(r);
    batchResult_.reset();
    selectedSolution_ = 0;
    status_ = "Расчёт завершён";
    got = true;
    if (!inEditor) selectTab_ = ResultTab::Dist;
    if (!selfTest_) saveSingleResult();
  }
  if (auto b = job_.takeBatchResult()) {
    batchResult_ = std::move(b);
    result_.reset();
    lastSingleFigures_.clear();
    selectedAlt_ = 0;
    status_ = "Batch завершён";
    got = true;
    if (!inEditor) selectTab_ = ResultTab::Batch;
    if (!selfTest_ && batchReport_) {
      const fs::path dir = batchResult_->outDir.empty()
                                 ? fs::path(".")
                                 : pathFromUtf8(batchResult_->outDir);
      exportBatchReportResult(
          pathToUtf8(dir / pathFromUtf8(batchReportFileName())));
    }
  }
  const std::string err = job_.error();
  if (!err.empty()) setError(err);
  if (!got && err.empty()) status_ = "Остановлено";
  jobDrained_ = true;
}

void App::draw() {
  drainJob();

  // Periodic save protects against Cmd+Q / forced termination, where the
  // shutdown path may not run. A normal exit still saves in shutdown().
  const double now = csolve::nowSec();
  if (now - lastSettingsSave_ >= 2.0) {
    saveSettingsToDisk();
    lastSettingsSave_ = now;
  }

  if (!ImGui::GetIO().WantTextInput) {
    if (ImGui::IsKeyPressed(ImGuiKey_F5) && !job_.running()) {
      if (batchMode_)
        startBatch();
      else
        startSingle();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && job_.running()) job_.cancel();
  }

  drawParameters();
  drawResults();
  drawLog();
}

void App::drawMenuBar() {
  if (!ImGui::BeginMainMenuBar()) return;

  if (ImGui::BeginMenu("Файл")) {
    if (ImGui::MenuItem("Открыть JSON измерений…")) {
      pending_ = PendingDialog::OpenJson;
      dialog_.open(FileDialog::Mode::OpenFile, "Открыть JSON измерений",
                   {".json"}, jsonPath_);
    }
    if (ImGui::MenuItem("Сохранить JSON измерений…")) {
      pending_ = PendingDialog::SaveJson;
      dialog_.open(FileDialog::Mode::SaveFile, "Сохранить JSON измерений",
                   {".json"},
                   jsonPath_.empty() ? "measurements.json" : jsonPath_);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Открыть batch-профиль…")) {
      pending_ = PendingDialog::OpenBatch;
      dialog_.open(FileDialog::Mode::OpenFile, "Открыть batch-профиль",
                   {".txt"}, batchPath_);
    }
    if (ImGui::MenuItem("Сохранить batch-профиль…")) {
      pending_ = PendingDialog::SaveBatch;
      dialog_.open(FileDialog::Mode::SaveFile, "Сохранить batch-профиль",
                   {".txt"},
                   batchPath_.empty() ? "profile.txt" : batchPath_);
    }
    ImGui::Separator();
    const bool hasSingle = result_.has_value();
    const bool hasBatchReport =
        batchResult_.has_value() && batchResult_->report.has_value();
    if (ImGui::MenuItem("Экспорт JSON (одиночный)…", nullptr, false, hasSingle)) {
      pending_ = PendingDialog::ExportJson;
      dialog_.open(FileDialog::Mode::SaveFile, "Экспорт результата JSON",
                   {".json"}, "result.json");
    }
    menuItemHint(
        hasSingle,
        "Сохраняет решение последнего одиночного расчёта (распределение, "
        "моменты, коэффициенты) в JSON.",
        "Недоступно: сначала выполните одиночный расчёт.");
    if (ImGui::MenuItem("Экспорт графиков SVG (одиночный)…", nullptr, false,
                        hasSingle)) {
      pending_ = PendingDialog::ExportPlots;
      dialog_.open(FileDialog::Mode::SaveFile, "Экспорт графиков SVG",
                   {".svg"}, "result.svg");
    }
    menuItemHint(
        hasSingle,
        "Сохраняет график одиночного расчёта в выбранный файл SVG.",
        "Недоступно: сначала выполните одиночный расчёт.");
    if (ImGui::MenuItem("Экспорт отчёта .docx/.odt (одиночный)…", nullptr,
                        false, hasSingle)) {
      pending_ = PendingDialog::ExportReport;
      dialog_.open(FileDialog::Mode::SaveFile, "Экспорт отчёта",
                   {".docx", ".odt"}, "report.docx");
    }
    menuItemHint(
        hasSingle,
        "Формирует отчёт .docx/.odt по одиночному расчёту: таблицы, графики "
        "и лог.",
        "Недоступно: сначала выполните одиночный расчёт.");
    if (ImGui::MenuItem("Экспорт отчёта batch (.docx/.odt)…", nullptr, false,
                        hasBatchReport)) {
      pending_ = PendingDialog::ExportBatchReport;
      dialog_.open(FileDialog::Mode::SaveFile, "Экспорт отчёта batch",
                   {".docx", ".odt"}, batchReportFileName());
    }
    menuItemHint(
        hasBatchReport,
        "Формирует отчёт .docx/.odt по последнему batch-расчёту (таблицы по "
        "высотам, сводные и повершинные графики).",
        "Недоступно: сначала выполните batch-расчёт.");
    if (!hasSingle && !hasBatchReport) {
      ImGui::Separator();
      ImGui::TextDisabled("Экспорт станет доступен после расчёта");
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Выход")) quit_ = true;
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Расчёт")) {
    if (ImGui::MenuItem("Одиночный расчёт", "F5", !batchMode_, !job_.running())) {
      batchMode_ = false;
      startSingle();
    }
    if (ImGui::MenuItem("Batch-расчёт", nullptr, batchMode_, !job_.running())) {
      batchMode_ = true;
      startBatch();
    }
    if (ImGui::MenuItem("Отмена", "Esc", false, job_.running())) job_.cancel();
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Вид")) {
    if (ImGui::MenuItem("Сбросить раскладку")) resetLayout_ = true;
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Справка")) {
    if (ImGui::MenuItem("О программе")) aboutPopup_ = true;
    ImGui::EndMenu();
  }

  drawMemoryIndicator();

  ImGui::EndMainMenuBar();
}

void App::resetMemoryPeak() {
  memBytes_ = processMemoryBytes();
  memPeak_ = memBytes_;
  memSampleTime_ = csolve::nowSec();
}

void App::drawMemoryIndicator() {
  const double now = csolve::nowSec();
  if (memBytes_ == 0 || now - memSampleTime_ >= 0.25) {
    const std::size_t bytes = processMemoryBytes();
    if (bytes != 0) {
      memBytes_ = bytes;
      if (bytes > memPeak_) memPeak_ = bytes;
    }
    memSampleTime_ = now;
  }
  if (memBytes_ == 0) return;

  const std::string cur = formatMemoryBytes(memBytes_);
  const std::string peak = formatMemoryBytes(memPeak_);
  const int threads = csolve::resolveJobs(args_.jobs);
  const int active = csolve::activeWorkerCount();
  const char* autoTag = args_.jobs == 0 ? "(авто)" : "";
  char threadsText[48];
  std::snprintf(threadsText, sizeof(threadsText), "%d из %d%s", active, threads,
                autoTag);
  char text[192];
  std::snprintf(text, sizeof(text), "Потоки: %s  |  Память: %s (пик %s)",
                threadsText, cur.c_str(), peak.c_str());

  const ImGuiStyle& style = ImGui::GetStyle();
  const float width = ImGui::CalcTextSize(text).x + style.ItemSpacing.x;
  const float lastEnd = ImGui::GetItemRectMax().x;
  float x = ImGui::GetWindowWidth() - width - style.WindowPadding.x;
  if (x < lastEnd + style.ItemSpacing.x) x = lastEnd + style.ItemSpacing.x;
  ImGui::SameLine(x);

  constexpr std::size_t kGiB = 1024ull * 1024ull * 1024ull;
  ImVec4 color(0.55f, 0.78f, 0.55f, 1.0f);
  if (memBytes_ >= 2 * kGiB)
    color = ImVec4(0.95f, 0.40f, 0.35f, 1.0f);
  else if (memBytes_ >= kGiB)
    color = ImVec4(0.95f, 0.75f, 0.30f, 1.0f);

  ImGui::TextColored(color, "%s", text);
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(
        "Рабочих потоков решателя сейчас: %d, всего: %d (0 в настройках = авто)\n"
        "Память процесса (рабочий набор / RSS)\n"
        "Текущая: %s\n"
        "Пиковая с начала последнего расчёта: %s\n"
        "Обновляется несколько раз в секунду",
        active, threads, cur.c_str(), peak.c_str());
}

}  // namespace gui
