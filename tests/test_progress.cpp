// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
// Progress timeline helpers: the reported fraction must never move backwards.
#include <vector>

#include "csolve/core/progress.hpp"
#include "test_util.hpp"

using namespace csolve;

TEST(SliceFractionStaysInsideItsRange) {
  // Cover the slice grids used by the batch timeline.
  CHECK_CLOSE("single unit, start", sliceFraction(0.35, 0.90, 0, 1, 0.0), 0.35,
              1e-12);
  CHECK_CLOSE("single unit, middle", sliceFraction(0.35, 0.90, 0, 1, 0.5),
              0.625, 1e-12);
  CHECK_CLOSE("single unit, end", sliceFraction(0.35, 0.90, 0, 1, 1.0), 0.90,
              1e-12);
  // The last unit of a multi-unit slice ends exactly at `hi`.
  CHECK_CLOSE("last unit", sliceFraction(0.62, 0.90, 3, 4, 1.0), 0.90, 1e-12);
  // Out-of-range sub-progress is clamped instead of escaping the slice.
  CHECK_CLOSE("clamped above", sliceFraction(0.1, 0.2, 0, 1, 2.0), 0.2, 1e-12);
  CHECK_CLOSE("clamped below", sliceFraction(0.1, 0.2, 0, 1, -1.0), 0.1, 1e-12);
}

TEST(SliceFractionIsMonotoneAcrossHeights) {
  // Mirrors runBatch(): per altitude the scan is reported at the start of the
  // altitude slice and the output in its middle, so the whole sequence grows.
  for (const int nAlt : {1, 2, 3, 7}) {
    double prev = 0.35;
    for (int h = 0; h < nAlt; ++h) {
      const double scan = sliceFraction(0.35, 0.90, h, nAlt, 0.0);
      const double out = sliceFraction(0.35, 0.90, h, nAlt, 0.5);
      CHECK(scan >= prev);
      CHECK(out >= scan);
      CHECK(out <= 0.90);
      prev = out;
    }
    // The altitude phase never runs into the plots/report phase (0.90).
    CHECK(prev < 0.90);
  }
}

TEST(MonotonicProgressHoldsItsMaximum) {
  std::vector<Progress> seen;
  const ProgressFn fn = monotonicProgress(
      [&seen](const Progress& p) { seen.push_back(p); });

  fn(Progress{Stage::Design, 0.20, "design"});
  fn(Progress{Stage::Scan, 0.50, "altitude 1"});
  // A late report from an earlier phase must not move the bar backwards, but
  // its stage and message are still delivered.
  fn(Progress{Stage::Scan, 0.30, "altitude 2"});
  CHECK(seen.size() == 3);
  if (seen.size() == 3) {
    CHECK_CLOSE("held at the maximum", seen[2].fraction, 0.50, 1e-12);
    CHECK(seen[2].stage == Stage::Scan);
    CHECK(seen[2].message == "altitude 2");
  }

  fn(Progress{Stage::Done, 1.0, {}});
  CHECK_CLOSE("final", seen.back().fraction, 1.0, 1e-12);

  // Indeterminate fractions pass through and do not touch the maximum.
  fn(Progress{Stage::Prepare, -1.0, "waiting"});
  CHECK(seen.back().fraction < 0.0);
  fn(Progress{Stage::Done, 1.0, {}});
  CHECK_CLOSE("maximum kept", seen.back().fraction, 1.0, 1e-12);
}

TEST(MonotonicProgressIsPerRun) {
  // Each wrapper is its own run: a second one starts from zero again.
  double first = -2.0;
  double second = -2.0;
  const ProgressFn a = monotonicProgress(
      [&first](const Progress& p) { first = p.fraction; });
  const ProgressFn b = monotonicProgress(
      [&second](const Progress& p) { second = p.fraction; });
  a(Progress{Stage::Scan, 0.80, {}});
  b(Progress{Stage::Prepare, 0.0, {}});
  b(Progress{Stage::Design, 0.10, {}});
  CHECK_CLOSE("run a", first, 0.80, 1e-12);
  CHECK_CLOSE("run b", second, 0.10, 1e-12);
}
