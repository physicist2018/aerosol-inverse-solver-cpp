// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <vector>

namespace csolve {

// Parses argv, runs the solver and maps errors to exit codes.
int runMain(const std::vector<std::string>& argv);

}  // namespace csolve
