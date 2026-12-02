// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "embedded.hpp"

#include <cstddef>
#include <string>
#include <vector>

#ifndef CSOLVE_NO_EMBEDDED_TABLES
#include "embedded_detail.hpp"
#endif

namespace csolve::embedded {

namespace {

std::vector<Entry> buildEntries() {
#ifdef CSOLVE_NO_EMBEDDED_TABLES
  return {};
#else
  std::vector<Entry> out;
  out.reserve(detail::kEntryCount);
  for (std::size_t i = 0; i < detail::kEntryCount; ++i) {
    const detail::RawEntry& r = detail::kEntries[i];
    out.push_back(
        Entry{std::string_view(r.name), std::string_view(r.data, r.size)});
  }
  return out;
#endif
}

}  // namespace

const std::vector<Entry>& tables() {
  static const std::vector<Entry> kTables = buildEntries();
  return kTables;
}

std::optional<Entry> find(std::string_view name) {
  for (const Entry& e : tables())
    if (e.name == name) return e;
  return std::nullopt;
}

bool hasPrefix(std::string_view prefix) {
  if (prefix.empty()) return false;
  for (const Entry& e : tables()) {
    if (e.name.size() <= prefix.size()) continue;
    if (e.name.compare(0, prefix.size(), prefix) != 0) continue;
    if (e.name[prefix.size()] == '/') return true;
  }
  return false;
}

}  // namespace csolve::embedded
