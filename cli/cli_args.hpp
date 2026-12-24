// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Command-line parsing and the usage text. This is CLI-adapter surface: the
// solver core exposes the Args model and validateArgs() only, so headless
// targets (GUI/Web/WASM) never link the option parser.

#include <string>
#include <vector>

#include "csolve/core/args.hpp"

namespace csolve {

// Throws std::runtime_error on invalid arguments. Runs the shared
// validateArgs() before returning (its warnings go to stderr).
Args parseArgs(const std::vector<std::string>& argv);

std::string usageText();

}  // namespace csolve