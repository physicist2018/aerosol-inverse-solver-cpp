// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <format>
#include <mutex>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace csolve {

double nowSec();

// Report/warning streams; keeps stdout/stderr out of the library code.
// Optional capture buffers duplicate printf/print and warnf output so that a
// .docx/.odt report can embed the console log. Timing (phase) is never
// captured, matching the Go version which filters "[time]" lines.
//
// printf/warnf take std::format strings: the format and the number/types of
// the arguments are checked at compile time (no printf varargs).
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

  template <typename... Args>
  void printf(std::format_string<Args...> fmt, Args&&... args) const {
    emitOut(std::format(fmt, std::forward<Args>(args)...));
  }

  void print(const std::string& s) const { emitOut(s); }

  template <typename... Args>
  void warnf(std::format_string<Args...> fmt, Args&&... args) const {
    emitErr(std::format(fmt, std::forward<Args>(args)...));
  }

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
  // Serialized write to the report stream (and capture buffer).
  void emitOut(const std::string& s) const;
  // Serialized write to the warning stream (and capture buffer).
  void emitErr(const std::string& s) const;

  std::ostream& out_;
  std::ostream& err_;
  bool timing_;
  std::ostringstream* captureOut_ = nullptr;
  std::ostringstream* captureErr_ = nullptr;
  // Serializes writes so the console can be used from solver worker threads.
  mutable std::mutex mu_;
};

}  // namespace csolve
