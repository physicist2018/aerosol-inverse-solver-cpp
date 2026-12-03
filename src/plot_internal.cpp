// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "plot_internal.hpp"

#ifdef CSOLVE_PLOT_INTERNAL

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdint.h>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"

// Vendored, header-only, dependency-free SVG renderer (0BSD).
#include "signalsmith-plot/plot.h"

namespace csolve {
namespace {

namespace fs = std::filesystem;
namespace sp = signalsmith::plot;

using sp::Axis;
using sp::Figure;
using sp::Line2D;
using sp::Plot2D;
using sp::PlotStyle;

// Panel sizes in points.
constexpr double kPanelW = 300.0;
constexpr double kPanelH = 230.0;
constexpr double kSingleW = 380.0;
constexpr double kSingleH = 280.0;

// Colour slots in the palette built by makeStyle().
constexpr const char *kDataCol = "#1f4e79";
constexpr const char *kMeasCol = "#c0392b";
constexpr const char *kAuxCol = "#2e7d32";
constexpr const char *kCompCol = "#2c3e50";
constexpr const char *kBandCol = "#8fb0cc";
constexpr int kIdxData = 0;
constexpr int kIdxMeas = 1;
constexpr int kIdxAux = 2;
constexpr int kIdxComp = 3;
constexpr int kIdxBand = 4;
constexpr int kIdxBest = 8;
constexpr int kIdxAxis = 9;

// Solid colours cycled by multi-series plots (skips band/best slots).
constexpr int kSeriesIdx[] = {0, 1, 2, 3, 5, 6, 7};
constexpr int kNumSeriesIdx = static_cast<int>(sizeof(kSeriesIdx) / sizeof(kSeriesIdx[0]));

double log10d(double v) { return std::log10(v); }

double at(const std::vector<double> &v, std::size_t i) {
  return i < v.size() ? v[i] : std::numeric_limits<double>::quiet_NaN();
}

PlotStyle makeStyle(const PlotOptions &po) {
  PlotStyle st = PlotStyle::defaultStyle().copy();
  // Same palette as the gnuplot backend, plus extra series colours and a
  // translucent grey for the individual ("best") solutions.
  st.colours = {kDataCol,  kMeasCol, kAuxCol, kCompCol, kBandCol,
                "#8e44ad", "#e67e22", "#16a085",
                "rgba(120,120,120,0.20)", "#000000"};
  // Grid: major dashed, minor dotted. Envelope (s4) thicker, individual
  // solutions (s8) thinner.
  st.cssSuffix =
      ".svg-plot-major{stroke:#00000066;stroke-width:0.7px;"
      "stroke-dasharray:2 2}"
      ".svg-plot-minor{stroke:#00000040;stroke-width:1px;"
      "stroke-dasharray:0.4 2.6;stroke-linecap:round}"
      ".svg-plot-s4{stroke-width:2.6px}"
      ".svg-plot-s8{stroke-width:0.9px}";
  const double fs = po.fontSize > 0 ? po.fontSize : 12.0;
  st.labelSize = fs;
  st.valueSize = std::max(6.0, fs - 1.0);
  st.titleSize = fs + 1.0;
  st.lineWidth = 1.6;
  st.markerSize = 3.0;
  st.padding = 12.0;
  // Negative tick lengths draw the tick marks into the plot area.
  st.tickV = -5.0;
  st.tickH = -5.0;
  return st;
}

// Accumulates the finite (optionally positive) range of a data series.
struct Range {
  bool any = false;
  double lo = 0.0;
  double hi = 0.0;
  void add(double v, bool positiveOnly = false) {
    if (!std::isfinite(v)) return;
    if (positiveOnly && !(v > 0.0)) return;
    if (!any) {
      lo = hi = v;
      any = true;
    } else {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
  }
};

std::vector<double> niceTicks(double lo, double hi, int target) {
  std::vector<double> out;
  if (!std::isfinite(lo) || !std::isfinite(hi) || !(hi > lo)) return out;
  const double span = hi - lo;
  const double raw = span / static_cast<double>(std::max(1, target));
  const double mag = std::pow(10.0, std::floor(std::log10(raw)));
  const double norm = raw / mag;
  double step = mag;
  if (norm >= 7.0)
    step = 10.0 * mag;
  else if (norm >= 3.0)
    step = 5.0 * mag;
  else if (norm >= 1.5)
    step = 2.0 * mag;
  if (!(step > 0.0)) return out;
  const double first = std::ceil(lo / step - 1e-9) * step;
  for (double v = first; v <= hi + step * 1e-9 && out.size() < 64; v += step)
    out.push_back(v);
  return out;
}

std::string superscriptInt(int e) {
  static const char *sup[] = {"⁰", "¹", "²", "³", "⁴",
                              "⁵", "⁶", "⁷", "⁸", "⁹"};
  std::string out;
  if (e < 0) {
    out += "⁻";
    e = -e;
  }
  for (char ch : std::to_string(e)) out += sup[ch - '0'];
  return out;
}

std::string channelLabelInternal(const Channel &c) {
  const std::string sym = (c.kind == ChKind::Beta) ? "β" : "α";
  return sym + "_{" + formatG6(c.wlUm * 1e3) + "}";
}

bool isAsciiLetter(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool isAsciiAlnum(char c) {
  return isAsciiLetter(c) || (c >= '0' && c <= '9');
}

void replaceAll(std::string &s, const std::string &from, const std::string &to) {
  if (from.empty()) return;
  std::size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
}

// Convert the ASCII unit token "um" (micrometre) to "µm" without touching
// words such as "column" or "number".
std::string replaceMicrons(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size();) {
    if (s[i] == 'u' && i + 1 < s.size() && s[i + 1] == 'm') {
      const bool prevOk = (i == 0) || !isAsciiAlnum(s[i - 1]);
      const char next = (i + 2 < s.size()) ? s[i + 2] : '\0';
      const bool nextOk = !(next && isAsciiLetter(next));
      if (prevOk && nextOk) {
        out += "µm";
        i += 2;
        continue;
      }
    }
    out += s[i++];
  }
  return out;
}

// Plot-only typography: δ_l -> δ_a, sigma -> σ, um -> µm. Subscript/superscript
// braces are expanded later, on the generated SVG.
std::string sanitizeLabel(std::string s) {
  replaceAll(s, "δ_{l,", "δ_{a,");
  replaceAll(s, "δ_{l}", "δ_{a}");
  replaceAll(s, "δ_l", "δ_a");
  replaceAll(s, "sigma", "σ");
  return replaceMicrons(s);
}

std::string escapeXmlText(const std::string &s) {
  std::string out;
  for (char c : s) {
    if (c == '&')
      out += "&amp;";
    else if (c == '<')
      out += "&lt;";
    else if (c == '>')
      out += "&gt;";
    else
      out += c;
  }
  return out;
}

// Replace `<marker>{...}` with a tspan, e.g. `_{mf}` -> subscript "mf".
std::string expandMarkup(const std::string &s, char marker, const char *shift) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size();) {
    if (s[i] == marker && i + 1 < s.size() && s[i + 1] == '{') {
      const std::size_t end = s.find('}', i + 2);
      if (end != std::string::npos) {
        out += "<tspan baseline-shift=\"";
        out += shift;
        out += "\" font-size=\"72%\">";
        out += escapeXmlText(s.substr(i + 2, end - (i + 2)));
        out += "</tspan>";
        i = end + 1;
        continue;
      }
    }
    out += s[i++];
  }
  return out;
}

// Apply the brace markup to text content only (never to CSS/attributes).
std::string expandTextMarkup(const std::string &svg) {
  std::string out;
  out.reserve(svg.size());
  std::size_t pos = 0;
  for (;;) {
    const std::size_t a = svg.find("<text", pos);
    if (a == std::string::npos) {
      out.append(svg, pos, std::string::npos);
      break;
    }
    const std::size_t gt = svg.find('>', a);
    if (gt == std::string::npos) {
      out.append(svg, pos, std::string::npos);
      break;
    }
    const std::size_t close = svg.find("</text>", gt + 1);
    if (close == std::string::npos) {
      out.append(svg, pos, std::string::npos);
      break;
    }
    out.append(svg, pos, gt + 1 - pos);
    std::string inner = svg.substr(gt + 1, close - (gt + 1));
    inner = expandMarkup(inner, '_', "sub");
    inner = expandMarkup(inner, '^', "super");
    out += inner;
    out += "</text>";
    pos = close + 7;  // strlen("</text>")
  }
  return out;
}

std::pair<double, double> setLinear(Axis &ax, double lo, double hi,
                                    int target = 5) {
  if (!std::isfinite(lo) || !std::isfinite(hi)) {
    lo = 0.0;
    hi = 1.0;
  }
  if (hi < lo) std::swap(lo, hi);
  if (!(hi > lo)) {
    const double c = 0.5 * (lo + hi);
    const double d = std::abs(c) > 0.0 ? std::abs(c) * 0.1 : 1.0;
    lo = c - d;
    hi = c + d;
  }
  ax.linear(lo, hi);
  for (double t : niceTicks(lo, hi, target)) {
    const double tv = (t == 0.0) ? 0.0 : t;  // avoid "-0" labels
    ax.major(tv, formatG6(tv));
  }
  return {lo, hi};
}

// Vertical profiles: denser labeled ticks plus labeled half-step divisions.
std::pair<double, double> setLinearProfile(Axis &ax, double lo, double hi) {
  const auto b = setLinear(ax, lo, hi, 5);
  const auto majors = niceTicks(b.first, b.second, 5);
  for (std::size_t i = 0; i + 1 < majors.size(); ++i) {
    const double mid = 0.5 * (majors[i] + majors[i + 1]);
    if (mid > b.first && mid < b.second) ax.minor(mid, formatG6(mid));
  }
  return b;
}

std::pair<double, double> setLog(Axis &ax, double lo, double hi,
                                 bool profile = false) {
  if (!(lo > 0.0) || !std::isfinite(lo)) lo = 1e-6;
  if (!(hi > lo) || !std::isfinite(hi)) hi = lo * 10.0;
  ax.range(log10d, lo, hi);

  const int e0 = static_cast<int>(std::floor(std::log10(lo))) - 1;
  const int e1 = static_cast<int>(std::ceil(std::log10(hi))) + 1;
  auto inRange = [&](double v) { return v >= lo * 0.999 && v <= hi * 1.001; };
  const int span = static_cast<int>(std::floor(std::log10(hi))) -
                   static_cast<int>(std::floor(std::log10(lo)));
  const bool smallSpan = profile && span <= 1;

  int decades = 0;
  for (int e = e0; e <= e1; ++e) {
    const double v = std::pow(10.0, e);
    if (inRange(v)) {
      ax.major(v, smallSpan ? formatG6(v) : "10" + superscriptInt(e));
      ++decades;
    }
  }

  bool any = (decades > 0);
  if (profile) {
    // Dense intermediate divisions; label them only for narrow ranges.
    for (int e = e0; e <= e1; ++e)
      for (int m = 2; m <= 9; ++m) {
        const double v = m * std::pow(10.0, e);
        if (inRange(v)) {
          ax.minor(v, smallSpan ? formatG6(v) : " ");
          any = true;
        }
      }
  } else if (decades > 0) {
    for (int e = e0; e <= e1; ++e)
      for (int m : {2, 5}) {
        const double v = m * std::pow(10.0, e);
        if (inRange(v)) {
          ax.minor(v, formatG6(v));
          any = true;
        }
      }
  } else {
    // Less than a decade: decades alone would leave the axis nearly blank.
    for (int e = e0; e <= e1; ++e)
      for (int m = 2; m <= 9; ++m) {
        const double v = m * std::pow(10.0, e);
        if (inRange(v)) {
          ax.minor(v, formatG6(v));
          any = true;
        }
      }
  }

  if (!any) {
    ax.major(lo, formatG6(lo));
    ax.major(hi, formatG6(hi));
  }
  return {lo, hi};
}

// Draw explicit OX/OY axis lines along the bottom and left edges.
void addAxisFrame(Plot2D &plot, double x0, double x1, double y0, double y1) {
  auto &axis = plot.line(PlotStyle::Counter(kIdxAxis, 0, 0, 0));
  axis.add(x0, y0).add(x1, y0);  // OX
  axis.cut();
  axis.add(x0, y0).add(x0, y1);  // OY
}

void addSeriesMarked(Line2D &ln, const std::vector<double> &xs,
                     const std::vector<double> &ys, Range &xr, Range &yr,
                     bool positiveX, bool positiveY) {
  const std::size_t n = std::min(xs.size(), ys.size());
  for (std::size_t i = 0; i < n; ++i) {
    const double x = xs[i];
    const double y = ys[i];
    if (!std::isfinite(x) || !std::isfinite(y)) continue;
    if (positiveX && !(x > 0.0)) continue;
    if (positiveY && !(y > 0.0)) continue;
    ln.add(x, y);
    ln.marker(x, y);  // shape comes from the series style index
    xr.add(x, positiveX);
    yr.add(y, positiveY);
  }
}

bool writeFigure(Figure &fig, const std::string &path,
                 const PlotOptions &po) {
  std::error_code ec;
  fig.write(path);
  if (!ec) {
    // Expand `_{...}`/`^{...}` labels into SVG sub/superscript tspans.
    std::ifstream in(path, std::ios::binary);
    if (in) {
      std::ostringstream ss;
      ss << in.rdbuf();
      const std::string svg = ss.str();
      const std::string expanded = expandTextMarkup(svg);
      in.close();
      if (expanded != svg) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << expanded;
      }
    }
  }
  if (ec || !fs::exists(path, ec) || fs::file_size(path, ec) == 0) {
    if (po.con)
      po.con->warnf("[warning] internal plot not written: %s\n", path.c_str());
    return false;
  }
  if (po.con) po.con->printf("plot saved: %s\n", path.c_str());
  return true;
}

