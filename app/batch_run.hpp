// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Batch-run orchestration shared by every front-end (CLI adapters, the desktop
// app and the browser/WebView clients): reads the batch file, runs the
// inversion per altitude (optionally coupled through the lidar-ratio
// constraint), writes the batch output files and assembles the report
// material. The solver core stays free of this wiring.

#include "batch.hpp"
#include "console.hpp"
#include "progress.hpp"

namespace csolve::app {

void runBatch(const Args& a, Console& c, BatchResult* out = nullptr,
              const CancelToken* cancel = nullptr,
              const ProgressFn& progress = {});

}  // namespace csolve::app
