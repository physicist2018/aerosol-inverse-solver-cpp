// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Batch-run orchestration shared by every front-end (CLI adapters, the desktop
// app and the browser/WebView clients): reads the batch file, runs the
// inversion per altitude (optionally coupled through the lidar-ratio
// constraint), writes the batch output files and assembles the report
// material. The solver core stays free of this wiring.

#include "csolve/core/batch.hpp"
#include "csolve/core/console.hpp"
#include "csolve/core/progress.hpp"

namespace csolve::app {

void runBatch(const Args& a, Console& c, BatchResult* out = nullptr,
              const CancelToken* cancel = nullptr,
              const ProgressFn& progress = {});

// Same orchestration but the caller already parsed the BatchInput. Skips the
// write-then-parse tmp file dance the desktop/web UIs used to do (plan P3-5).
void runBatchFrom(const Args& a, csolve::BatchInput input, Console& c,
                  BatchResult* out = nullptr,
                  const CancelToken* cancel = nullptr,
                  const ProgressFn& progress = {});

}  // namespace csolve::app