// Draws one spectrum panel. Earlier children are drawn on top, so markers
// come first, then the mean/envelope, then the individual solution curves.
void drawSpectrumPanel(Plot2D &plot, const std::vector<double> &wlNm,
                       const SpectrumSet &set, bool logY,
                       const std::string &ylabel, double h,
                       const std::string &title, bool withLegend) {
  Range xr, yr;

  auto &meas = plot.line(PlotStyle::Counter(kIdxMeas, 0, 0, 0)).drawLine(false);
  auto &comp = plot.line(PlotStyle::Counter(kIdxComp, 0, 0, 2)).drawLine(false);
  for (const auto &q : set.meas) {
    if (!std::isfinite(q.wlNm) || !std::isfinite(q.value)) continue;
    if (logY && !(q.value > 0.0)) continue;
    meas.marker(q.wlNm, q.value, 0);
    xr.add(q.wlNm);
    yr.add(q.value, logY);
  }
  for (const auto &q : set.computed) {
    if (!std::isfinite(q.wlNm) || !std::isfinite(q.value)) continue;
    if (logY && !(q.value > 0.0)) continue;
    comp.marker(q.wlNm, q.value, 2);
    xr.add(q.wlNm);
    yr.add(q.value, logY);
  }

  auto &mean = plot.line(PlotStyle::Counter(kIdxData, 0, 0, 0));
  auto &low = plot.line(PlotStyle::Counter(kIdxBand, 1, 0, 0));
  auto &high = plot.line(PlotStyle::Counter(kIdxBand, 1, 0, 0));
  for (std::size_t i = 0; i < wlNm.size(); ++i) {
    const double x = wlNm[i];
    if (!std::isfinite(x)) continue;
    const double m = at(set.mean, i);
    if (std::isfinite(m) && (!logY || m > 0.0)) {
      mean.add(x, m);
      xr.add(x);
      yr.add(m, logY);
    }
    const double lo = at(set.low, i);
    if (std::isfinite(lo) && (!logY || lo > 0.0)) {
      low.add(x, lo);
      yr.add(lo, logY);
    }
    const double hi = at(set.high, i);
    if (std::isfinite(hi) && (!logY || hi > 0.0)) {
      high.add(x, hi);
      yr.add(hi, logY);
    }
  }

  const int nc = static_cast<int>(set.curves.size());
  for (int t = 0; t < nc; ++t) {
    auto &ln = plot.line(PlotStyle::Counter(kIdxBest, 0, 0, 0));
    const auto &curve = set.curves[static_cast<std::size_t>(t)];
    const std::size_t n = std::min(wlNm.size(), curve.size());
    for (std::size_t i = 0; i < n; ++i) {
      const double x = wlNm[i];
      const double y = curve[i];
      if (!std::isfinite(x) || !std::isfinite(y)) continue;
      if (logY && !(y > 0.0)) continue;
      ln.add(x, y);
      xr.add(x);
      yr.add(y, logY);
    }
  }

  const auto xb = xr.any ? setLinear(plot.x, xr.lo, xr.hi)
                         : setLinear(plot.x, 0.0, 1.0);
  const auto yb =
      logY ? setLog(plot.y, yr.any ? yr.lo : 1e-4, yr.any ? yr.hi : 1e-3)
           : setLinear(plot.y, yr.any ? yr.lo : 0.0, yr.any ? yr.hi : 1.0);

  plot.x.label("λ, nm");
  plot.y.label(sanitizeLabel(ylabel));
  std::string t = sanitizeLabel(title);
  if (isFinite(h)) t += ", H = " + formatG6(h) + " m";
  plot.title(t);

  if (withLegend) {
    auto &lg = plot.legend(1.0, 1.0);
    lg.line(mean, "mean");
    lg.line(low, "low");
    lg.line(high, "high");
    if (!set.meas.empty()) lg.marker(meas, "measured");
    if (!set.computed.empty()) lg.marker(comp, "computed");
  }

  addAxisFrame(plot, xb.first, xb.second, yb.first, yb.second);
}

}  // namespace

