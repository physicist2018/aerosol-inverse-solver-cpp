// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// CRC-32 (ISO-HDLC, polynomial 0xEDB88320) used by the zip report writer,
// the embedded-tables blob and its generator tool.
namespace csolve {

namespace detail {
inline const std::array<std::uint32_t, 256>& crc32Table() {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k)
        c = (c & 1u) != 0u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  return table;
}
}  // namespace detail

inline std::uint32_t crc32(const std::uint8_t* data, std::size_t len) {
  const auto& table = detail::crc32Table();
  std::uint32_t c = 0xFFFFFFFFu;
  for (std::size_t i = 0; i < len; ++i)
    c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

inline std::uint32_t crc32(std::string_view data) {
  return crc32(reinterpret_cast<const std::uint8_t*>(data.data()),
               data.size());
}

}  // namespace csolve
