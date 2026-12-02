// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "test_util.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace test {

int failures = 0;

std::vector<Case>& registry() {
  static std::vector<Case> r;
  return r;
}

void fail(const char* msg, const char* file, int line) {
  ++failures;
  std::printf("FAIL %s:%d: %s\n", file, line, msg);
}

void check(bool cond, const char* expr, const char* file, int line) {
  if (!cond) {
    ++failures;
    std::printf("FAIL %s:%d: CHECK(%s)\n", file, line, expr);
  }
}

void checkClose(const char* what, double got, double want, double tol,
                const char* file, int line) {
  const double d = std::abs(got - want);
  const double scale = std::max(std::abs(want), 1.0);
  if (d > tol * scale) {
    ++failures;
    std::printf("FAIL %s:%d: %s: got %.17g want %.17g (d=%.3g)\n", file, line,
                what, got, want, d);
  }
}

}  // namespace test

int main() {
  int passed = 0;
  for (const auto& c : test::registry()) {
    const int before = test::failures;
    try {
      c.fn();
    } catch (const std::exception& e) {
      ++test::failures;
      std::printf("FAIL %s: exception: %s\n", c.name.c_str(), e.what());
    } catch (...) {
      ++test::failures;
      std::printf("FAIL %s: unknown exception\n", c.name.c_str());
    }
    if (test::failures == before) {
      ++passed;
    } else {
      std::printf("FAILED %s\n", c.name.c_str());
    }
  }
  std::printf("%d/%d tests passed\n", passed,
              static_cast<int>(test::registry().size()));
  return test::failures == 0 ? 0 : 1;
}