bool plotResultsInternal(const PlotOptions &po, const std::string &outPath,
                         const std::vector<double> &rGrid,
                         const std::vector<double> &nTrue,
                         const std::vector<double> &nAvg,
                         const std::vector<double> &nAvgRaw,
                         const std::vector<double> &nLow,
                         const std::vector<double> &nHigh,
                         const std::vector<double> &vCum,
                         const std::vector<std::vector<double>> &nBest,
                         int nBestCount, const std::vector<Channel> &ch,
                         const std::vector<double> &g1,
                         const std::vector<double> &gFit, double mRe,
                         double mIm) {
  (void)nTrue;
  (void)nAvgRaw;

  Figure fig;
  fig.style = makeStyle(po);

  auto &p1 = fig(0, 0).plot(kPanelW, kPanelH);
  auto &p2 = fig(1, 0).plot(kPanelW, kPanelH);
  auto &p3 = fig(2, 0).plot(kPanelW, kPanelH);

  int nbest = 0;
  for (const auto &s : nBest) {
    (void)s;
    if (nBestCount > 0 && nbest >= nBestCount) break;
    ++nbest;
  }
  if (po.bestLimit > 0 && nbest > po.bestLimit) nbest = po.bestLimit;
  if (nbest > static_cast<int>(nBest.size()))
    nbest = static_cast<int>(nBest.size());

  // Panel 1: size distribution. Mean and envelope are added first so they are
  // drawn on top of the individual solutions.
  Range xr1, yr1;
  auto &mean = p1.line(PlotStyle::Counter(kIdxData, 0, 0, 0));
  auto &lower = p1.line(PlotStyle::Counter(kIdxBand, 1, 0, 0));
  auto &upper = p1.line(PlotStyle::Counter(kIdxBand, 1, 0, 0));
  for (std::size_t i = 0; i < rGrid.size(); ++i) {
    const double r = rGrid[i];
    if (!(r > 0.0)) continue;
    const double m = at(nAvg, i) / kCm3PerM3;
    if (std::isfinite(m)) {
      mean.add(r, m);
      xr1.add(r, true);
      yr1.add(m);
    }
    const double lo = at(nLow, i) / kCm3PerM3;
    if (std::isfinite(lo)) {
      lower.add(r, lo);
      yr1.add(lo);
    }
    const double hi = at(nHigh, i) / kCm3PerM3;
    if (std::isfinite(hi)) {
      upper.add(r, hi);
      yr1.add(hi);
    }
  }
  for (int t = 0; t < nbest; ++t) {
    auto &ln = p1.line(PlotStyle::Counter(kIdxBest, 0, 0, 0));
    const auto &s = nBest[static_cast<std::size_t>(t)];
    const std::size_t n = std::min(rGrid.size(), s.size());
    for (std::size_t i = 0; i < n; ++i) {
      const double r = rGrid[i];
      const double y = s[i] / kCm3PerM3;
      if (!(r > 0.0) || !std::isfinite(y)) continue;
      ln.add(r, y);
      xr1.add(r, true);
      yr1.add(y);
    }
  }
  const auto xb1 = setLog(p1.x, xr1.any ? xr1.lo : 0.1,
                          xr1.any ? xr1.hi : 1.0);
  const auto yb1 =
      setLinear(p1.y, yr1.any ? yr1.lo : 0.0, yr1.any ? yr1.hi : 1.0);
  p1.x.label(sanitizeLabel("r, um"));
  p1.y.label(sanitizeLabel("dV/dln r, um³/cm³"));
  p1.title((isFinite(mRe) || isFinite(mIm))
               ? "m = " + formatG6(mRe) + (mIm >= 0 ? "+" : "") +
                     formatG6(mIm) + "j"
               : "size distribution");
  {
    auto &lg = p1.legend(1.0, 1.0);
    lg.line(mean, "mean");
    lg.line(lower, "lower");
    lg.line(upper, "upper");
  }
  addAxisFrame(p1, xb1.first, xb1.second, yb1.first, yb1.second);

  // Panel 2: cumulative volume.
  Range xr2, yr2;
  auto &vol = p2.line(PlotStyle::Counter(kIdxData, 0, 0, 0));
  for (std::size_t i = 0; i < rGrid.size(); ++i) {
    const double r = rGrid[i];
    if (!(r > 0.0)) continue;
    const double v = at(vCum, i) / kCm3PerM3;
    if (!std::isfinite(v)) continue;
    vol.add(r, v);
    xr2.add(r);
    yr2.add(v);
  }
  const auto xb2 =
      setLinear(p2.x, xr2.any ? xr2.lo : 0.0, xr2.any ? xr2.hi : 1.0);
  const auto yb2 =
      setLinear(p2.y, yr2.any ? yr2.lo : 0.0, yr2.any ? yr2.hi : 1.0);
  p2.x.label(sanitizeLabel("r, um"));
  p2.y.label(sanitizeLabel("V(r), um³/cm³"));
  addAxisFrame(p2, xb2.first, xb2.second, yb2.first, yb2.second);

  // Panel 3: per-channel coefficients with categorical tick labels.
  auto &gMeas = p3.line(PlotStyle::Counter(kIdxMeas, 0, 0, 0)).drawLine(false);
  auto &gFitL = p3.line(PlotStyle::Counter(kIdxData, 0, 0, 4)).drawLine(false);
  Range yr3;
  const std::size_t nch = ch.size();
  double xlo3 = 0.5;
  double xhi3 = static_cast<double>(nch) + 0.5;
  if (nch == 0) {
    xlo3 = 0.0;
    xhi3 = 1.0;
  }
  p3.x.linear(xlo3, xhi3);
  for (std::size_t j = 0; j < nch; ++j) {
    const double x = static_cast<double>(j) + 1.0;
    const double a = at(g1, j);
    const double b = at(gFit, j);
    if (std::isfinite(a)) {
      gMeas.marker(x, a, 0);
      yr3.add(a);
    }
    if (std::isfinite(b)) {
      gFitL.marker(x, b, 4);
      yr3.add(b);
    }
    p3.x.tick(x, sanitizeLabel(channelLabelInternal(ch[j])));
  }
  const auto yb3 =
      setLinear(p3.y, yr3.any ? yr3.lo : 0.0, yr3.any ? yr3.hi : 1.0);
  p3.x.label(sanitizeLabel("channel"));
  p3.y.label(sanitizeLabel("coefficient"));
  {
    auto &lg = p3.legend(1.0, 1.0);
    lg.marker(gMeas, "g1");
    lg.marker(gFitL, "g fit");
  }
  addAxisFrame(p3, xlo3, xhi3, yb3.first, yb3.second);

  return writeFigure(fig, outPath, po);
}

