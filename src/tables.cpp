// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "tables.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string_view>

#include "common.hpp"
#include "strutil.hpp"

namespace csolve {

std::string Channel::name() const {
  std::string k = (kind == ChKind::Beta) ? "beta" : "alpha";
  return k + "(" + formatG6(wlUm * 1e3) + " nm)";
}

// Channel tick label as a Greek symbol with a subscript wavelength, e.g.
// beta at 355 nm -> "β_{355}" (enhanced-text subscript, no units).
std::string channelLabel(const Channel& c) {
  const std::string sym = (c.kind == ChKind::Beta) ? "β" : "α";
  return sym + "_{" + formatG6(c.wlUm * 1e3) + "}";
}

namespace {

int tokenIndex(const std::vector<std::string>& toks, const std::string& name) {
  for (std::size_t i = 0; i < toks.size(); ++i)
    if (toks[i] == name) return static_cast<int>(i);
  return -1;
}

}  // namespace

// Shared tail of the text and binary parsers: validates the columns, builds
// the log-log splines and fills a Table.
ParsedTable finalizeTable(std::vector<double> xs,
                          std::map<std::string, std::vector<double>> cols,
                          const std::string& disp, bool extrapolate) {
  const std::size_t n = xs.size();
  if (n < 3)
    throw std::runtime_error(disp + ": insufficient points (>= 3), found " +
                             std::to_string(n));
  for (std::size_t i = 1; i < n; ++i)
    if (!(xs[i] > xs[i - 1]))
      throw std::runtime_error(disp + ": x must be strictly increasing");
  for (const auto& entry : cols)
    if (entry.second.size() != n)
      throw std::runtime_error(disp + ": " + entry.first +
                               " column length mismatch");
  for (const char* nm : {"Cext", "Cback"}) {
    const auto it = cols.find(nm);
    if (it == cols.end()) continue;
    for (double v : it->second)
      if (!(v > 0) || !isFinite(v))
        throw std::runtime_error(disp + ": " + nm +
                                 " cross sections must be > 0 and finite");
  }

  auto validS = [&](const std::string& nm) {
    const auto it = cols.find(nm);
    if (it == cols.end()) return false;
    for (double v : it->second)
      if (!(v > 0) || !isFinite(v)) return false;
    return true;
  };

  double dxMax = 0.0;
  for (std::size_t i = 1; i < n; ++i)
    dxMax = std::max(dxMax, xs[i] - xs[i - 1]);

  ParsedTable out;
  Table& t = out.table;
  t.x = std::move(xs);
  t.xMin = t.x.front();
  t.xMax = t.x.back();
  t.extrapolate = extrapolate;
  t.path = disp;
  if (cols.find("Cext") != cols.end()) {
    t.hasCext = true;
    t.cext = std::move(cols["Cext"]);
  }
  if (cols.find("Cback") != cols.end()) {
    t.hasCback = true;
    t.cback = std::move(cols["Cback"]);
  }
  if (validS("S11")) {
    t.hasS11 = true;
    t.s11 = std::move(cols["S11"]);
  }
  if (validS("S22")) {
    t.hasS22 = true;
    t.s22 = std::move(cols["S22"]);
  }
  if (t.hasCext) t.spCext = logLogSpline(t.x, t.cext);
  if (t.hasCback) t.spCback = logLogSpline(t.x, t.cback);
  if (t.hasS11) t.spS11 = logLogSpline(t.x, t.s11);
  if (t.hasS22) t.spS22 = logLogSpline(t.x, t.s22);
  out.dxMax = dxMax;
  return out;
}

namespace {

struct TableColumns {
  std::map<std::string, int> ics, ixs;
  int ix = -1;
  int need = 0;
};

TableColumns scanTableHeader(const std::string& data, const std::string& disp) {
  static const std::vector<std::string> names = {"Cext", "Cback", "S11", "S22"};
  TableColumns tc;
  for (const auto& n : names) {
    tc.ics[n] = -1;
    tc.ixs[n] = -1;
  }
  for (const std::string& raw : strutil::splitLines(data)) {
    const std::string s(strutil::trimLeft(raw));
    if (s.empty() || s[0] != '#') continue;
    const std::vector<std::string> toks = strutil::fields(s.substr(1));
    if (toks.empty() || toks[0] != "x") continue;
    const int ix = tokenIndex(toks, "x");
    for (const auto& n : names) {
      if (tc.ics[n] >= 0) continue;
      const int ic = tokenIndex(toks, n);
      if (ic >= 0) {
        tc.ixs[n] = ix;
        tc.ics[n] = ic;
      }
    }
  }
  if (tc.ics["Cext"] < 0 && tc.ics["Cback"] < 0)
    throw std::runtime_error(
        disp + ": mkbase-format header with columns 'x' and 'Cext' not found");

  tc.ix = -1;
  tc.need = 0;
  for (const auto& n : names) {
    if (tc.ics[n] < 0) continue;
    if (tc.ix < 0)
      tc.ix = tc.ixs[n];
    else if (tc.ixs[n] != tc.ix)
      throw std::runtime_error(
          disp + ": Cext/Cback/S11/S22 come from headers with different x "
                 "positions - ambiguous table format");
    tc.need = std::max(tc.need, tc.ics[n] + 1);
  }
  tc.need = std::max(tc.need, tc.ix + 1);
  return tc;
}


}  // namespace

std::string mTableDirname(double re, double im) {
  if (re == 0) re = 0;  // normalise negative zero
  if (im == 0) im = 0;
  char buf[128];
  std::snprintf(buf, sizeof(buf), "mre_%.2f_mim_%.5f", re, im);
  return buf;
}

bool parseMDirname(const std::string& name, double& re, double& im) {
  const std::string prefix = "mre_";
  if (name.rfind(prefix, 0) != 0) return false;
  const std::string rest = name.substr(prefix.size());
  const std::size_t p = rest.find("_mim_");
  if (p == std::string::npos) return false;
  const auto r = strutil::parseDouble(strutil::trimLeft(rest.substr(0, p)));
  const auto m = strutil::parseDouble(strutil::trimLeft(rest.substr(p + 5)));
  if (!r || !m) return false;
  re = *r;
  im = *m;
  return true;
}

ParsedTable parseTable(const std::string& data, const std::string& disp,
                       bool extrapolate) {
  static const std::vector<std::string> names = {"Cext", "Cback", "S11", "S22"};
  const TableColumns tc = scanTableHeader(data, disp);

  std::vector<double> xs;
  std::map<std::string, std::vector<double>> cols;
  for (const std::string& raw : strutil::splitLines(data)) {
    const std::string s0(strutil::trimLeft(raw));
    if (s0.empty() || s0[0] == '#') continue;
    const std::string s(strutil::trimRight(s0));
    const std::vector<std::string> toks = strutil::fields(s);
    if (static_cast<int>(toks.size()) < tc.need)
      throw std::runtime_error(disp + ": no required column in row: '" + s + "'");
    const auto xv = strutil::parseDouble(toks[static_cast<std::size_t>(tc.ix)]);
    if (!xv)
      throw std::runtime_error(disp + ": failed to parse column x in row: '" + s + "'");
    xs.push_back(*xv);
    for (const auto& n : names) {
      const int ic = tc.ics.at(n);
      if (ic < 0) continue;
      const auto v = strutil::parseDouble(toks[static_cast<std::size_t>(ic)]);
      if (!v)
        throw std::runtime_error(disp + ": failed to parse " + n + " in row: '" + s + "'");
      cols[n].push_back(*v);
    }
  }

  return finalizeTable(std::move(xs), std::move(cols), disp, extrapolate);
}


double tableCrossSection(const Table& t, bool useCback, double x) {
  const Spline& sp = useCback ? t.spCback : t.spCext;
  if (sp.empty())
    throw std::runtime_error(t.path + ": required cross-section column is missing");
  return std::exp(sp.eval(std::log(x)));
}


namespace {

// Index/weight of the linear interpolation bracket of `v` in ascending `g`.
// Clamps to the ends (i0 == i1) when `v` is outside the grid.
struct Bracket {
  int i0 = 0, i1 = 0;
  double w = 0.0;
};

Bracket bracketOf(const std::vector<double>& g, double v) {
  Bracket b;
  const int n = static_cast<int>(g.size());
  if (n == 0) return b;
  if (v <= g.front()) {
    b.i0 = b.i1 = 0;
    return b;
  }
  if (v >= g.back()) {
    b.i0 = b.i1 = n - 1;
    return b;
  }
  const int lo = findInterval(g, v);
  const int hi = lo + 1;
  const double g0 = g[static_cast<std::size_t>(lo)];
  const double g1 = g[static_cast<std::size_t>(hi)];
  b.i0 = lo;
  b.i1 = hi;
  b.w = (g1 > g0) ? (v - g0) / (g1 - g0) : 0.0;
  return b;
}

}  // namespace

std::unique_ptr<Table> interpolateTableM(TableRepository& src, double re,
                                        double im, bool extrapolate,
                                        const Table* fallback) {
  std::vector<double> reG, imG;
  std::set<std::pair<double, double>> avail;
  for (const auto& v : src.collectAvailable()) {
    reG.push_back(v.first);
    imG.push_back(v.second);
    avail.insert(v);
  }
  std::sort(reG.begin(), reG.end());
  reG.erase(std::unique(reG.begin(), reG.end()), reG.end());
  std::sort(imG.begin(), imG.end());
  imG.erase(std::unique(imG.begin(), imG.end()), imG.end());
  if (reG.size() < 2 || imG.size() < 2) return nullptr;
  if (re < reG.front() || re > reG.back() || im < imG.front() ||
      im > imG.back())
    return nullptr;

  const Bracket br = bracketOf(reG, re);
  const Bracket bi = bracketOf(imG, im);
  const double re0 = reG[static_cast<std::size_t>(br.i0)];
  const double re1 = reG[static_cast<std::size_t>(br.i1)];
  const double im0 = imG[static_cast<std::size_t>(bi.i0)];
  const double im1 = imG[static_cast<std::size_t>(bi.i1)];

  // Only interpolate inside a full-product grid cell.
  if (avail.count({re0, im0}) == 0 || avail.count({re1, im0}) == 0 ||
      avail.count({re0, im1}) == 0 || avail.count({re1, im1}) == 0)
    return nullptr;

  const Table& t00 = src.get(re0, im0, extrapolate);
  const Table& t10 = src.get(re1, im0, extrapolate);
  const Table& t01 = src.get(re0, im1, extrapolate);
  const Table& t11 = src.get(re1, im1, extrapolate);

  const std::size_t nx = t00.x.size();
  if (t10.x.size() != nx || t01.x.size() != nx || t11.x.size() != nx)
    return nullptr;

  const double w00 = (1.0 - br.w) * (1.0 - bi.w);
  const double w10 = br.w * (1.0 - bi.w);
  const double w01 = (1.0 - br.w) * bi.w;
  const double w11 = br.w * bi.w;

  auto out = std::make_unique<Table>();
  Table& t = *out;
  t.x = t00.x;
  t.xMin = t.x.front();
  t.xMax = t.x.back();
  t.extrapolate = extrapolate;
  t.path = "interp:m(" + formatG6(re) + "," + formatG6(im) + ")";

  auto blend = [&](const std::vector<double>& c00,
                   const std::vector<double>& c10,
                   const std::vector<double>& c01,
                   const std::vector<double>& c11,
                   std::vector<double>& dst) {
    dst.resize(nx);
    for (std::size_t k = 0; k < nx; ++k)
      dst[k] = w00 * c00[k] + w10 * c10[k] + w01 * c01[k] + w11 * c11[k];
  };

  if (t00.hasCext && t10.hasCext && t01.hasCext && t11.hasCext) {
    t.hasCext = true;
    blend(t00.cext, t10.cext, t01.cext, t11.cext, t.cext);
  } else if (fallback && fallback->hasCext) {
    t.hasCext = true;
    t.cext = fallback->cext;
  }
  if (t00.hasCback && t10.hasCback && t01.hasCback && t11.hasCback) {
    t.hasCback = true;
    blend(t00.cback, t10.cback, t01.cback, t11.cback, t.cback);
  } else if (fallback && fallback->hasCback) {
    t.hasCback = true;
    t.cback = fallback->cback;
  }
  if (t00.hasS11 && t10.hasS11 && t01.hasS11 && t11.hasS11) {
    t.hasS11 = true;
    blend(t00.s11, t10.s11, t01.s11, t11.s11, t.s11);
  } else if (fallback && fallback->hasS11) {
    t.hasS11 = true;
    t.s11 = fallback->s11;
  }
  if (t00.hasS22 && t10.hasS22 && t01.hasS22 && t11.hasS22) {
    t.hasS22 = true;
    blend(t00.s22, t10.s22, t01.s22, t11.s22, t.s22);
  } else if (fallback && fallback->hasS22) {
    t.hasS22 = true;
    t.s22 = fallback->s22;
  }

  if (t.hasCext) t.spCext = logLogSpline(t.x, t.cext);
  if (t.hasCback) t.spCback = logLogSpline(t.x, t.cback);
  if (t.hasS11) t.spS11 = logLogSpline(t.x, t.s11);
  if (t.hasS22) t.spS22 = logLogSpline(t.x, t.s22);
  return out;
}

Channels channelsForTable(const Table& tab, const std::vector<Channel>& base,
                          double refWl, double cbackScale) {
  Channels out;
  out.ch.reserve(base.size());
  for (const Channel& b : base) {
    Channel ch = b;
    ch.tab = &tab;
    ch.refWlUm = refWl;
    ch.cbackScale = (ch.kind == ChKind::Beta) ? cbackScale : 1.0;
    if (ch.kind == ChKind::Alpha && !tab.hasCext)
      throw std::runtime_error(
          tab.path +
          ": mkbase-format header with columns 'x' and 'Cext' not found");
    if (ch.kind == ChKind::Beta && !tab.hasCback)
      throw std::runtime_error(
          tab.path +
          ": mkbase-format header with columns 'x' and 'Cback' not found");
    out.cap = std::min(out.cap, tab.xMax * ch.wlUm / (2.0 * kPi));
    out.capLo = std::max(out.capLo, tab.xMin * ch.wlUm / (2.0 * kPi));
    out.ch.push_back(ch);
  }
  return out;
}

Channels loadTableChannels(TableRepository& src, double mre, double mim,
                           const std::vector<Channel>& base, bool extrapolate,
                           double refWl, double cbackScale) {
  return channelsForTable(src.get(mre, mim, extrapolate), base, refWl,
                          cbackScale);
}

namespace {

// log-space linspace of n points from lo to hi (inclusive). n <= 1 yields a
// single point at sqrt(lo*hi) (the geometric midpoint).
std::vector<double> logLinspace(double lo, double hi, int n) {
  if (n <= 0) return {};
  if (n == 1) return {(lo > 0.0 && hi > 0.0) ? std::sqrt(lo * hi) : 0.5 * (lo + hi)};
  if (!(hi > lo) || !(lo > 0.0)) {
    // Fallback to linear linspace when log-space is not well-defined.
    std::vector<double> out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
      out[static_cast<std::size_t>(i)] =
          lo + (hi - lo) * static_cast<double>(i) / static_cast<double>(n - 1);
    return out;
  }
  const double lLo = std::log(lo);
  const double lHi = std::log(hi);
  std::vector<double> out(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(n - 1);
    out[static_cast<std::size_t>(i)] = std::exp(lLo + t * (lHi - lLo));
  }
  return out;
}

}  // namespace

std::vector<double> refinedImGrid(
    const std::vector<std::pair<double, double>>& avail, int nMIm) {
  if (nMIm <= 0) return {};
  if (avail.empty()) return logLinspace(0.0, 0.0, nMIm);
  double imMin = std::numeric_limits<double>::infinity();
  double imMax = -std::numeric_limits<double>::infinity();
  for (const auto& v : avail) {
    if (v.second < imMin) imMin = v.second;
    if (v.second > imMax) imMax = v.second;
  }
  // For the pure-absorbing endpoint (Im = 0) keep imMin at 0 so the grid
  // covers both absorbing and non-absorbing regimes; logLinspace handles
  // imMin == 0 by falling back to linear below.
  return logLinspace(imMin, imMax, nMIm);
}

std::pair<Channels, std::unique_ptr<Table>>
loadTableChannelsSynthetic(TableRepository& src, double mre, double mim,
                           const std::vector<Channel>& base,
                           bool extrapolate, double refWl,
                           double cbackScale) {
  // Fast path: exact table node — `tab` lives in the repository cache, so the
  // returned Channels' `ch[i].tab` raw pointers stay valid as long as the
  // caller holds the cache (the repository itself).
  try {
    Channels chs = channelsForTable(src.get(mre, mim, extrapolate), base,
                                    refWl, cbackScale);
    return {std::move(chs), nullptr};
  } catch (const std::exception&) {
    // Fall through to interpolation. We swallow the exception deliberately;
  }
  std::unique_ptr<Table> tab = interpolateTableM(src, mre, mim, extrapolate,
                                                /*fallback=*/nullptr);
  if (!tab) {
    throw std::runtime_error(
        "no tabular kernel at m = " + formatG6(mre) + "+" + formatG6(mim) +
        "j: outside (Re, Im) grid and surrounding cell is not a full product "
        "of available tables; refine --nmim or extend the tables");
  }
  // `tab` is owned by the returned unique_ptr; `channelsForTable` stores
  // `&*tab` into `chs.ch[i].tab`, so the caller MUST retain the unique_ptr
  // for as long as it keeps the Channels alive.
  Channels chs = channelsForTable(*tab, base, refWl, cbackScale);
  return {std::move(chs), std::move(tab)};
}

}  // namespace csolve
