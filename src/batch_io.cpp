// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "batch.hpp"
#include "common.hpp"
#include "strutil.hpp"
#include "types.hpp"

namespace csolve {

namespace {

struct ColSpec {
  bool dep = false;
  ChKind kind = ChKind::Alpha;
  double wlUm = 0.0;
  std::string name;
};

bool parseBatchColumnName(const std::string& nm, ColSpec& spec) {
  if (nm.size() < 2) return false;
  const std::string low = strutil::lower(nm);
  if (low.rfind("dep", 0) == 0) {
    const std::string digits = nm.substr(3);
    if (digits.empty()) return false;
    char* end = nullptr;
    const long wl = std::strtol(digits.c_str(), &end, 10);
    if (end != digits.c_str() + digits.size() || wl <= 0) return false;
    spec.dep = true;
    spec.wlUm = wl * 1e-3;
    spec.name = nm;
    return true;
  }
  if (low[0] != 'b' && low[0] != 'a') return false;
  for (std::size_t k = 1; k < nm.size(); ++k)
    if (nm[k] < '0' || nm[k] > '9') return false;
  char* end = nullptr;
  const long wl = std::strtol(nm.c_str() + 1, &end, 10);
  if (end != nm.c_str() + nm.size() || wl <= 0) return false;
  spec.kind = low[0] == 'b' ? ChKind::Beta : ChKind::Alpha;
  spec.wlUm = wl * 1e-3;
  spec.name = nm;
  return true;
}

}  // namespace

BatchInput parseBatchTxt(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("failed to open file: " + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return parseBatchText(ss.str(), path);
}

BatchInput parseBatchText(const std::string& text, const std::string& disp) {
  std::istringstream in(text);
  BatchInput b;
  std::vector<ColSpec> specs;
  bool haveHeader = false, haveRow = false;
  std::string line;
  while (std::getline(in, line)) {
    const std::string s(strutil::trim(line));
    if (s.empty() || s[0] == '#') continue;
    const std::vector<std::string> toks = strutil::fields(s);
    if (toks.empty()) continue;
    if (!haveHeader) {
      const std::string low = strutil::lower(toks[0]);
      if (low != "altitude" && low != "alt" && low != "h")
        throw std::runtime_error("first header field must be 'Altitude', got '" +
                                 toks[0] + "'");
      for (std::size_t i = 1; i < toks.size(); ++i) {
        ColSpec spec;
        if (!parseBatchColumnName(toks[i], spec))
          throw std::runtime_error(
              "unknown column name '" + toks[i] +
              "' (expected b<nm>, a<nm> or dep<nm>)");
        if (spec.dep) {
          for (const ColSpec& prev : specs)
            if (prev.dep && prev.wlUm == spec.wlUm)
              throw std::runtime_error("duplicate depolarization column '" +
                                       toks[i] + "'");
          b.depWl.push_back(spec.wlUm);
        } else {
          b.ch.push_back({spec.kind, spec.wlUm, spec.name});
        }
        specs.push_back(spec);
      }
      b.nch = static_cast<int>(b.ch.size());
      b.ndep = static_cast<int>(b.depWl.size());
      if (b.nch <= 0)
        throw std::runtime_error("no channels in header (expected b/a<nm>)");
      haveHeader = true;
      continue;
    }
    if (toks.size() != specs.size() + 1)
      throw std::runtime_error("expected " + std::to_string(specs.size()) +
                               " values per row, got " +
                               std::to_string(toks.size() - 1) + ": '" + s + "'");
    const auto hv = strutil::parseDouble(toks[0]);
    if (!hv)
      throw std::runtime_error("failed to parse line '" + s + "'");
    b.alt.push_back(*hv);
    for (std::size_t i = 0; i < specs.size(); ++i) {
      const auto v = strutil::parseDouble(toks[i + 1]);
      if (!v)
        throw std::runtime_error("failed to parse line '" + s + "'");
      if (specs[i].dep)
        b.dep.push_back(*v);
      else
        b.data.push_back(*v);
    }
    haveRow = true;
  }
  if (!haveHeader) throw std::runtime_error("file " + disp + " is empty");
  if (!haveRow)
    throw std::runtime_error("no altitude rows in file " + disp);
  b.nAlt = static_cast<int>(b.alt.size());
  return b;
}

std::string batchText(const BatchInput& b) {
  std::ostringstream o;
  o << "Altitude";
  for (const BatchChannel& ch : b.ch) {
    if (!ch.name.empty()) {
      o << ' ' << ch.name;
    } else {
      o << ' ' << (ch.kind == ChKind::Beta ? 'b' : 'a')
        << formatG6(ch.wlUm * 1e3);
    }
  }
  for (double wl : b.depWl) o << " dep" << formatG6(wl * 1e3);
  o << '\n';
  for (int i = 0; i < b.nAlt; ++i) {
    o << formatG6(b.alt[static_cast<std::size_t>(i)]);
    for (int j = 0; j < b.nch; ++j)
      o << ' '
        << formatG6(b.data[static_cast<std::size_t>(i * b.nch + j)]);
    for (int j = 0; j < b.ndep; ++j)
      o << ' '
        << formatG6(b.dep[static_cast<std::size_t>(i * b.ndep + j)]);
    o << '\n';
  }
  return o.str();
}

}  // namespace csolve
