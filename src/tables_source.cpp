// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "tables.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"
#include "embedded.hpp"

namespace csolve {

namespace fs = std::filesystem;

ParsedTable parseEmbeddedTable(const embedded::Entry& entry, bool extrapolate) {
  const std::string disp = "embedded:" + std::string(entry.name);
  const embedded::TableData& d = entry.table;
  const std::size_t n = d.rows;
  if (n == 0) throw std::runtime_error(disp + ": empty table");

  std::vector<double> xs(n);
  for (std::size_t i = 0; i < n; ++i)
    xs[i] = embedded::decodeF64(d.grid + i * sizeof(double));

  std::map<std::string, std::vector<double>> cols;
  std::size_t off = 0;
  auto load = [&](const char* name, std::uint8_t bit) {
    if ((d.mask & bit) == 0) return;
    std::vector<double> v(n);
    for (std::size_t i = 0; i < n; ++i)
      v[i] = static_cast<double>(
          embedded::decodeF32(d.values + (off + i) * sizeof(float)));
    off += n;
    cols[name] = std::move(v);
  };
  load("Cext", embedded::kColCext);
  load("Cback", embedded::kColCback);
  load("S11", embedded::kColS11);
  load("S22", embedded::kColS22);
  if (cols.empty())
    throw std::runtime_error(disp + ": no cross-section columns");

  return finalizeTable(std::move(xs), std::move(cols), disp, extrapolate);
}

namespace {

const std::map<std::string, std::string>& builtinDirs() {
  static const std::map<std::string, std::string> dirs = {
      {"sphere", "base_sph_25/average"},
      {"spheroid", "base_sphrd_25/average"},
      {"agglomerate", "large_aggl_100/average"},
      {"agglomerate-cs", "large_aggl_100_cs/average"},
  };
  return dirs;
}

// Repository over a directory with mre_<re>_mim_<im>/data.txt subdirectories
// or over the tables embedded in the binary.
class FileTableRepository final : public TableRepository {
 public:
  enum class Backing { Files, Embedded };

  FileTableRepository(std::string dir, std::string label, bool builtin)
      : dir_(std::move(dir)), label_(std::move(label)), builtin_(builtin) {}

  FileTableRepository(std::string label, bool builtin, Backing backing,
                      std::string embedPrefix)
      : label_(std::move(label)),
        builtin_(builtin),
        backing_(backing),
        embedPrefix_(std::move(embedPrefix)) {}

  [[nodiscard]] const std::string& label() const override { return label_; }
  [[nodiscard]] bool isBuiltin() const override { return builtin_; }
  [[nodiscard]] bool isEmbedded() const override {
    return backing_ == Backing::Embedded;
  }

  std::string describe() const override {
    if (backing_ == Backing::Embedded)
      return "builtin " + label_.substr(std::string("builtin:").size()) +
             " (embedded in binary)";
    if (builtin_)
      return "builtin " + label_.substr(std::string("builtin:").size()) + " (" +
             dir_ + ")";
    return "external directory " + dir_;
  }

  std::vector<std::pair<double, double>> collectAvailable() const override {
    std::vector<std::pair<double, double>> vals;
    auto add = [&](double re, double im) {
      for (const auto& v : vals)
        if (v.first == re && v.second == im) return;
      vals.emplace_back(re, im);
    };

    if (backing_ == Backing::Embedded) {
      const std::string prefix = embedPrefix_ + "/";
      for (const embedded::Entry& e : embedded::tables()) {
        if (e.name.size() <= prefix.size()) continue;
        if (e.name.compare(0, prefix.size(), prefix) != 0) continue;
        add(e.re, e.im);
      }
    } else {
      std::error_code ec;
      if (!fs::is_directory(dir_, ec))
        throw std::runtime_error("table directory not found: " + label_);
      for (const auto& entry : fs::directory_iterator(dir_, ec)) {
        if (!entry.is_directory()) continue;
        double re = 0, im = 0;
        if (!parseMDirname(entry.path().filename().string(), re, im)) continue;
        if (!locate(re, im)) continue;
        add(re, im);
      }
    }

    std::sort(vals.begin(), vals.end(), [](const auto& a, const auto& b) {
      const int c = compareFloats(a.first, b.first);
      if (c != 0) return c < 0;
      return compareFloats(a.second, b.second) < 0;
    });
    return vals;
  }

