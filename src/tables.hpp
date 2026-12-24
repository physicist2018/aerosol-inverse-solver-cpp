// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "spline.hpp"
#include "types.hpp"

namespace csolve::embedded {
struct Entry;
}

namespace csolve {

// Cross-section table in mkbase / mkbase_spheres format.
struct Table {
  std::vector<double> x, cext, cback, s11, s22;
  bool hasCext = false, hasCback = false, hasS11 = false, hasS22 = false;
  Spline spCext, spCback, spS11, spS22;
  double xMin = 0.0, xMax = 0.0;
  bool extrapolate = false;
  mutable bool sClampWarned = false;
  mutable bool specClampWarned = false;
  std::string path;
};

struct Channel {
  ChKind kind = ChKind::Beta;
  double wlUm = 0.0;
  const Table* tab = nullptr;
  double refWlUm = 0.0;
  double cbackScale = 1.0;

  [[nodiscard]] std::string name() const;
};

// Plot-style label "β_{532}" for a channel.
std::string channelLabel(const Channel& c);

struct Channels {
  std::vector<Channel> ch;
  // Upper coverage limit: min over channels of x_max*lambda/(2*pi).
  double cap = std::numeric_limits<double>::infinity();
  // Lower coverage limit: max over channels of x_min*lambda/(2*pi).
  double capLo = 0.0;
};

struct ParsedTable {
  Table table;
  double dxMax = 0.0;
};

std::string mTableDirname(double re, double im);
bool parseMDirname(const std::string& name, double& re, double& im);
ParsedTable parseTable(const std::string& data, const std::string& disp,
                       bool extrapolate);
ParsedTable parseEmbeddedTable(const embedded::Entry& entry, bool extrapolate);
double tableCrossSection(const Table& t, bool useCback, double x);

// Shared tail of the text and binary parsers: assembles the splines, checks
// the grid and reports the largest x step. Exposed so the embedded-table
// parser can reuse it without duplicating the validation logic.
ParsedTable finalizeTable(std::vector<double> xs,
                          std::map<std::string, std::vector<double>> cols,
                          const std::string& disp, bool extrapolate);

// Read-only access to a set of cross-section tables at (re, im) points.
// Implementations may read from files (bases/<dir>/mre_*_mim_*/data.txt) or
// from tables embedded in the binary.
class TableRepository {
 public:
  virtual ~TableRepository() = default;

  [[nodiscard]] virtual const std::string& label() const = 0;
  [[nodiscard]] virtual bool isBuiltin() const = 0;
  [[nodiscard]] virtual bool isEmbedded() const = 0;
  [[nodiscard]] virtual std::string describe() const = 0;

  virtual std::vector<std::pair<double, double>> collectAvailable() const = 0;
  virtual const Table& get(double re, double im, bool extrapolate) = 0;
};

// Creates table repositories. The core only depends on this interface; the
// default implementation (files + embedded tables) lives in the data layer.
class TableRepositoryFactory {
 public:
  virtual ~TableRepositoryFactory() = default;

  // Maps a built-in --type value to bases/<dir> (honours CSOLVE_BASES),
  // falling back to the tables embedded in the binary.
  virtual std::shared_ptr<TableRepository> builtin(
      const std::string& type) const = 0;

  // Embedded source for a built-in type, ignoring CSOLVE_BASES.
  virtual std::shared_ptr<TableRepository> embedded(
      const std::string& type) const = 0;

  // Directory with mre_<re>_mim_<im>/data.txt subdirectories.
  virtual std::shared_ptr<TableRepository> fromDir(
      const std::string& dir, const std::string& label) const = 0;
};

// Default factory backed by the filesystem and the embedded tables.
std::shared_ptr<TableRepositoryFactory> defaultTableRepositoryFactory();

// Synthetic table at (re, im) via bilinear interpolation of the surrounding
// (mre, mim) grid tables at fixed x (blend of the raw cross-section columns,
// log-log splines on the result). Returns nullptr when (re, im) lies outside
// the grid or the surrounding cell is not a full product of available tables.
// `fallback` (optional) supplies column values when the surrounding tables do
// not all carry the same columns.
std::unique_ptr<Table> interpolateTableM(TableRepository& src, double re,
                                        double im, bool extrapolate,
                                        const Table* fallback = nullptr);

// Build Channels bound to `tab`; throws when a requested channel column is
// missing from the table header.
Channels channelsForTable(const Table& tab, const std::vector<Channel>& base,
                          double refWl, double cbackScale);

Channels loadTableChannels(TableRepository& src, double mre, double mim,
                           const std::vector<Channel>& base, bool extrapolate,
                           double refWl, double cbackScale);

// Same as `loadTableChannels`, but for points outside the discrete table
// grid it falls back to bilinear interpolation over the surrounding
// (mRe, mIm) cell. Used by the refined-Im scan path. The four corner
// tables are cached internally via `src`'s own cache; the synthetic table
// itself is rebuilt each call (cheap; kernels build their own splines).
//
// Returns (channels, owned). `owned` is non-null only when the synthetic
// path was taken — callers that keep `channels` alive past the call must
// also retain `owned` for the synthetic `Channel::tab` to remain valid.
// When the exact-node path was taken, `channels.ch[i].tab` points into the
// repository cache and `owned` is null.
std::pair<Channels, std::unique_ptr<Table>>
loadTableChannelsSynthetic(TableRepository& src, double mre, double mim,
                           const std::vector<Channel>& base,
                           bool extrapolate, double refWl,
                           double cbackScale);

// Build a log-spaced Im grid of `nMIm` points between the min and max Im
// over all (mRe, mIm) pairs in `avail`. nMIm <= 1 returns a single point
// at the geometric mean of imMin/imMax. Used by the refined-Im scan.
std::vector<double> refinedImGrid(
    const std::vector<std::pair<double, double>>& avail, int nMIm);

}  // namespace csolve