bool plotSpectraPanelsInternal(const PlotOptions &po,
                               const std::string &outPath, const Spectra &sp,
                               double h) {
  const auto panels = spectrumPanels(sp);
  if (panels.empty()) return false;

  Figure fig;
  fig.style = makeStyle(po);

  int idx = 0;
  bool legendDone = false;
  for (const auto &p : panels) {
    const int col = idx % 2;
    const int row = idx / 2;
    ++idx;
    if (p.set == nullptr) continue;
    auto &plot = fig(col, row).plot(kPanelW, kPanelH);
    drawSpectrumPanel(plot, sp.wlNm, *p.set, p.sciY, p.ylabel, h, p.title,
                      !legendDone);
    legendDone = true;
  }
  if (idx == 0) return false;
  return writeFigure(fig, outPath, po);
}

bool plotSpectrumPanelInternal(const PlotOptions &po,
                               const std::string &outPath,
                               const std::vector<double> &wlNm,
                               const SpectrumPanelRef &panel, double h) {
  if (panel.set == nullptr) return false;

  Figure fig;
  fig.style = makeStyle(po);
  auto &plot = fig(0, 0).plot(kSingleW, kSingleH);
  drawSpectrumPanel(plot, wlNm, *panel.set, panel.sciY, panel.ylabel, h,
                    panel.title, true);
  return writeFigure(fig, outPath, po);
}

