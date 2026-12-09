// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Project-wide precompiled header: stable system and third-party headers only.
// Included transitively by every first-party target (see CMakeLists.txt), so it
// is parsed once per target instead of once per translation unit.
//
// Rules for this file:
//   * only headers that rarely change (the C++ standard library, Eigen);
//   * no project headers (they change too often and would needlessly rebuild
//     the PCH);
//   * no platform headers (<windows.h>, <unistd.h>, <pthread.h>, <mach/*>,
//     GL/GLFW, ...) and no headers that rely on per-TU macros such as
//     NOMINMAX / WIN32_LEAN_AND_MEAN.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <numeric>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <Eigen/Dense>
