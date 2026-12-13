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

// Live number of worker threads currently inside parallelFor(). The static
// lives in an inline function, so every translation unit shares one counter.
inline std::atomic<int>& activeWorkersCounter() {
  static std::atomic<int> counter{0};
  return counter;
}

// A participant (a spawned helper or the calling thread, which also takes part
// in the work) is counted as active from the moment it starts draining the
// shared task queue until it exits (no work left, cancelled or failed).
struct ActiveWorkerGuard {
  ActiveWorkerGuard() {
    activeWorkersCounter().fetch_add(1, std::memory_order_relaxed);
  }
  ~ActiveWorkerGuard() {
    activeWorkersCounter().fetch_sub(1, std::memory_order_relaxed);
  }
  ActiveWorkerGuard(const ActiveWorkerGuard&) = delete;
  ActiveWorkerGuard& operator=(const ActiveWorkerGuard&) = delete;
};

#if defined(_WIN32)

inline void runWorkers(std::vector<std::function<void()>>& fns,
                       const std::function<void()>& lead) {
  std::vector<std::thread> pool;
  pool.reserve(fns.size());
  for (auto& f : fns) pool.emplace_back(f);
  lead();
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

inline void runWorkers(std::vector<std::function<void()>>& fns,
                       const std::function<void()>& lead) {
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
  lead();
  for (std::size_t i = 0; i < fns.size(); ++i)
    if (isThread[i]) pthread_join(ids[i], nullptr);
}

#endif

}  // namespace detail

// Number of solver worker threads (including the calling thread) currently
// executing work across all live parallelFor() calls; 0 between stages and
// when no run is in progress. The relaxed load is intentional: the value is a
// UI hint, not a synchronisation point.
inline int activeWorkerCount() {
  return detail::activeWorkersCounter().load(std::memory_order_relaxed);
}

// Runs body(i) for every i in [0, n). `body` must only touch data owned by the
// index `i` (no shared accumulators); that keeps the result bit-for-bit
// identical to a serial run. Work is handed out dynamically so iterations with
// very different cost (e.g. fixed gamma vs cross-validation) stay balanced.
//
// Cancellation raises RunCancelled. The first exception thrown by `body` is
// rethrown on the calling thread. `progress` receives monotonically increasing
// values in [f0, f1] and is throttled/serialized so it may be called safely
// from worker threads. The calling thread is one of the workers: with jobs = N
// the run uses N solver threads in total, not N spawned helpers plus an idle
// caller.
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
    detail::ActiveWorkerGuard activeGuard;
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
    // Spawn nth-1 helpers and let the calling thread drain the queue as well.
    // The main thread is part of the budget and is reflected in
    // activeWorkerCount().
    std::vector<std::function<void()>> fns;
    fns.reserve(static_cast<std::size_t>(nth - 1));
    for (int t = 1; t < nth; ++t) fns.emplace_back(worker);
    detail::runWorkers(fns, worker);
  }

  if (err) std::rethrow_exception(err);
  throwIfCancelled(cancel);
}

}  // namespace csolve
