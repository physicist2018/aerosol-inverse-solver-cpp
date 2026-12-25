// SPDX-License-Identifier: GPL-3.0-or-later
//
// App view/editor drawing: parameter panel, log, results tabs, modals and the
// JSON / batch text editors. Split out of app.cpp to keep the files small.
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
#include "csolve/core/common.hpp"
#include "csolve/core/console.hpp"
#include "csolve/core/mixture.hpp"
#include "csolve/render/plot.hpp"
#include "plot_views.hpp"
#include "csolve/app/process_memory.hpp"
#include "settings.hpp"
#include "csolve/app/stage_name.hpp"

namespace gui {

namespace {

namespace fs = std::filesystem;

}  // namespace

void App::drawParameters() {
  ImGui::Begin("Параметры");

  int mode = batchMode_ ? 1 : 0;
  const char* modes[] = {"Одиночный", "Batch"};
  if (ImGui::Combo("Режим", &mode, modes, IM_ARRAYSIZE(modes)))
    batchMode_ = (mode == 1);

  if (batchMode_) {
    ImGui::SeparatorText("Batch-профиль");
    if (pathField("Файл", &batchPath_, "batch")) {
      pending_ = PendingDialog::OpenBatch;
      dialog_.open(FileDialog::Mode::OpenFile, "Открыть batch-профиль",
                   {".txt"}, batchPath_);
    }
    ImGui::TextDisabled("Результаты: %s",
                        args_.outDir.empty() ? "текущий каталог"
                                             : args_.outDir.c_str());
    ImGui::InputDouble("Сглаживание по высоте, м", &args_.batchThin, 0.0, 0.0,
                       "%.6g");
    ImGui::Checkbox("Ограничение S = α/β по высоте", &args_.lidarRatioCons);
    if (args_.lidarRatioCons) {
      ImGui::InputDouble("Вес ограничения S", &args_.lidarRatioW, 0.0, 0.0,
                         "%.6g");
      ImGui::InputInt("Итераций S", &args_.lidarRatioIter);
    }
    bool writePlots = !args_.noPlot;
    if (ImGui::Checkbox("Писать графики в файлы", &writePlots))
      args_.noPlot = !writePlots;
    if (ImGui::Checkbox("Сохранять отчёт (.docx/.odt)", &batchReport_) &&
        batchReport_ && args_.noPlot) {
      args_.noPlot = false;
      addLog("Для отчёта включена запись графиков", false);
    }
    if (batchReport_) {
      int rf = batchReportOdt_ ? 1 : 0;
      const char* rfs[] = {".docx", ".odt"};
      if (ImGui::Combo("Формат отчёта", &rf, rfs, IM_ARRAYSIZE(rfs)))
        batchReportOdt_ = rf == 1;
      ImGui::TextDisabled("Отчёт: %s в каталоге результатов",
                          batchReportFileName().c_str());
      if (args_.noPlot)
        ImGui::TextDisabled("Без записи графиков отчёт будет без рисунков");
    }
    if (batchLoaded_) {
      ImGui::Text("Высот: %d; каналов: %d; δ_l: %d", batchInput_.nAlt,
                  batchInput_.nch, batchInput_.ndep);
    } else {
      ImGui::TextDisabled("Профиль не загружен");
    }
  } else {
    ImGui::SeparatorText("Измерения");
    if (ImGui::RadioButton("Демо-данные", demo_)) demo_ = true;
    ImGui::SameLine();
    if (ImGui::RadioButton("Измерения", !demo_)) demo_ = false;
    if (!demo_) {
      ImGui::Text("JSON: %s",
                  jsonPath_.empty() ? "<редактор>" : jsonPath_.c_str());
      ImGui::Text("Каналов: %d", static_cast<int>(input_.channels.size()));
      if (ImGui::Button("Загрузить JSON…")) {
        pending_ = PendingDialog::OpenJson;
        dialog_.open(FileDialog::Mode::OpenFile, "Открыть JSON измерений",
                     {".json"}, jsonPath_);
      }
    }
  }

  ImGui::SeparatorText("Таблицы");
  int ti = typeIndex(args_.type);
  static const char* types[] = {"sphere",          "spheroid",
                                "agglomerate",     "agglomerate-cs",
                                "sphere+spheroid", "sphere+agglomerate"};
  if (ImGui::Combo("Набор", &ti, types, IM_ARRAYSIZE(types))) {
    args_.type = types[ti];
    if (!csolve::isMixedType(args_.type)) args_.sphereFracSet = false;
  }
  if (pathField("Каталог таблиц", &args_.tables, "tables")) {
    pending_ = PendingDialog::TablesDir;
    dialog_.open(FileDialog::Mode::SelectDirectory, "Каталог таблиц", {},
                 args_.tables);
  }
  ImGui::Checkbox("Экстраполяция таблиц", &args_.tableExtrapolate);
  ImGui::InputDouble("Опорная λ таблиц, µm", &args_.tableRefWl, 0.0, 0.0,
                     "%.6g");
  int cbackIdx = args_.tableCback == csolve::CbackConv::Pi4
                     ? 2
                     : (args_.tableCback == csolve::CbackConv::DSigma ? 1 : 0);
  const char* cbackConvs[] = {"авто (по семейству)", "dσ/dΩ", "4π·dσ/dΩ"};
  if (ImGui::Combo("Нормировка Cback", &cbackIdx, cbackConvs,
                   IM_ARRAYSIZE(cbackConvs)))
    args_.tableCback = cbackIdx == 2   ? csolve::CbackConv::Pi4
                        : cbackIdx == 1 ? csolve::CbackConv::DSigma
                                        : csolve::CbackConv::Auto;

  ImGui::SeparatorText("Метод");
  int mi = args_.method == csolve::Method::Monotone ? 0 : 1;
  const char* methods[] = {"monotone", "spline"};
  if (ImGui::Combo("Метод решения", &mi, methods, IM_ARRAYSIZE(methods)))
    args_.method = mi == 0 ? csolve::Method::Monotone : csolve::Method::Spline;
  if (args_.method == csolve::Method::Spline) {
    ImGui::InputInt("Степень B-сплайна", &args_.degree);
    ImGui::InputInt("Базисных функций", &args_.nBasis);
    bool zero = !args_.noZeroBoundary;
    if (ImGui::Checkbox("Нулевые границы", &zero)) args_.noZeroBoundary = !zero;
  } else {
    ImGui::InputInt("Бинов (0 = авто)", &args_.vBins);
  }
  ImGui::BeginDisabled(args_.method == csolve::Method::Spline);
  ImGui::InputInt("Порядок регуляризации", &args_.regOrder);
  ImGui::EndDisabled();
  ImGui::InputInt("Порядок ядра", &args_.kernelOrder);
  int sv = static_cast<int>(args_.solver);
  const char* solvers[] = {"svd", "chol", "qr"};
  if (ImGui::Combo("Решатель МНК", &sv, solvers, IM_ARRAYSIZE(solvers)))
    args_.solver = static_cast<csolve::SolveBackend>(sv);
  ImGui::TextDisabled(
      "chol: нормальные уравнения + Холецкий; qr: ColPiv QR; оба — откат на SVD");

  ImGui::SeparatorText("Окна и γ");
  ImGui::InputDouble("r0 min, µm", &args_.r0Min, 0.0, 0.0, "%.6g");
  ImGui::InputDouble("r0 max, µm", &args_.r0Max, 0.0, 0.0, "%.6g");
  ImGui::InputInt("nr0", &args_.nr0);
  ImGui::InputDouble("r1 min, µm", &args_.r1Min, 0.0, 0.0, "%.6g");
  ImGui::InputDouble("r1 max, µm", &args_.r1Max, 0.0, 0.0, "%.6g");
  ImGui::InputInt("nr1", &args_.nr1);
  ImGui::InputDouble("min r1/r0", &args_.minRatio, 0.0, 0.0, "%.6g");
  ImGui::InputDouble("best (число или доля)", &args_.best, 0.0, 0.0, "%.6g");
  int gs = static_cast<int>(args_.gammaSelect);
  const char* gammas[] = {"fixed", "cv", "err"};
  if (ImGui::Combo("Выбор γ", &gs, gammas, IM_ARRAYSIZE(gammas)))
    args_.gammaSelect = static_cast<csolve::GammaSelect>(gs);
  if (args_.gammaSelect == csolve::GammaSelect::Fixed) {
    ImGui::InputDouble("γ rel", &args_.gammaRel, 0.0, 0.0, "%.6g");
  } else {
    ImGui::InputDouble("log10 γ min", &args_.gammaMin, 0.0, 0.0, "%.6g");
    ImGui::InputDouble("log10 γ max", &args_.gammaMax, 0.0, 0.0, "%.6g");
    ImGui::InputInt("ngamma", &args_.ngamma);
  }
  if (args_.method == csolve::Method::Monotone) {
    args_.nonneg = true;
    ImGui::BeginDisabled();
    bool v = true;
    ImGui::Checkbox("Неотрицательность (monotone)", &v);
    ImGui::EndDisabled();
  } else {
    ImGui::Checkbox("Неотрицательность", &args_.nonneg);
  }
  ImGui::Checkbox("Абсолютные остатки", &args_.absolute);

  ImGui::SeparatorText("Ограничения и спектры");
  ImGui::Checkbox("Сглаживание среднего", &args_.noSmooth);
  ImGui::InputDouble("λ сглаживания", &args_.smoothLam, 0.0, 0.0, "%.6g");
  ImGui::InputDouble("r split, µm", &args_.rSplit, 0.0, 0.0, "%.6g");
  int mk = static_cast<int>(args_.modes);
  const char* mks[] = {"auto", "fit", "stat"};
  if (ImGui::Combo("Моды", &mk, mks, IM_ARRAYSIZE(mks)))
    args_.modes = static_cast<csolve::ModesKind>(mk);
  ImGui::Checkbox("Ограничение δ_l", &args_.depolRatioCons);
  if (args_.depolRatioCons) {
    ImGui::InputDouble("Вес δ_l", &args_.depolRatioW, 0.0, 0.0, "%.6g");
    int dm = static_cast<int>(args_.depolRatioMode);
    const char* dms[] = {"func", "rank"};
    if (ImGui::Combo("Режим δ_l", &dm, dms, IM_ARRAYSIZE(dms)))
      args_.depolRatioMode = static_cast<csolve::DepolMode>(dm);
  }
  ImGui::Checkbox("Спектры", &args_.spectra);
  if (args_.spectra) {
    ImGui::InputInt("Точек спектра", &args_.spectrumPoints);
    ImGui::InputDouble("λ min, нм", &args_.spectrumWlMin, 0.0, 0.0, "%.6g");
    ImGui::InputDouble("λ max, нм", &args_.spectrumWlMax, 0.0, 0.0, "%.6g");
  }

  if (csolve::isMixedType(args_.type)) {
    ImGui::SeparatorText("Смесь sphere + X");
    if (ImGui::Checkbox("Фиксировать долю сфер", &args_.sphereFracSet) &&
        args_.sphereFracSet && !std::isfinite(args_.sphereFrac))
      args_.sphereFrac = 0.5;
    if (args_.sphereFracSet)
      ImGui::InputDouble("Доля сфер", &args_.sphereFrac, 0.0, 0.0, "%.6g");
    ImGui::InputDouble("sfrac min", &args_.sfracMin, 0.0, 0.0, "%.6g");
    ImGui::InputDouble("sfrac max", &args_.sfracMax, 0.0, 0.0, "%.6g");
    ImGui::InputInt("n sfrac", &args_.nSfrac);
  }

  ImGui::SeparatorText("Выход");
  if (pathField("Каталог результатов", &args_.outDir, "outdir")) {
    pending_ = PendingDialog::OutDir;
    dialog_.open(FileDialog::Mode::SelectDirectory, "Каталог результатов", {},
                 args_.outDir);
  }
  ImGui::TextDisabled("Пусто — текущий каталог; используется в одиночном и batch режимах");
  int pf = args_.plotFormat == "pdf" ? 0 : (args_.plotFormat == "png" ? 1 : 2);
  const char* pfs[] = {"pdf", "png", "svg"};
  if (ImGui::Combo("Формат", &pf, pfs, IM_ARRAYSIZE(pfs)))
    args_.plotFormat = pfs[pf];
  ImGui::InputInt("Макс. кривых best", &args_.plotBestLimit);

  ImGui::SeparatorText("Дополнительно");
  ImGui::InputDouble("dx max", &args_.dxMax, 0.0, 0.0, "%.6g");
  ImGui::InputInt("Точек r на выходе", &args_.nrOut);
  ImGui::InputInt("Порядок квадратуры", &args_.quadOrder);
  ImGui::InputDouble("log span", &args_.logSpan, 0.0, 0.0, "%.6g");
  ImGui::InputInt("Потоки (0 = авто)", &args_.jobs);
  if (args_.jobs < 0) args_.jobs = 0;
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(
        "Число рабочих потоков; 0 — по числу ядер, 1 — последовательно");

  ImGui::SeparatorText("Сетка показателя преломления");
  ImGui::InputInt("Точек Im (--nmim, 0=узлы)", &args_.nMIm);
  if (args_.nMIm < 0) args_.nMIm = 0;
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(
        "Число точек Im в лог-сетке для сканирования m.\n"
        "0 = использовать только узловые значения из таблиц (по умолчанию).\n"
        "Положительное значение включает билинейную интерполяцию ядер по\n"
        "четырём соседним узлам (mRe, mIm) для off-grid точек.");
  // mImStep: NaN sentinel is not directly editable through ImGui::InputDouble,
  // so we use a checkbox-toggle on "set" + a numeric input when set, matching
  // the sphereFracSet / sphereFrac pattern.
  static bool mImStepSet = false;
  static double mImStepCached = 1.5;
  if (!std::isfinite(args_.mImStep) && mImStepSet) mImStepSet = false;
  if (std::isfinite(args_.mImStep)) {
    mImStepSet = true;
    mImStepCached = args_.mImStep;
  }
  if (ImGui::Checkbox("Шаг Im log (--mim-step)", &mImStepSet)) {
    if (mImStepSet)
      args_.mImStep = mImStepCached;
    else
      args_.mImStep = std::numeric_limits<double>::quiet_NaN();
  }
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(
        "Лог-шаг Im для сканирования.\n"
        "Взаимоисключающе с --nmim: если задано оба, --nmim игнорируется.\n"
        "Число точек N вычисляется из диапазона imMin..imMax таблицы.\n"
        "Снимите флажок, чтобы вернуться к --nmim (или к узловым значениям).");
  if (mImStepSet) {
    ImGui::SameLine();
    ImGui::PushItemWidth(100);
    if (ImGui::InputDouble("##mImStep", &mImStepCached, 0.0, 0.0, "%.6g"))
      args_.mImStep = mImStepCached;
    ImGui::PopItemWidth();
    if (!(args_.mImStep > 0))
      args_.mImStep = mImStepCached;
  }
  if (demo_) {
    ImGui::Checkbox("Истинное m.real", &args_.hasMReal);
    if (args_.hasMReal)
      ImGui::InputDouble("m.real", &args_.mReal, 0.0, 0.0, "%.6g");
    ImGui::Checkbox("Истинное m.imag", &args_.hasMImag);
    if (args_.hasMImag)
      ImGui::InputDouble("m.imag", &args_.mImag, 0.0, 0.0, "%.6g");
    ImGui::InputDouble("Шум", &args_.noise, 0.0, 0.0, "%.6g");
    ImGui::InputInt("Seed", &args_.seed);
  }

  ImGui::Separator();
  ImGui::BeginDisabled(job_.running());
  if (ImGui::Button(batchMode_ ? "Запустить batch" : "Запустить расчёт",
                    ImVec2(-1, 0))) {
    if (batchMode_)
      startBatch();
    else
      startSingle();
  }
  ImGui::EndDisabled();
  if (job_.running() && ImGui::Button("Отмена", ImVec2(-1, 0))) job_.cancel();
  ImGui::TextWrapped("%s", status_.c_str());

  ImGui::End();
}

void App::drawLog() {
  ImGui::Begin("Лог");
  const csolve::Progress p = job_.progress();
  if (job_.running()) {
    ImGui::Text("Стадия: %s",
                csolve::app::stageName(p.stage, csolve::app::StageNameStyle::Desktop));
    char overlay[64];
    if (p.fraction >= 0.0)
      std::snprintf(overlay, sizeof(overlay), "%.0f%%", p.fraction * 100.0);
    else
      std::snprintf(overlay, sizeof(overlay), "…");
    ImGui::ProgressBar(static_cast<float>(p.fraction >= 0.0 ? p.fraction : 0.0f),
                       ImVec2(-1, 0), overlay);
    if (!p.message.empty()) ImGui::TextDisabled("%s", p.message.c_str());
    if (ImGui::Button("Отменить")) job_.cancel();
  } else {
    ImGui::Text("Статус: %s", status_.c_str());
  }
  ImGui::SameLine();
  ImGui::Checkbox("Автопрокрутка", &logAutoScroll_);
  ImGui::SameLine();
  if (ImGui::Button("Очистить")) log_.clear();

  ImGui::Separator();
  if (ImGui::BeginChild("##log_scroll", ImVec2(0, 0), false,
                        ImGuiWindowFlags_HorizontalScrollbar)) {
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(log_.size()));
    while (clipper.Step()) {
      for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
        const LogLine& line = log_[static_cast<std::size_t>(i)];
        if (line.text.empty()) {
          ImGui::TextUnformatted(" ");
        } else if (line.warning) {
          ImGui::TextColored(ImVec4(1.0f, 0.68f, 0.25f, 1.0f), "%s",
                             line.text.c_str());
        } else {
          ImGui::TextUnformatted(line.text.c_str());
        }
      }
    }
    if (logAutoScroll_) ImGui::SetScrollHereY(1.0f);
  }
  ImGui::EndChild();
  ImGui::End();
}