  const Table& get(double re, double im, bool extrapolate) override {
    const auto key = std::make_tuple(re, im, extrapolate);
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;

    const auto where = locate(re, im);
    if (!where) {
      if (backing_ == Backing::Embedded)
        throw std::runtime_error("embedded table not found: " + embedPrefix_ +
                                 "/" + mTableDirname(re, im) + "/data.txt");
      throw std::runtime_error(
          "table directory not found: " +
          (fs::path(dir_) / mTableDirname(re, im)).string() +
          "/data.txt (compressed .gz tables are not supported)");
    }

    ParsedTable pt;
    if (backing_ == Backing::Embedded) {
      const auto entry = embedded::find(*where);
      if (!entry)
        throw std::runtime_error("embedded table not found: " + *where);
      pt = parseEmbeddedTable(*entry, extrapolate);
    } else {
      std::ifstream in(*where, std::ios::binary);
      if (!in)
        throw std::runtime_error("cross-section table file not found: " + *where);
      std::ostringstream ss;
      ss << in.rdbuf();
      pt = parseTable(ss.str(), *where, extrapolate);
    }
    if (pt.dxMax > 1.0 && !warnedDx_) {
      warnedDx_ = true;
      std::fprintf(stderr,
                   "[warning] tables %s: large step in x (max dx = %g); "
                   "Mie ripple may not be resolved\n",
                   label_.c_str(), pt.dxMax);
    }
    return cache_.emplace(key, std::move(pt.table)).first->second;
  }

 private:
  std::optional<std::string> locate(double re, double im) const {
    if (backing_ == Backing::Embedded) {
      const std::string name =
          embedPrefix_ + "/" + mTableDirname(re, im) + "/data.txt";
      if (embedded::find(name)) return name;
      return std::nullopt;
    }
    const fs::path p = fs::path(dir_) / mTableDirname(re, im) / "data.txt";
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return p.string();
    return std::nullopt;
  }

  std::string dir_;
  std::string label_;
  bool builtin_ = false;
  bool warnedDx_ = false;
  Backing backing_ = Backing::Files;
  std::string embedPrefix_;
  std::map<std::tuple<double, double, bool>, Table> cache_;
};

class DefaultTableRepositoryFactory final : public TableRepositoryFactory {
 public:
  // Each call returns a fresh repository: repositories keep mutable caches.
  std::shared_ptr<TableRepository> builtin(const std::string& type) const override {
    const auto& dirs = builtinDirs();
    const auto it = dirs.find(type);
    if (it == dirs.end())
      throw std::runtime_error(
          "unknown built-in table set '" + type +
          "' (expected sphere, spheroid, agglomerate or agglomerate-cs; "
          "mixtures are not ported)");
    const std::string& rel = it->second;

    const char* env = std::getenv("CSOLVE_BASES");
    if (env && *env) {
      const fs::path dir = fs::path(env) / rel;
      std::error_code ec;
      if (!fs::is_directory(dir, ec))
        throw std::runtime_error(
            "built-in table set '" + type + "' is not available at " +
            dir.string() +
            " - copy the tables there, unset CSOLVE_BASES, or use --tables DIR");
      return std::make_shared<FileTableRepository>(dir.string(),
                                                   "builtin:" + type, true);
    }

    if (csolve::embedded::hasPrefix(rel)) return embedded(type);

    // Embedding is disabled: keep the historical ./bases lookup.
    const fs::path dir = fs::path("bases") / rel;
    std::error_code ec;
    if (!fs::is_directory(dir, ec))
      throw std::runtime_error(
          "built-in table set '" + type +
          "' is not embedded in this build and is not available at " +
          dir.string() +
          " - rebuild with CSOLVE_EMBED_BASES=ON, copy the tables there, set "
          "CSOLVE_BASES, or use --tables DIR");
    return std::make_shared<FileTableRepository>(dir.string(), "builtin:" + type,
                                                 true);
  }

  std::shared_ptr<TableRepository> embedded(const std::string& type) const override {
    const auto& dirs = builtinDirs();
    const auto it = dirs.find(type);
    if (it == dirs.end())
      throw std::runtime_error("unknown built-in table set '" + type + "'");
    if (!csolve::embedded::hasPrefix(it->second))
      throw std::runtime_error("built-in table set '" + type +
                               "' is not embedded in this build");
    return std::make_shared<FileTableRepository>(
        "builtin:" + type, true, FileTableRepository::Backing::Embedded,
        it->second);
  }

  std::shared_ptr<TableRepository> fromDir(const std::string& dir,
                                           const std::string& label) const override {
    return std::make_shared<FileTableRepository>(dir, label, false);
  }
};

}  // namespace

std::shared_ptr<TableRepositoryFactory> defaultTableRepositoryFactory() {
  static const std::shared_ptr<DefaultTableRepositoryFactory> instance =
      std::make_shared<DefaultTableRepositoryFactory>();
  return instance;
}

}  // namespace csolve
