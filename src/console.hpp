// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <mutex>
#include <ostream>
#include <sstream>
#include <string>

namespace csolve {

double nowSec();

// Report/warning streams; keeps stdout/stderr out of the library code.
// Optional capture buffers duplicate printf/print and warnf output so that a
// .docx/.odt report can embed the console log. Timing (phase) is never
// captured, matching the Go version which filters "[time]" lines.
class Console {
 public:
  Console(std::ostream& out, std::ostream& err, bool timing,
          std::ostringstream* captureOut = nullptr,
          std::ostringstream* captureErr = nullptr)
      : out_(out),
        err_(err),
        timing_(timing),
        captureOut_(captureOut),
        captureErr_(captureErr) {}

  void printf(const char* fmt, ...) const;
  void print(const std::string& s) const;
  void warnf(const char* fmt, ...) const;
  void phase(const std::string& name, double t0) const;

  [[nodiscard]] std::string capturedOut() const {
    std::lock_guard<std::mutex> lk(mu_);
    return captureOut_ != nullptr ? captureOut_->str() : std::string();
  }
  [[nodiscard]] std::string capturedWarnings() const {
    std::lock_guard<std::mutex> lk(mu_);
    return captureErr_ != nullptr ? captureErr_->str() : std::string();
  }

 private:
  std::ostream& out_;
  std::ostream& err_;
  bool timing_;
  std::ostringstream* captureOut_ = nullptr;
  std::ostringstream* captureErr_ = nullptr;
  // Serializes writes so the console can be used from solver worker threads.
  mutable std::mutex mu_;
};

}  // namespace csolve
