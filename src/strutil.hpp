// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Small string helpers shared by the text/batch parsers and report writers.
// All views are non-owning; callers must keep the source string alive.
namespace csolve::strutil {

inline bool isSpace(char c) {
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

inline std::string_view trimLeft(std::string_view s) {
  std::size_t i = 0;
  while (i < s.size() && isSpace(s[i])) ++i;
  return s.substr(i);
}

inline std::string_view trimRight(std::string_view s) {
  std::size_t i = s.size();
  while (i > 0 && isSpace(s[i - 1])) --i;
  return s.substr(0, i);
}

inline std::string_view trim(std::string_view s) {
  return trimRight(trimLeft(s));
}

// Whitespace-separated tokens.
inline std::vector<std::string> fields(std::string_view s) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && isSpace(s[i])) ++i;
    if (i >= s.size()) break;
    const std::size_t j = i;
    while (i < s.size() && !isSpace(s[i])) ++i;
    out.emplace_back(s.substr(j, i - j));
  }
  return out;
}

// Splits on '\n' with every newline acting as a separator, so a trailing
// newline yields a final empty line.
inline std::vector<std::string> splitLines(std::string_view s) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i <= s.size()) {
    const std::size_t j = s.find('\n', i);
    if (j == std::string_view::npos) {
      out.emplace_back(s.substr(i));
      break;
    }
    out.emplace_back(s.substr(i, j - i));
    i = j + 1;
  }
  return out;
}

// Full-string parse: nullopt for empty input or trailing garbage.
inline std::optional<double> parseDouble(std::string_view s) {
  if (s.empty()) return std::nullopt;
  const std::string tmp(s);
  char* end = nullptr;
  const double v = std::strtod(tmp.c_str(), &end);
  if (end != tmp.c_str() + tmp.size()) return std::nullopt;
  return v;
}

inline std::string lower(std::string_view s) {
  std::string out(s);
  for (char& ch : out)
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

}  // namespace csolve::strutil
