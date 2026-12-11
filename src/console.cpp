// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "console.hpp"

#include <chrono>
#include <format>

namespace csolve {

double nowSec() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void Console::emitOut(const std::string& s) const {
  std::lock_guard<std::mutex> lk(mu_);
  out_ << s;
  out_.flush();
  if (captureOut_ != nullptr) captureOut_->write(s.data(), s.size());
}

void Console::emitErr(const std::string& s) const {
  std::lock_guard<std::mutex> lk(mu_);
  err_ << s;
  err_.flush();
  if (captureErr_ != nullptr) captureErr_->write(s.data(), s.size());
}

void Console::phase(const std::string& name, double t0) const {
  if (!timing_) return;
  const std::string s =
      std::format("[time] {:<24} {:.3f} s\n", name, nowSec() - t0);
  std::lock_guard<std::mutex> lk(mu_);
  err_ << s;
  err_.flush();
}

}  // namespace csolve