void App::drawResults() {
  ImGui::Begin("Результаты");
  const auto tabFlags = [this](ResultTab t) {
    return selectTab_ == t ? ImGuiTabItemFlags_SetSelected
                           : ImGuiTabItemFlags_None;
  };
  if (ImGui::BeginTabBar("##result_tabs")) {
    if (ImGui::BeginTabItem("Распределение", nullptr, tabFlags(ResultTab::Dist))) {
      activeTab_ = ResultTab::Dist;
      ImGui::Checkbox("Лог. шкала Y##dist", &distLogY_);
      ImGui::SameLine();
      ImGui::Checkbox("Показывать решения", &showBest_);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(140.0f);
      ImGui::SliderInt("Макс. кривых", &maxBest_, 0, 100);
      if (result_)
        drawDistribution(*result_, distLogY_, showBest_, maxBest_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Коэффициенты", nullptr, tabFlags(ResultTab::Coef))) {
      activeTab_ = ResultTab::Coef;
      ImGui::Checkbox("Лог. шкала Y##coef", &coefLogY_);
      if (result_)
        drawCoefficients(*result_, coefLogY_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Моменты", nullptr, tabFlags(ResultTab::Moments))) {
      activeTab_ = ResultTab::Moments;
      if (result_)
        drawMoments(*result_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("δ_l", nullptr, tabFlags(ResultTab::Depol))) {
      activeTab_ = ResultTab::Depol;
      if (result_)
        drawDepolarization(*result_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Спектры", nullptr, tabFlags(ResultTab::Spectra))) {
      activeTab_ = ResultTab::Spectra;
      if (result_)
        drawSpectra(*result_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Ансамбль", nullptr, tabFlags(ResultTab::Ensemble))) {
      activeTab_ = ResultTab::Ensemble;
      if (result_)
        drawEnsemble(*result_, selectedSolution_);
      else
        ImGui::TextDisabled("Нет результата");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Диагностика", nullptr, tabFlags(ResultTab::Diag))) {
      activeTab_ = ResultTab::Diag;
      if (result_) {
        ImGui::Checkbox("cond (иначе ||A||)", &showCond_);
        drawDiagnostics(*result_, selectedM_, showCond_);
      } else {
        ImGui::TextDisabled("Нет результата");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Batch", nullptr, tabFlags(ResultTab::Batch))) {
      activeTab_ = ResultTab::Batch;
      if (batchResult_) {
        ImGui::Checkbox("Лог. шкала распределения##batch", &distLogY_);
        ImGui::SameLine();
        ImGui::Checkbox("Лог. шкала коэффициентов##batch", &coefLogY_);
        ImGui::SameLine();
        ImGui::Checkbox("Решения", &showBest_);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140.0f);
        ImGui::SliderInt("Макс. кривых##batch", &maxBest_, 0, 100);
        drawBatchTable(*batchResult_, selectedAlt_);
        ImGui::Separator();
        drawBatchAltitude(*batchResult_, selectedAlt_, distLogY_, coefLogY_,
                          showBest_, maxBest_);
        ImGui::Separator();
        if (ImGui::CollapsingHeader("Сводные профили")) {
          drawBatchSummary(*batchResult_);
          drawBatchRefractive(*batchResult_);
        }
        ImGui::Separator();
        ImGui::BeginDisabled(!batchResult_->report.has_value());
        if (ImGui::Button("Сохранить отчёт (.docx/.odt)…")) {
          pending_ = PendingDialog::ExportBatchReport;
          dialog_.open(FileDialog::Mode::SaveFile, "Экспорт отчёта batch",
                       {".docx", ".odt"}, batchReportFileName());
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("Отчёт по последнему batch-расчёту");
      } else {
        ImGui::TextDisabled("Нет результата batch");
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("JSON измерений", nullptr, tabFlags(ResultTab::Json))) {
      activeTab_ = ResultTab::Json;
      drawJsonEditor();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Batch-файл", nullptr, tabFlags(ResultTab::BatchFile))) {
      activeTab_ = ResultTab::BatchFile;
      drawBatchEditor();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  selectTab_.reset();
  drawModals();
  ImGui::End();
}

void App::drawModals() {
  if (aboutPopup_) {
    ImGui::OpenPopup("О программе");
    aboutPopup_ = false;
  }
  if (ImGui::BeginPopupModal("О программе", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("Aerosol Inverse Solver — восстановление распределения частиц");
    ImGui::Separator();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 460.0f);
    ImGui::TextUnformatted(
        "Обращение данных лидарного зондирования: восстановление "
        "распределения аэрозольных частиц по размеру из коэффициентов "
        "обратного рассеяния и ослабления (monotone/B-сплайны, "
        "регуляризация, учёт деполяризации и смесей).");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::TextUnformatted("Автор: к.ф.-м.н. Шмирко К.А. <kshmirko@dvo.ru>");
    ImGui::TextUnformatted(
        "Институт автоматики и процессов управления ДВО РАН");
    ImGui::Spacing();
    ImGui::TextUnformatted("© 2026");
    ImGui::Separator();
    ImGui::TextDisabled("GUI: Dear ImGui / ImPlot; ядро: csolve_core.");
    if (ImGui::Button("Ок")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  drawErrorPopup();
  handleDialogResult();
}

void App::drawJsonEditor() {
  if (ImGui::Button("Загрузить JSON…")) {
    pending_ = PendingDialog::OpenJson;
    dialog_.open(FileDialog::Mode::OpenFile, "Открыть JSON измерений",
                 {".json"}, jsonPath_);
  }
  ImGui::SameLine();
  if (ImGui::Button("Сохранить JSON…")) {
    pending_ = PendingDialog::SaveJson;
    dialog_.open(FileDialog::Mode::SaveFile, "Сохранить JSON измерений",
                 {".json"},
                 jsonPath_.empty() ? "measurements.json" : jsonPath_);
  }
  ImGui::SameLine();
  if (ImGui::Checkbox("Текстовый режим", &jsonRaw_)) {
    if (jsonRaw_)
      refreshJsonText();
    else
      applyJsonText();
  }
  if (jsonRaw_) {
    if (ImGui::Button("Обновить из таблицы")) refreshJsonText();
    ImGui::SameLine();
    if (ImGui::Button("Применить текст")) applyJsonText();
    ImGui::InputTextMultiline("##json_text", &jsonText_, ImVec2(-1, 360));
    ImGui::TextDisabled("Формат: m, backscatter, extinction, depolarization");
    return;
  }

  ImGui::TextUnformatted("Истинный показатель преломления (для демо/справки)");
  ImGui::Checkbox("m.real", &input_.hasMRe);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(160.0f);
  ImGui::InputDouble("##mreal", &input_.mRe, 0.0, 0.0, "%.6g");
  ImGui::Checkbox("m.imag", &input_.hasMIm);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(160.0f);
  ImGui::InputDouble("##mimag", &input_.mIm, 0.0, 0.0, "%.6g");

  input_.g1.resize(input_.channels.size(), 0.0);
  ImGui::SeparatorText("Каналы");
  int removeChannel = -1;
  if (ImGui::BeginTable("##channels", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("Тип");
    ImGui::TableSetupColumn("λ, нм");
    ImGui::TableSetupColumn("Коэффициент");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (int i = 0; i < static_cast<int>(input_.channels.size()); ++i) {
      csolve::Channel& ch = input_.channels[static_cast<std::size_t>(i)];
      const std::string suffix = std::to_string(i);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      int kind = ch.kind == csolve::ChKind::Beta ? 0 : 1;
      const char* kinds[] = {"β", "α"};
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::Combo(("##kind" + suffix).c_str(), &kind, kinds,
                       IM_ARRAYSIZE(kinds)))
        ch.kind = kind == 0 ? csolve::ChKind::Beta : csolve::ChKind::Alpha;
      ImGui::TableNextColumn();
      double wlNm = ch.wlUm * 1e3;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputDouble(("##wl" + suffix).c_str(), &wlNm, 1.0, 10.0,
                             "%.5g"))
        ch.wlUm = wlNm * 1e-3;
      ImGui::TableNextColumn();
      double coef = input_.g1[static_cast<std::size_t>(i)];
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputDouble(("##coef" + suffix).c_str(), &coef, 0.0, 0.0,
                             "%.6g"))
        input_.g1[static_cast<std::size_t>(i)] = coef;
      ImGui::TableNextColumn();
      if (ImGui::Button(("×##rmch" + std::to_string(i)).c_str())) removeChannel = i;
    }
    ImGui::EndTable();
  }
  auto addChannel = [&](csolve::ChKind kind) {
    if (static_cast<int>(input_.channels.size()) >= csolve::kMaxChannels) return;
    csolve::Channel ch;
    ch.kind = kind;
    ch.wlUm = 0.532;
    ch.refWlUm = csolve::kTableRefWlUm;
    input_.channels.push_back(ch);
    input_.g1.push_back(kind == csolve::ChKind::Beta ? 1e-4 : 3e-4);
    demo_ = false;
  };
  if (ImGui::Button("+ β")) addChannel(csolve::ChKind::Beta);
  ImGui::SameLine();
  if (ImGui::Button("+ α")) addChannel(csolve::ChKind::Alpha);
  if (removeChannel >= 0) {
    input_.channels.erase(input_.channels.begin() + removeChannel);
    input_.g1.erase(input_.g1.begin() + removeChannel);
  }

  ImGui::SeparatorText("Деполяризация");
  int removeDep = -1;
  if (ImGui::BeginTable("##depol", 3,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("λ, нм");
    ImGui::TableSetupColumn("δ_l, %");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (int i = 0; i < static_cast<int>(input_.depWl.size()); ++i) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      double wlNm = input_.depWl[static_cast<std::size_t>(i)] * 1e3;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputDouble(("##depwl" + std::to_string(i)).c_str(), &wlNm,
                             1.0, 10.0, "%.5g"))
        input_.depWl[static_cast<std::size_t>(i)] = wlNm * 1e-3;
      ImGui::TableNextColumn();
      double v = i < static_cast<int>(input_.depVal.size())
                     ? input_.depVal[static_cast<std::size_t>(i)]
                     : 0.0;
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputDouble(("##depv" + std::to_string(i)).c_str(), &v, 0.0,
                             0.0, "%.6g")) {
        input_.depVal.resize(input_.depWl.size(), 0.0);
        input_.depVal[static_cast<std::size_t>(i)] = v;
      }
      ImGui::TableNextColumn();
      if (ImGui::Button(("×##rmdep" + std::to_string(i)).c_str())) removeDep = i;
    }
    ImGui::EndTable();
  }
  if (ImGui::Button("+ δ_l")) {
    input_.depWl.push_back(0.532);
    input_.depVal.push_back(0.0);
  }
  if (removeDep >= 0) {
    input_.depWl.erase(input_.depWl.begin() + removeDep);
    if (removeDep < static_cast<int>(input_.depVal.size()))
      input_.depVal.erase(input_.depVal.begin() + removeDep);
  }
  if (!input_.channels.empty()) demo_ = false;
}

void App::drawBatchEditor() {
  if (ImGui::Button("Загрузить batch…")) {
    pending_ = PendingDialog::OpenBatch;
    dialog_.open(FileDialog::Mode::OpenFile, "Открыть batch-профиль", {".txt"},
                 batchPath_);
  }
  ImGui::SameLine();
  if (ImGui::Button("Сохранить batch…")) {
    pending_ = PendingDialog::SaveBatch;
    dialog_.open(FileDialog::Mode::SaveFile, "Сохранить batch-профиль",
                 {".txt"},
                 batchPath_.empty() ? "profile.txt" : batchPath_);
  }
  ImGui::SameLine();
  if (ImGui::Checkbox("Текстовый режим", &batchRaw_)) {
    if (batchRaw_)
      refreshBatchText();
    else
      applyBatchText();
  }
  if (batchRaw_) {
    if (ImGui::Button("Обновить из таблицы")) refreshBatchText();
    ImGui::SameLine();
    if (ImGui::Button("Применить текст")) applyBatchText();
    ImGui::InputTextMultiline("##batch_text", &batchText_, ImVec2(-1, 360));
    return;
  }

  if (!batchLoaded_) {
    ImGui::TextDisabled("Загрузите batch-профиль или примените текст");
    return;
  }
  ImGui::Text("Высот: %d; каналов: %d; δ_l: %d", batchInput_.nAlt,
              batchInput_.nch, batchInput_.ndep);
  if (batchDirty_)
    ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.2f, 1.0f),
                       "Изменения будут использованы при запуске");

  const int nch = batchInput_.nch;
  const int ndep = batchInput_.ndep;
  const std::size_t need =
      static_cast<std::size_t>(std::max(batchInput_.nAlt, 0)) *
      static_cast<std::size_t>(std::max(nch, 0));
  if (batchInput_.data.size() < need) batchInput_.data.resize(need, 0.0);
  const std::size_t needDep =
      static_cast<std::size_t>(std::max(batchInput_.nAlt, 0)) *
      static_cast<std::size_t>(std::max(ndep, 0));
  if (batchInput_.dep.size() < needDep) batchInput_.dep.resize(needDep, 0.0);
  const int columns = 1 + nch + ndep;
  // ImGui keeps the header label pointers until EndTable().
  std::vector<std::string> headers;
  headers.reserve(static_cast<std::size_t>(columns));
  headers.emplace_back("H, м");
  for (const auto& ch : batchInput_.ch)
    headers.push_back(batchColumnName(ch));
  for (double wl : batchInput_.depWl)
    headers.push_back("dep" + csolve::formatG6(wl * 1e3));
  if (ImGui::BeginTable("##batch_edit", columns,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_SizingFixedFit,
                        ImVec2(0, 320))) {
    ImGui::TableSetupScrollFreeze(1, 1);
    for (const std::string& h : headers)
      ImGui::TableSetupColumn(h.c_str());
    ImGui::TableHeadersRow();
    for (int i = 0; i < batchInput_.nAlt; ++i) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(90.0f);
      if (ImGui::InputDouble(("##alt" + std::to_string(i)).c_str(),
                            &batchInput_.alt[static_cast<std::size_t>(i)], 0.0,
                            0.0, "%.6g"))
        batchDirty_ = true;
      for (int j = 0; j < nch; ++j) {
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(110.0f);
        double& v = batchInput_.data[static_cast<std::size_t>(i * nch + j)];
        if (ImGui::InputDouble(("##d" + std::to_string(i) + "_" +
                                std::to_string(j))
                                   .c_str(),
                              &v, 0.0, 0.0, "%.6g"))
          batchDirty_ = true;
      }
      for (int j = 0; j < ndep; ++j) {
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(90.0f);
        double& v = batchInput_.dep[static_cast<std::size_t>(i * ndep + j)];
        if (ImGui::InputDouble(("##p" + std::to_string(i) + "_" +
                                std::to_string(j))
                                   .c_str(),
                              &v, 0.0, 0.0, "%.6g"))
          batchDirty_ = true;
      }
    }
    ImGui::EndTable();
  }
  if (ImGui::Button("+ высота")) {
    batchInput_.alt.push_back(0.0);
    for (int j = 0; j < nch; ++j) batchInput_.data.push_back(0.0);
    for (int j = 0; j < ndep; ++j) batchInput_.dep.push_back(0.0);
    ++batchInput_.nAlt;
    batchDirty_ = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("- высота") && !batchInput_.alt.empty()) {
    batchInput_.alt.pop_back();
    batchInput_.data.resize(batchInput_.data.size() - nch);
    batchInput_.dep.resize(batchInput_.dep.size() - ndep);
    --batchInput_.nAlt;
    batchDirty_ = true;
  }
}

void App::drawErrorPopup() {
  if (errorPopup_) {
    ImGui::OpenPopup("Ошибка");
    errorPopup_ = false;
  }
  if (ImGui::BeginPopupModal("Ошибка", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextWrapped("%s", error_.c_str());
    if (ImGui::Button("Ок")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}


}  // namespace gui
