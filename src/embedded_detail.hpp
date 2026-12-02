// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <cstddef>

// Definitions produced by tools/embed_tables.cpp. The generated translation
// unit (embedded_bases.cpp) includes this header and defines these symbols.
namespace csolve::embedded::detail {

struct RawEntry {
  const char* name;  // relative to bases/, e.g. base_sph_25/average/.../data.txt
  const char* data;  // exact bytes of the uncompressed data.txt
  std::size_t size;
};

extern const RawEntry kEntries[];
extern const std::size_t kEntryCount;

}  // namespace csolve::embedded::detail
