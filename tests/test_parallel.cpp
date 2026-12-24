// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
// Live worker counter: parallelFor() must report the threads it actually keeps
// busy and drop back to zero when the region ends.
#include <atomic>
#include <chrono>
#include <thread>

#include "csolve/core/parallel.hpp"
#include "test_util.hpp"

using namespace csolve;

TEST(ActiveWorkerCountIsZeroOutsideRuns) {
  CHECK(activeWorkerCount() == 0);
}

TEST(ActiveWorkerCountTracksLiveParallelRegion) {
  CHECK(activeWorkerCount() == 0);

  constexpr int kJobs = 4;
  std::atomic<int> maxSeen{0};
  // parallelFor() spawns kJobs - 1 helpers and lets the calling thread do its
  // share, so only four participants can overlap: the calling thread plus three
  // helpers. Reaching kJobs here also proves the main thread is counted.
  parallelFor(kJobs, kJobs, nullptr,
              [&](int) {
                // Hold the workers in the body for a short while so their
                // lifetimes overlap; the counter is incremented before the
                // body runs, so the overlap must be visible as kJobs.
                for (int i = 0; i < 200; ++i) {
                  const int now = activeWorkerCount();
                  int prev = maxSeen.load(std::memory_order_relaxed);
                  while (now > prev &&
                         !maxSeen.compare_exchange_weak(
                             prev, now, std::memory_order_relaxed)) {
                  }
                  std::this_thread::sleep_for(std::chrono::microseconds(250));
                }
              },
              {}, 0.0, 1.0);
  CHECK(maxSeen.load() == kJobs);
  CHECK(activeWorkerCount() == 0);
}
