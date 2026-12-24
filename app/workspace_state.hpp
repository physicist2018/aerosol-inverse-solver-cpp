// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Shared UI workspace model. Every front-end (CLI adapters, the Dear ImGui
// app, the browser/WebView clients) drives the solver through this state, so
// the option model (Args), the input data, the run flags and the persisted
// paths live in one place instead of being duplicated per UI.

#include <string>

#include "csolve/core/args.hpp"
#include "csolve/core/batch.hpp"
#include "csolve/core/measurement.hpp"

namespace csolve::app {

// One options model: csolve::Args (see args.hpp) is the single struct holding
// solver options; this struct groups it with the workspace payload.
struct WorkspaceState {
  // Model.
  csolve::Args args;
  csolve::MeasurementInput input;
  csolve::BatchInput batch;

  // Run mode flags.
  bool demo = true;
  bool batchMode = false;
  bool batchReport = false;
  bool batchReportOdt = false;

  // Source paths / raw editor buffers.
  std::string jsonPath;
  std::string batchPath;
  bool jsonRaw = false;
  bool batchRaw = false;
  bool batchLoaded = false;
  bool batchDirty = false;

  // Last status/error text (display-only).
  std::string status;
  std::string error;

  // UI preferences (view-only; not part of Args).
  bool distLogY = false;
  bool coefLogY = true;
  bool showBest = true;
  bool showCond = true;
  bool logAutoScroll = true;
  int maxBest = 20;
  int selectedSolution = 0;
  int selectedAlt = 0;
  int selectedM = 0;
};

}  // namespace csolve::app