bool plotRefractiveProfileInternal(const PlotOptions &po,
                                   const std::string &outPath,
                                   const std::vector<double> &alt,
                                   const std::vector<double> &mRe,
                                   const std::vector<double> &mIm) {
  Figure fig;
  fig.style = makeStyle(po);
  auto &p1 = fig(0, 0).plot(kPanelW, kPanelH);
  auto &p2 = fig(1, 0).plot(kPanelW, kPanelH);

  Range xr1, yr1, xr2, yr2;
  auto &l1 = p1.line(PlotStyle::Counter(kIdxData, 0, 0, 0));
  auto &l2 = p2.line(PlotStyle::Counter(kIdxAux, 0, 0, 4));
  for (std::size_t i = 0; i < alt.size(); ++i) {
    const double height = alt[i];
    if (!std::isfinite(height)) continue;
    const double re = at(mRe, i);
    if (std::isfinite(re)) {
      l1.add(re, height);
      l1.marker(re, height);
      xr1.add(re);
      yr1.add(height);
    }
    const double im = at(mIm, i);
    if (std::isfinite(im)) {
      l2.add(im, height);
      l2.marker(im, height);
      xr2.add(im);
      yr2.add(height);
    }
  }

  const auto xb1 =
      setLinear(p1.x, xr1.any ? xr1.lo : 0.0, xr1.any ? xr1.hi : 1.0);
  const auto yb1 =
      setLinear(p1.y, yr1.any ? yr1.lo : 0.0, yr1.any ? yr1.hi : 1.0);
  p1.x.label(sanitizeLabel("Re(m)"));
  p1.y.label(sanitizeLabel("H, m"));
  p1.title(sanitizeLabel("Re(m)"));
  addAxisFrame(p1, xb1.first, xb1.second, yb1.first, yb1.second);

  const auto xb2 =
      setLinear(p2.x, xr2.any ? xr2.lo : 0.0, xr2.any ? xr2.hi : 1.0);
  const auto yb2 =
      setLinear(p2.y, yr2.any ? yr2.lo : 0.0, yr2.any ? yr2.hi : 1.0);
  p2.x.label(sanitizeLabel("Im(m)"));
  p2.y.label(sanitizeLabel("H, m"));
  p2.title(sanitizeLabel("Im(m)"));
  addAxisFrame(p2, xb2.first, xb2.second, yb2.first, yb2.second);

  return writeFigure(fig, outPath, po);
}

