// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Measurement input model: the data of one single run, independent of how it
// was loaded (JSON file, the GUI/Web editor, or generated in demo mode).
// The JSON reader/writer lives in json.hpp (csolve_data).

#include <vector>

#include "tables.hpp"

namespace csolve {

struct MeasurementInput {
  std::vector<Channel> channels;
  std::vector<double> g1;
  std::vector<double> depWl;
  std::vector<double> depVal;
  bool hasMRe = false, hasMIm = false;
  double mRe = 0.0, mIm = 0.0;
};

}  // namespace csolve
