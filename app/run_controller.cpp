// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/run_controller.hpp"

#include <sstream>
#include <utility>

#include "csolve/app/batch_run.hpp"
#include "csolve/core/console.hpp"
#include "csolve/render/report.hpp"

namespace csolve::app {

void LogBuffer::append(std::string text, bool warning) {
  std::lock_guard<std::mutex> lk(mu);
  if (text.empty()) return;
  LogLine line;
  line.text = std::move(text);
  line.warning = warning;
  line.seq = total++;
  lines.push_back(std::move(line));
  while (lines.size() > kLogCapacity) {
    lines.pop_front();
    ++base;
  }
}

void LogBuffer::appendText(const std::string& text, bool warning) {
  std::lock_guard<std::mutex> lk(mu);
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t nl = text.find('\n', start);
    std::string line = text.substr(
        start, nl == std::string::npos ? std::string::npos : nl - start);
    if (!line.empty()) {
      LogLine l;
      l.text = std::move(line);
      l.warning = warning;
      l.seq = total++;
      lines.push_back(std::move(l));
      while (lines.size() > kLogCapacity) {
        lines.pop_front();
        ++base;
      }
    }
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
}

std::vector<LogLine> LogBuffer::takeSince(std::size_t since) {
  std::vector<LogLine> out;
  std::lock_guard<std::mutex> lk(mu);
  while (!lines.empty() && lines.front().seq < since) lines.pop_front();
  if (lines.empty()) {
    base = total;
    return out;
  }
  base = lines.front().seq;
  out.reserve(lines.size());
  while (!lines.empty()) {
    out.push_back(std::move(lines.front()));
    lines.pop_front();
  }
  return out;
}

std::vector<LogLine> LogBuffer::peekSince(std::size_t since) const {
  std::vector<LogLine> out;
  std::lock_guard<std::mutex> lk(mu);
  for (const auto& l : lines) {
    if (l.seq >= since) out.push_back(l);
  }
  return out;
}

std::string LogBuffer::joined(bool warningsOnly) const {
  std::lock_guard<std::mutex> lk(mu);
  std::string out;
  for (const auto& l : lines) {
    if (l.warning != warningsOnly) continue;
    out += l.text;
    out += '\n';
  }
  return out;
}

std::size_t LogBuffer::totalLines() const {
  std::lock_guard<std::mutex> lk(mu);
  return total;
}

void LogBuffer::clear() {
  std::lock_guard<std::mutex> lk(mu);
  lines.clear();
  base = total;
  pending.clear();
}

void LogStream::append(const char* s, std::size_t n) {
  std::lock_guard<std::mutex> lk(buf_->mu);
  for (std::size_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (c == '\n') {
      if (!buf_->pending.empty()) {
        LogLine line;
        line.text = std::move(buf_->pending);
        line.warning = warning_;
        line.seq = buf_->total++;
        buf_->lines.push_back(std::move(line));
        while (buf_->lines.size() > kLogCapacity) {
          buf_->lines.pop_front();
          ++buf_->base;
        }
        buf_->pending.clear();
      }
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

void RunController::startBatchFrom(const csolve::Args& args,
                                   csolve::BatchInput input) {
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
    worker_.start([this, args, input = std::move(input)]() mutable {
    try {
      std::ostringstream capOut, capErr;
      csolve::Console con(out_, err_, false, &capOut, &capErr);
      csolve::BatchResult br;
      runBatchFrom(
          args, std::move(input), con, &br, &cancelToken_,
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
  return log_->takeSince(0);
}

std::vector<LogLine> RunController::takeLogSince(std::size_t since) {
  return log_->takeSince(since);
}

std::vector<LogLine> RunController::peekLogSince(std::size_t since) const {
  return log_->peekSince(since);
}

std::size_t RunController::logTotal() const { return log_->totalLines(); }

void RunController::clearLog() { log_->clear(); }

std::string RunController::consoleLogText(bool warnings) const {
  return log_->joined(warnings);
}

void RunController::appendLog(std::string text, bool warning) {
  log_->append(std::move(text), warning);
}

void RunController::appendLogText(const std::string& text, bool warning) {
  log_->appendText(text, warning);
}

void RunController::setStatus(std::string s) {
  std::lock_guard<std::mutex> lk(statusMu_);
  status_ = std::move(s);
}

std::string RunController::status() const {
  std::lock_guard<std::mutex> lk(statusMu_);
  return status_;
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