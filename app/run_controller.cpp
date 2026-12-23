// SPDX-License-Identifier: GPL-3.0-or-later
#include "run_controller.hpp"

#include <sstream>
#include <utility>

#include "batch_run.hpp"
#include "console.hpp"
#include "report.hpp"

namespace csolve::app {

void LogStream::append(const char* s, std::size_t n) {
  std::lock_guard<std::mutex> lk(buf_->mu);
  for (std::size_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (c == '\n') {
      buf_->lines.push_back(LogLine{buf_->pending, warning_});
      buf_->pending.clear();
    } else if (c != '\r') {
      buf_->pending.push_back(c);
    }
  }
}

std::streamsize LogStream::xsputn(const char* s, std::streamsize n) {
  if (n > 0) append(s, static_cast<std::size_t>(n));
  return n;
}

int LogStream::overflow(int c) {
  if (c == traits_type::eof()) return 0;
  const char ch = static_cast<char>(c);
  append(&ch, 1);
  return c;
}

RunController::RunController() = default;

RunController::~RunController() { join(); }

void RunController::clearResults() {
  std::lock_guard<std::mutex> lk(resultMu_);
  result_.reset();
  batch_.reset();
  error_.clear();
}

void RunController::startSingle(const csolve::Args& args,
                                const csolve::MeasurementInput& input,
                                bool demo) {
  if (running_.load(std::memory_order_acquire)) return;
  joinIfDone();
  clearResults();
  clearLog();
  cancelToken_.cancelled.store(false, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lk(progressMu_);
    progress_ = csolve::Progress{};
  }
  kind_ = RunKind::Single;
  finished_.store(false, std::memory_order_release);
  running_.store(true, std::memory_order_release);

  try {
    worker_.start([this, args, input, demo]() {
    try {
      csolve::Console con(out_, err_, false);
      csolve::RunRequest req;
      req.args = args;
      req.input = input;
      req.demo = demo;
      req.tables = csolve::defaultTableRepositoryFactory();
      csolve::RunResult r = csolve::computeRun(
          req, con, &cancelToken_,
          // The engine already reports a monotone timeline; this guard keeps
          // the bar from ever stepping back (e.g. after a stage boundary).
          csolve::monotonicProgress([this](const csolve::Progress& p) {
            std::lock_guard<std::mutex> lk(progressMu_);
            progress_ = p;
          }),
          csolve::consoleRunReporter());
      {
        std::lock_guard<std::mutex> lk(resultMu_);
        result_ = std::move(r);
      }
    } catch (const csolve::RunCancelled&) {
      err_ << "[отменено]\n";
    } catch (const std::exception& e) {
      {
        std::lock_guard<std::mutex> lk(resultMu_);
        error_ = e.what();
      }
      err_ << "error: " << e.what() << "\n";
    }
    finished_.store(true, std::memory_order_release);
    running_.store(false, std::memory_order_release);
    });
  } catch (const std::exception& e) {
    {
      std::lock_guard<std::mutex> lk(resultMu_);
      error_ = e.what();
    }
    err_ << "error: " << e.what() << "\n";
    finished_.store(true, std::memory_order_release);
    running_.store(false, std::memory_order_release);
  }
}

void RunController::startBatch(const csolve::Args& args) {
  if (running_.load(std::memory_order_acquire)) return;
  joinIfDone();
  clearResults();
  clearLog();
  cancelToken_.cancelled.store(false, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lk(progressMu_);
    progress_ = csolve::Progress{};
  }
  kind_ = RunKind::Batch;
  finished_.store(false, std::memory_order_release);
  running_.store(true, std::memory_order_release);

  try {
    worker_.start([this, args]() {
    try {
      // Capture output as well: the batch report can be exported from the GUI
      // after the run and needs the console log.
      std::ostringstream capOut, capErr;
      csolve::Console con(out_, err_, false, &capOut, &capErr);
      csolve::BatchResult br;
      runBatch(
          args, con, &br, &cancelToken_,
          csolve::monotonicProgress([this](const csolve::Progress& p) {
            std::lock_guard<std::mutex> lk(progressMu_);
            progress_ = p;
          }));
      {
        std::lock_guard<std::mutex> lk(resultMu_);
        batch_ = std::move(br);
      }
    } catch (const csolve::RunCancelled&) {
      err_ << "[отменено]\n";
    } catch (const std::exception& e) {
      {
        std::lock_guard<std::mutex> lk(resultMu_);
        error_ = e.what();
      }
      err_ << "error: " << e.what() << "\n";
    }
    finished_.store(true, std::memory_order_release);
    running_.store(false, std::memory_order_release);
    });
  } catch (const std::exception& e) {
    {
      std::lock_guard<std::mutex> lk(resultMu_);
      error_ = e.what();
    }
    err_ << "error: " << e.what() << "\n";
    finished_.store(true, std::memory_order_release);
    running_.store(false, std::memory_order_release);
  }
}

void RunController::cancel() { cancelToken_.cancel(); }

void RunController::joinIfDone() {
  if (finished_.load(std::memory_order_acquire) && worker_.joinable())
    worker_.join();
}

void RunController::join() {
  cancel();
  if (worker_.joinable()) worker_.join();
  running_.store(false, std::memory_order_release);
}

std::vector<LogLine> RunController::takeLog() {
  std::vector<LogLine> out;
  std::lock_guard<std::mutex> lk(log_->mu);
  out.reserve(log_->lines.size());
  while (!log_->lines.empty()) {
    out.push_back(std::move(log_->lines.front()));
    log_->lines.pop_front();
  }
  return out;
}

void RunController::clearLog() {
  std::lock_guard<std::mutex> lk(log_->mu);
  log_->lines.clear();
  log_->pending.clear();
}

csolve::Progress RunController::progress() const {
  std::lock_guard<std::mutex> lk(progressMu_);
  return progress_;
}

std::string RunController::error() const {
  std::lock_guard<std::mutex> lk(resultMu_);
  return error_;
}

std::optional<csolve::RunResult> RunController::takeResult() {
  joinIfDone();
  std::lock_guard<std::mutex> lk(resultMu_);
  std::optional<csolve::RunResult> out = std::move(result_);
  result_.reset();
  return out;
}

std::optional<csolve::BatchResult> RunController::takeBatchResult() {
  joinIfDone();
  std::lock_guard<std::mutex> lk(resultMu_);
  std::optional<csolve::BatchResult> out = std::move(batch_);
  batch_.reset();
  return out;
}

}  // namespace csolve::app