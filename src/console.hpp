// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <ostream>
#include <string>

namespace csolve {

double nowSec();

// Report/warning streams; keeps stdout/stderr out of the library code.
class Console {
 public:
  Console(std::ostream& out, std::ostream& err, bool timing)
      : out_(out), err_(err), timing_(timing) {}

  void printf(const char* fmt, ...) const;
  void print(const std::string& s) const;
  void warnf(const char* fmt, ...) const;
  void phase(const std::string& name, double t0) const;

 private:
  std::ostream& out_;
  std::ostream& err_;
  bool timing_;
};

}  // namespace csolve
