// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Localised stage captions used by every front-end. The two styles keep the
// exact texts each UI has always shown: the desktop captions are longer, the
// browser captions are compact.

#include "csolve/core/types.hpp"

namespace csolve::app {

enum class StageNameStyle {
  Desktop,  // Dear ImGui status line / progress window
  Web       // browser status bar (/api/status "stage" field)
};

const char* stageName(csolve::Stage s, StageNameStyle style);

}  // namespace csolve::app