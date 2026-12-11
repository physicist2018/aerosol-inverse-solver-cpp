// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "types.hpp"

namespace csolve {

struct Progress {
  Stage stage = Stage::Prepare;
  double fraction = -1.0;  // < 0 means indeterminate
  std::string message;
};

// Cooperative cancellation shared between the UI and the solver. The solver
// checks it in the hot loops; throwing RunCancelled unwinds back to the worker.
struct CancelToken {
  std::atomic<bool> cancelled{false};

  void cancel() { cancelled.store(true, std::memory_order_relaxed); }
  [[nodiscard]] bool isCancelled() const {
    return cancelled.load(std::memory_order_relaxed);
  }
};

class RunCancelled : public std::runtime_error {
 public:
  RunCancelled() : std::runtime_error("run cancelled") {}
};

using ProgressFn = std::function<void(const Progress&)>;
// Fraction-only callback used inside the solver loops.
using FractionFn = std::function<void(double)>;

inline void throwIfCancelled(const CancelToken* cancel) {
  if (cancel != nullptr && cancel->isCancelled()) throw RunCancelled();
}

inline void reportProgress(const ProgressFn& fn, Stage stage, double fraction,
                           const std::string& message = {}) {
  if (fn) fn(Progress{stage, fraction, message});
}

inline void reportFraction(const FractionFn& fn, double fraction) {
  if (fn) fn(fraction);
}

// Maps the progress of unit `i` (0-based out of `n`) onto the range [lo, hi];
// `sub` in [0, 1] is the progress inside the unit. Describing every loop of a
// run with one such slice keeps the reported fraction monotone: the timeline
// only moves forward, so the progress bar cannot jump back to an earlier
// phase (e.g. from "output" of one altitude to "scan" of the next).
inline double sliceFraction(double lo, double hi, int i, int n,
                            double sub = 0.0) {
  const double step = (n > 0) ? (hi - lo) / static_cast<double>(n) : (hi - lo);
  const double v = lo + step * (static_cast<double>(i) + sub);
  return v < lo ? lo : (v > hi ? hi : v);
}

// Wraps a progress callback so the fraction never decreases within one run.
// A report that would move the bar backwards is forwarded with the previous
// maximum instead (stage and message are kept, so the user still sees what the
// solver is doing). Pair it with a reset of the receiver at the start of a run.
inline ProgressFn monotonicProgress(ProgressFn fn) {
  struct State {
    std::mutex mu;
    double maxFraction = -1.0;
  };
  auto state = std::make_shared<State>();
  return [fn = std::move(fn), state](const Progress& p) {
    Progress q = p;
    {
      std::lock_guard<std::mutex> lk(state->mu);
      if (q.fraction >= 0.0) {
        if (q.fraction < state->maxFraction)
          q.fraction = state->maxFraction;
        else
          state->maxFraction = q.fraction;
      }
    }
    if (fn) fn(q);
  };
}

}  // namespace csolve
