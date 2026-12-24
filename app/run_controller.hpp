// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Background run controller shared by every front-end (CLI helpers, Dear
// ImGui desktop app, browser UI and WebView). It owns the worker thread,
// the cancel token, progress, the captured console log and the result of
// one solver job (single or batch). The UI polls it and moves results out.

#include <atomic>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <ostream>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/core/batch.hpp"
#include "csolve/data/json.hpp"
#include "csolve/core/progress.hpp"
#include "csolve/core/service.hpp"
#include "csolve/app/worker_thread.hpp"

namespace csolve::app {

// Maximum number of log lines the controller keeps for /api/log consumers.
inline constexpr std::size_t kLogCapacity = 5000;

struct LogLine {
  std::string text;
  bool warning = false;
  // Monotonically-increasing sequence number assigned at append time; survives
  // eviction so /api/log?since=N can skip ahead without races (plan §3.5).
  std::size_t seq = 0;
};

// Owned by RunController. Console streams push lines here, external callers
// can append warnings/console text produced outside the worker too. Threadsafe.
struct LogBuffer {
  mutable std::mutex mu;
  std::deque<LogLine> lines;
  std::size_t base = 0;     // seq of lines.front() (0 when empty)
  std::size_t total = 0;    // total lines ever appended
  std::string pending;

  void append(std::string text, bool warning);
  void appendText(const std::string& text, bool warning);
  // Returns entries with seq >= since and pops them out of the deque.
  std::vector<LogLine> takeSince(std::size_t since);
  // Same as takeSince but leaves entries in place (for /api/log snapshots).
  std::vector<LogLine> peekSince(std::size_t since) const;
  // Returns the joined text of lines currently kept (no eviction).
  std::string joined(bool warningsOnly) const;
  // Monotonic total of appended lines (used as a seq watermark). Returns the
  // most recent total seen (the mutex is taken internally by callers).
  std::size_t totalLines() const;
  void clear();
};

// std::streambuf that turns console output into lines in a shared queue. Both
// the normal and the warning streams write to the same queue to keep ordering.
class LogStream : public std::streambuf {
 public:
  LogStream(std::shared_ptr<LogBuffer> buf, bool warning)
      : buf_(std::move(buf)), warning_(warning) {}

 protected:
  std::streamsize xsputn(const char* s, std::streamsize n) override;
  int overflow(int c) override;

 private:
  void append(const char* s, std::size_t n);
  std::shared_ptr<LogBuffer> buf_;
  bool warning_;
};

enum class RunKind { Single, Batch };

// Runs one solver job on a worker thread. The UI must create it on the main
// thread and poll it from the frame loop; results are moved out after the
// worker finishes. Also owns the user-facing status string so the web/UI
// snapshots read it from one place (plan §3.5).
class RunController {
 public:
  RunController();
  ~RunController();

  RunController(const RunController&) = delete;
  RunController& operator=(const RunController&) = delete;

  bool running() const { return running_.load(std::memory_order_acquire); }
  bool finished() const { return finished_.load(std::memory_order_acquire); }
  RunKind kind() const { return kind_; }

  void startSingle(const csolve::Args& args,
                   const csolve::MeasurementInput& input, bool demo);
  void startBatch(const csolve::Args& args);
  // Same as startBatch but the caller already parsed the BatchInput. Skips
  // the temp-file dance (plan P3-5).
  void startBatchFrom(const csolve::Args& args, csolve::BatchInput input);

  void cancel();
  // Join the worker if it has finished; cheap to call every frame.
  void joinIfDone();
  void join();

  // ---- log + status ------------------------------------------------------
  std::vector<LogLine> takeLog();            // legacy: drains everything
  std::vector<LogLine> takeLogSince(std::size_t since);
  std::vector<LogLine> peekLogSince(std::size_t since) const;
  std::size_t logTotal() const;
  void clearLog();
  std::string consoleLogText(bool warnings) const;
  // External callers (e.g. Session) inject lines outside the worker stream.
  void appendLog(std::string text, bool warning);
  void appendLogText(const std::string& text, bool warning);

  void setStatus(std::string s);
  std::string status() const;

  csolve::Progress progress() const;
  std::string error() const;

  std::optional<csolve::RunResult> takeResult();
  std::optional<csolve::BatchResult> takeBatchResult();

 private:
  void clearResults();

  std::shared_ptr<LogBuffer> log_ = std::make_shared<LogBuffer>();
  LogStream outStream_{log_, false};
  LogStream errStream_{log_, true};
  std::ostream out_{&outStream_};
  std::ostream err_{&errStream_};

  WorkerThread worker_;
  std::atomic<bool> running_{false};
  std::atomic<bool> finished_{false};
  RunKind kind_ = RunKind::Single;
  csolve::CancelToken cancelToken_;

  mutable std::mutex progressMu_;
  csolve::Progress progress_{};

  mutable std::mutex statusMu_;
  std::string status_;

  mutable std::mutex resultMu_;
  std::optional<csolve::RunResult> result_;
  std::optional<csolve::BatchResult> batch_;
  std::string error_;
};

}  // namespace csolve::app