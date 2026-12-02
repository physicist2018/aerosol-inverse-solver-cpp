// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <optional>
#include <string_view>
#include <vector>

namespace csolve::embedded {

// One cross-section table compiled into the binary.
struct Entry {
  std::string_view name;  // relative to bases/, e.g. base_sph_25/average/.../data.txt
  std::string_view text;  // exact bytes of the uncompressed data.txt
};

// All embedded tables, sorted by name. Empty when the build has no embedded
// data (CSOLVE_EMBED_BASES=OFF).
const std::vector<Entry>& tables();

// Exact lookup by relative name.
std::optional<Entry> find(std::string_view name);

// True if at least one embedded table lives under "<prefix>/".
bool hasPrefix(std::string_view prefix);

}  // namespace csolve::embedded
