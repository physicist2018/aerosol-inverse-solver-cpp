// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Single-user state and run lifecycle for the browser front-end. It owns the
// same model the desktop app keeps in gui::App (arguments, measurement input,
// batch profile, worker job, log, results) and exposes JSON snapshots to the
// HTTP layer. One run at a time, exactly like the desktop.

#include <atomic>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "args.hpp"
#include "batch.hpp"
#include "json_value.hpp"
#include "report_doc.hpp"  // csolve::ReportFigure
#include "run_controller.hpp"  // csolve::app::RunController, csolve::app::LogLine
#include "service.hpp"

namespace webui {

class Session {
 public:
  // `restoreState` loads the persisted web-state.json (normal front-end use).
  // Tests/selftests pass false to get a deterministic clean model.
  explicit Session(bool restoreState = true);
  ~Session();

  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  // ---- editable state ---------------------------------------------------
  Json state();
  void patchArgs(const Json& patch, std::string& err);
  void setMeasurement(const Json& j, std::string& err);
  void setBatch(const Json& j, std::string& err);
  // Toggles that are not part of Args: demo, batchMode, batchReport{,Odt},
  // jsonPath, batchPath.
  void setFlags(const Json& j, std::string& err);
  void setDemo(bool demo);

  void loadMeasurementFile(const std::string& path, std::string& err);
  void saveMeasurementFile(const std::string& path, std::string& err);
  void loadBatchFile(const std::string& path, std::string& err);
  void saveBatchFile(const std::string& path, std::string& err);

  void parseMeasurementText(const std::string& text, const std::string& disp,
                            std::string& err);
  std::string measurementText();
  void parseBatchText(const std::string& text, const std::string& disp,
                      std::string& err);
  std::string batchTextOut();

  // ---- run lifecycle ----------------------------------------------------
  void startRun(bool batch, std::string& err);
  void cancel();
  void clearLog();

  Json status();
  Json log(std::size_t since);

  // ---- result views -----------------------------------------------------
  Json distribution(bool logY, bool showBest, int maxBest, std::string& err);
  Json coefficients(bool logY, std::string& err);
  Json moments(std::string& err);
  Json depol(std::string& err);
  Json spectra(std::string& err);
  Json ensemble(std::string& err);
  Json ensembleCurve(int index, std::string& err);
  Json diagnosticsModels(std::string& err);
  Json diagnostics(int m, bool showCond, std::string& err);
  Json batchTable(std::string& err);
  Json batchAltitude(int index, bool distLogY, bool coefLogY, bool showBest,
                     int maxBest, std::string& err);
  Json batchSummary(std::string& err);

  // ---- exports ----------------------------------------------------------
  Json exportJson(const std::string& path, std::string& err);
  Json exportPlots(const std::string& path, std::string& err);
  Json exportReport(const std::string& path, std::string& err);
  Json exportBatchReport(const std::string& path, std::string& err);

  // Writes the persisted state now (the destructor also saves it). Needed by
  // the WASM bridge, where there is no clean process exit.
  void saveStateNow();

 private:
  void pollLoop();
  void appendLogLocked(std::string text, bool warning);
  void appendTextLocked(const std::string& text, bool warning);
  void loadState();
  void saveState();
  // Applies the completed single/batch result (auto-save etc.). Called with
  // the lock held from the poll loop.
  void finishSingleLocked(csolve::RunResult r);
  void finishBatchLocked(csolve::BatchResult b);
  std::string consoleLogTextLocked(bool warnings) const;

  mutable std::mutex mu_;
  csolve::Args args_;
  csolve::MeasurementInput input_;
  bool demo_ = true;
  bool batchMode_ = false;
  bool batchReport_ = false;
  bool batchReportOdt_ = false;
  std::string jsonPath_;
  std::string batchPath_;
  std::string jsonText_;
  std::string batchText_;
  bool jsonRaw_ = false;
  bool batchRaw_ = false;
  bool batchLoaded_ = false;
  bool batchDirty_ = false;
  csolve::BatchInput batchInput_;

  csolve::app::RunController job_;
  bool jobDrained_ = true;
  std::optional<csolve::RunResult> result_;
  std::optional<csolve::BatchResult> batchResult_;
  std::vector<csolve::ReportFigure> lastSingleFigures_;

  std::deque<csolve::app::LogLine> log_;
  std::size_t logBase_ = 0;   // sequence number of log_.front()
  std::size_t logTotal_ = 0;  // total lines ever appended
  std::string status_ = "Готово";
  std::string error_;

  std::thread poller_;
  std::atomic<bool> stop_{false};
};

}  // namespace webui
