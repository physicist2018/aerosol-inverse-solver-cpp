// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <pthread.h>
#endif

#include "progress.hpp"

namespace csolve {

// Number of worker threads for the solver:
//   requested > 0           -> requested
//   else CSOLVE_JOBS env    -> that value (if positive)
//   else hardware_concurrency(), at least 1.
inline int resolveJobs(int requested) {
  if (requested > 0) return requested;
  if (const char* env = std::getenv("CSOLVE_JOBS"); env != nullptr && *env != '\0') {
    char* end = nullptr;
    const long v = std::strtol(env, &end, 10);
    if (end != env && v > 0 && v < 100000) return static_cast<int>(v);
  }
  const unsigned hw = std::thread::hardware_concurrency();
  return hw > 0 ? static_cast<int>(hw) : 1;
}

namespace detail {

#if defined(_WIN32)

inline void runWorkers(std::vector<std::function<void()>>& fns) {
  std::vector<std::thread> pool;
  pool.reserve(fns.size());
  for (auto& f : fns) pool.emplace_back(f);
  for (auto& th : pool) th.join();
}

#else

// Each worker recurses through Eigen's JacobiSVD on stack-bounded (<=96x64)
// matrices, which needs well over the default 512 KiB macOS thread stack.
inline constexpr std::size_t kWorkerStackBytes = 8u * 1024u * 1024u;

inline void* workerTrampoline(void* p) {
  (*static_cast<std::function<void()>*>(p))();
  return nullptr;
}

inline void runWorkers(std::vector<std::function<void()>>& fns) {
  std::vector<pthread_t> ids(fns.size());
  std::vector<char> isThread(fns.size(), 0);
  for (std::size_t i = 0; i < fns.size(); ++i) {
    bool spawned = false;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) == 0) {
      pthread_attr_setstacksize(&attr, kWorkerStackBytes);
      spawned = pthread_create(&ids[i], &attr, &workerTrampoline, &fns[i]) == 0;
      pthread_attr_destroy(&attr);
    }
    if (spawned) {
      isThread[i] = 1;
    } else {
      fns[i]();  // fall back to the calling thread if a thread can't start
    }
  }
  for (std::size_t i = 0; i < fns.size(); ++i)
    if (isThread[i]) pthread_join(ids[i], nullptr);
}

#endif

}  // namespace detail

// Runs body(i) for every i in [0, n). `body` must only touch data owned by the
// index `i` (no shared accumulators); that keeps the result bit-for-bit
// identical to a serial run. Work is handed out dynamically so iterations with
// very different cost (e.g. fixed gamma vs cross-validation) stay balanced.
//
// Cancellation raises RunCancelled. The first exception thrown by `body` is
// rethrown on the calling thread. `progress` receives monotonically increasing
// values in [f0, f1] and is throttled/serialized so it may be called safely
// from worker threads.
inline void parallelFor(int n, int jobs, const CancelToken* cancel,
                        const std::function<void(int)>& body,
                        const FractionFn& progress = {}, double f0 = 0.0,
                        double f1 = 1.0) {
  if (n <= 0 || !body) return;
  const int nth = std::max(1, std::min(jobs <= 0 ? 1 : jobs, n));

  std::atomic<int> next{0};
  std::atomic<int> done{0};
  std::atomic<bool> failed{false};
  std::mutex errMx;
  std::exception_ptr err;
  std::mutex progMx;
  int lastReported = 0;  // highest completed count already reported
  const int stride = std::max(1, n / 200);  // at most ~200 progress reports

  auto worker = [&] {
    for (;;) {
      if (failed.load(std::memory_order_relaxed)) return;
      if (cancel != nullptr && cancel->isCancelled()) return;
      const int i = next.fetch_add(1, std::memory_order_relaxed);
      if (i >= n) return;
      try {
        body(i);
      } catch (...) {
        {
          std::lock_guard<std::mutex> lk(errMx);
          if (!err) err = std::current_exception();
        }
        failed.store(true, std::memory_order_relaxed);
        return;
      }
      const int d = done.fetch_add(1, std::memory_order_relaxed) + 1;
      if (progress && (d % stride == 0 || d == n)) {
        std::lock_guard<std::mutex> lk(progMx);
        // Workers finish (and grab the mutex) out of order, so a larger `d`
        // may reach the callback before a smaller one. Report only the newest
        // count: the fraction must never move backwards.
        if (d > lastReported) {
          lastReported = d;
          progress(f0 + (f1 - f0) * static_cast<double>(d) /
                            static_cast<double>(n));
        }
      }
    }
  };

  if (nth == 1) {
    worker();
  } else {
    std::vector<std::function<void()>> fns;
    fns.reserve(static_cast<std::size_t>(nth));
    for (int t = 0; t < nth; ++t) fns.emplace_back(worker);
    detail::runWorkers(fns);
  }

  if (err) std::rethrow_exception(err);
  throwIfCancelled(cancel);
}

}  // namespace csolve
