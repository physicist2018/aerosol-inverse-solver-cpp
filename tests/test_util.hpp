// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace test {

struct Case {
  std::string name;
  std::function<void()> fn;
};

std::vector<Case>& registry();
extern int failures;
extern int skipped;

struct Reg {
  Reg(const char* name, std::function<void()> fn) {
    registry().push_back({name, std::move(fn)});
  }
};

void fail(const char* msg, const char* file, int line);
void check(bool cond, const char* expr, const char* file, int line);
void checkClose(const char* what, double got, double want, double tol,
                const char* file, int line);

// Marks the running test as skipped and reports why. Skipped tests are
// counted separately and never reported as passed.
void skip(const char* reason);

}  // namespace test

#define TEST(name)                                        \
  static void name();                                     \
  static test::Reg reg_##name(#name, &name);              \
  static void name()

#define CHECK(cond) test::check((cond), #cond, __FILE__, __LINE__)
#define CHECK_CLOSE(what, got, want, tol) \
  test::checkClose(what, got, want, tol, __FILE__, __LINE__)

// Skips the running test with a reason (e.g. optional dependency missing).
#define SKIP(reason)  \
  do {                  \
    test::skip(reason); \
    return;             \
  } while (0)