bool plotProfilesStyledInternal(
    const PlotOptions &po, const std::string &outPath,
    const std::string &title, const std::string &xlabel, int nSeries,
    const std::vector<double> &alt,
    const std::vector<std::vector<double>> &vals,
    const std::vector<std::string> &names, const std::vector<bool> &dashed,
    bool logAuto) {
  if (nSeries <= 0) return false;

  Figure fig;
  fig.style = makeStyle(po);
  auto &plot = fig(0, 0).plot(kSingleW, kSingleH);

  Range rawX, xr, yr;
  for (int s = 0; s < nSeries; ++s)
    for (double x : vals[static_cast<std::size_t>(s)]) rawX.add(x);
  // A narrow log range reads better on a linear axis (and gives denser ticks).
  const bool logX = logAuto && rawX.any && rawX.lo > 0.0 &&
                    rawX.hi / rawX.lo >= 10.0;

  std::vector<Line2D *> lines(static_cast<std::size_t>(nSeries), nullptr);
  std::vector<std::string> labels(static_cast<std::size_t>(nSeries));
  for (int s = 0; s < nSeries; ++s) {
    const auto &v = vals[static_cast<std::size_t>(s)];
    const bool isDashed =
        s < static_cast<int>(dashed.size()) && dashed[static_cast<std::size_t>(s)];
    const int colour = kSeriesIdx[s % kNumSeriesIdx];
    const int marker = s % 5;
    auto &ln =
        plot.line(PlotStyle::Counter(colour, isDashed ? 1 : 0, 0, marker));
    addSeriesMarked(ln, v, alt, xr, yr, logX, false);
    lines[static_cast<std::size_t>(s)] = &ln;
    labels[static_cast<std::size_t>(s)] =
        sanitizeLabel(s < static_cast<int>(names.size())
                          ? names[static_cast<std::size_t>(s)]
                          : "s" + std::to_string(s));
  }

  const auto xb =
      logX ? setLog(plot.x, xr.any ? xr.lo : 1e-2, xr.any ? xr.hi : 1.0, true)
           : setLinearProfile(plot.x, xr.any ? xr.lo : 0.0,
                              xr.any ? xr.hi : 1.0);
  const auto yb =
      setLinear(plot.y, yr.any ? yr.lo : 0.0, yr.any ? yr.hi : 1.0);
  plot.x.label(sanitizeLabel(xlabel));
  plot.y.label(sanitizeLabel("H, m"));
  plot.title(sanitizeLabel(title));

  auto &lg = plot.legend(1.0, 1.0);
  for (int s = 0; s < nSeries; ++s) {
    if (lines[static_cast<std::size_t>(s)] != nullptr)
      lg.add(*lines[static_cast<std::size_t>(s)],
             labels[static_cast<std::size_t>(s)], true, false, true);
  }

  addAxisFrame(plot, xb.first, xb.second, yb.first, yb.second);

  return writeFigure(fig, outPath, po);
}

}  // namespace csolve

#endif  // CSOLVE_PLOT_INTERNAL
