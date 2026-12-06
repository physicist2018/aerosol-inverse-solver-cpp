// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "console.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdio>

namespace csolve {

double nowSec() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

namespace {
std::string vformat(const char* fmt, va_list ap) {
  va_list copy;
  va_copy(copy, ap);
  char buf[1024];
  const int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
  if (n < 0) {
    va_end(copy);
    return {};
  }
  if (static_cast<std::size_t>(n) < sizeof(buf)) {
    va_end(copy);
    return std::string(buf, static_cast<std::size_t>(n));
  }
  std::string out(static_cast<std::size_t>(n) + 1, '\0');
  std::vsnprintf(out.data(), out.size(), fmt, copy);
  va_end(copy);
  out.resize(static_cast<std::size_t>(n));
  return out;
}
}  // namespace

void Console::printf(const char* fmt, ...) const {
  va_list ap;
  va_start(ap, fmt);
  const std::string s = vformat(fmt, ap);
  va_end(ap);
  std::lock_guard<std::mutex> lk(mu_);
  out_ << s;
  out_.flush();
  if (captureOut_ != nullptr) captureOut_->write(s.data(), s.size());
}

void Console::print(const std::string& s) const {
  std::lock_guard<std::mutex> lk(mu_);
  out_ << s;
  out_.flush();
  if (captureOut_ != nullptr) captureOut_->write(s.data(), s.size());
}

void Console::warnf(const char* fmt, ...) const {
  va_list ap;
  va_start(ap, fmt);
  const std::string s = vformat(fmt, ap);
  va_end(ap);
  std::lock_guard<std::mutex> lk(mu_);
  err_ << s;
  err_.flush();
  if (captureErr_ != nullptr) captureErr_->write(s.data(), s.size());
}

void Console::phase(const std::string& name, double t0) const {
  if (!timing_) return;
  char buf[128];
  std::snprintf(buf, sizeof(buf), "[time] %-24s %.3f s\n", name.c_str(),
                nowSec() - t0);
  std::lock_guard<std::mutex> lk(mu_);
  err_ << buf;
  err_.flush();
}

}  // namespace csolve
