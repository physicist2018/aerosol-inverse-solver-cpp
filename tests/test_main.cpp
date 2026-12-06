// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "test_util.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace {

const char* currentName = "";
bool currentSkipped = false;

}  // namespace

namespace test {

int failures = 0;
int skipped = 0;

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

void skip(const char* reason) {
  if (!currentSkipped) {
    currentSkipped = true;
    ++skipped;
  }
  std::printf("SKIP %s: %s\n", currentName, reason);
}

}  // namespace test

int main(int argc, char** argv) {
  std::string filter;
  bool listOnly = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--list") {
      listOnly = true;
    } else if (!arg.empty() && arg[0] == '-') {
      std::printf("unknown option: %s\nusage: %s [--list] [name-filter]\n",
                  arg.c_str(), argv[0]);
      return 2;
    } else {
      filter = arg;
    }
  }

  const std::vector<test::Case>& cases = test::registry();
  if (listOnly) {
    for (const auto& c : cases) std::printf("%s\n", c.name.c_str());
    return 0;
  }

  int passed = 0;
  int failed = 0;
  int ran = 0;
  for (const auto& c : cases) {
    if (!filter.empty() && c.name.find(filter) == std::string::npos) continue;
    ++ran;
    currentName = c.name.c_str();
    currentSkipped = false;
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
    if (currentSkipped) continue;  // counted by test::skip
    if (test::failures == before) {
      ++passed;
    } else {
      ++failed;
      std::printf("FAILED %s\n", c.name.c_str());
    }
  }
  if (ran == 0) {
    std::printf("no tests matched filter '%s'\n", filter.c_str());
    return 2;
  }
  std::printf("%d passed, %d failed, %d skipped (of %d run)\n", passed, failed,
              test::skipped, ran);
  return test::failures == 0 ? 0 : 1;
}
