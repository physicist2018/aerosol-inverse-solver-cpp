// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/view_models.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <string>
#include <utility>

#include "csolve/core/common.hpp"

namespace csolve::app::view {

namespace {
constexpr double kPerM3 = 1e6;
}  // namespace

std::vector<double> toCm3(const std::vector<double>& v) {
  std::vector<double> out(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) out[i] = v[i] / kPerM3;
  return out;
}

std::vector<double> maskNonPositive(const std::vector<double>& v) {
  std::vector<double> out = v;
  for (double& x : out)
    if (!(x > 0.0) || !std::isfinite(x))
      x = std::numeric_limits<double>::quiet_NaN();
  return out;
}

bool anyFinite(const std::vector<double>& v) {
  for (double x : v)
    if (std::isfinite(x)) return true;
  return false;
}

bool anyFinite(const std::vector<std::vector<double>>& v) {
  for (const auto& s : v)
    if (anyFinite(s)) return true;
  return false;
}

std::vector<std::string> batchChannelLabels(const csolve::BatchResult& b) {
  std::vector<std::string> labels;
  labels.reserve(b.input.ch.size());
  for (const auto& ch : b.input.ch) {
    if (!ch.name.empty()) {
      labels.push_back(ch.name);
    } else {
      labels.push_back(std::string(ch.kind == csolve::ChKind::Beta ? "β " : "α ") +
                       csolve::formatG6(ch.wlUm * 1e3) + " нм");
    }
  }
  return labels;
}

DistributionView distributionOf(const csolve::Profile& p,
                                const std::vector<double>& truth, bool logY,
                                bool showBest, int maxBest) {
  DistributionView v;
  v.mRe = p.mRe;
  v.mIm = p.mIm;
  const std::size_t n =
      std::min({p.rGrid.size(), p.nAvg.size(), p.nLow.size(), p.nHigh.size()});
  if (n == 0) {
    v.empty = true;
    return v;
  }
  v.n = static_cast<int>(n);
  v.rGrid.assign(p.rGrid.begin(), p.rGrid.begin() + n);
  v.raw = toCm3(std::vector<double>(p.nAvg.begin(), p.nAvg.begin() + n));
  v.mean = logY ? maskNonPositive(v.raw) : v.raw;
  {
    std::vector<double> low =
        toCm3(std::vector<double>(p.nLow.begin(), p.nLow.begin() + n));
    std::vector<double> high =
        toCm3(std::vector<double>(p.nHigh.begin(), p.nHigh.begin() + n));
    if (logY) {
      low = maskNonPositive(low);
      high = maskNonPositive(high);
    }
    v.meanLow = std::move(low);
    v.meanHigh = std::move(high);
  }
  // Profile::vCum is in m^-3; web UI serialises it as-is for historical
  // reasons, so the shared view model keeps the same units (no /kCm3PerM3).
  if (p.vCum.size() >= n)
    v.vCum.assign(p.vCum.begin(), p.vCum.begin() + n);
  if (truth.size() >= n && anyFinite(truth)) {
    v.truth =
        toCm3(std::vector<double>(truth.begin(), truth.begin() + n));
    if (logY) v.truth = maskNonPositive(v.truth);
  }
  if (showBest) {
    int count = static_cast<int>(p.nBest.size());
    if (maxBest > 0) count = std::min(count, maxBest);
    v.bestCount = count;
    v.bestCurves.reserve(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
      const auto& curve = p.nBest[static_cast<std::size_t>(k)];
      if (curve.size() < n) {
        v.bestCurves.emplace_back();
        continue;
      }
      std::vector<double> yy =
          toCm3(std::vector<double>(curve.begin(), curve.begin() + n));
      if (logY) yy = maskNonPositive(yy);
      v.bestCurves.push_back(std::move(yy));
    }
  } else {
    v.bestCount = -1;
  }
  return v;
}

CoefficientsView coefficientsOf(const csolve::Profile& p,
                                const std::vector<double>& g1,
                                const std::vector<std::string>& labels,
                                bool logY) {
  CoefficientsView v;
  const std::size_t n = std::min(g1.size(), p.gFit.size());
  v.labels.reserve(n);
  v.measured.assign(g1.begin(), g1.begin() + n);
  v.fitted.assign(p.gFit.begin(), p.gFit.begin() + n);
  v.residuals.assign(n, std::numeric_limits<double>::quiet_NaN());
  for (std::size_t i = 0; i < n; ++i) {
    const double m = g1[i];
    const double f = p.gFit[i];
    v.residuals[i] = (m != 0.0) ? 100.0 * std::abs(f - m) / std::abs(m)
                                 : std::numeric_limits<double>::quiet_NaN();
    v.labels.push_back(i < labels.size() ? labels[i] : std::to_string(i + 1));
  }
  if (logY) {
    v.measured = maskNonPositive(v.measured);
    v.fitted = maskNonPositive(v.fitted);
  }
  return v;
}

DiagnosticsView diagnosticsOf(const csolve::Design& d, int m, bool showCond) {
  DiagnosticsView v;
  for (int i = 0; i < d.nM; ++i) v.mList.push_back(i);
  if (d.nM == 0 || d.nW == 0) return v;
  if (m < 0) m = 0;
  if (m >= d.nM) m = d.nM - 1;

  const std::set<double> r0set(d.r0.begin(), d.r0.end());
  const std::set<double> r1set(d.r1.begin(), d.r1.end());
  v.r0.assign(r0set.begin(), r0set.end());
  v.r1.assign(r1set.begin(), r1set.end());
  const int n0 = static_cast<int>(v.r0.size());
  const int n1 = static_cast<int>(v.r1.size());
  if (n0 == 0 || n1 == 0) return v;

  std::vector<std::vector<double>> cond(n1, std::vector<double>(n0, 0.0));
  std::vector<std::vector<double>> norm(n1, std::vector<double>(n0, 0.0));
  for (int w = 0; w < d.nW; ++w) {
    const double r0 = d.r0[static_cast<std::size_t>(w)];
    const double r1 = d.r1[static_cast<std::size_t>(w)];
    auto i0 = std::find(v.r0.begin(), v.r0.end(), r0);
    auto i1 = std::find(v.r1.begin(), v.r1.end(), r1);
    if (i0 == v.r0.end() || i1 == v.r1.end()) continue;
    const double c =
        d.cond[static_cast<std::size_t>(m * d.nW + w)];
    const double s =
        d.s0[static_cast<std::size_t>(m * d.nW + w)];
    norm[static_cast<std::size_t>(i1 - v.r1.begin())]
        [static_cast<std::size_t>(i0 - v.r0.begin())] = s;
    cond[static_cast<std::size_t>(i1 - v.r1.begin())]
        [static_cast<std::size_t>(i0 - v.r0.begin())] =
            (c > 0.0 && std::isfinite(c)) ? std::log10(c)
                                          : std::numeric_limits<double>::quiet_NaN();
  }
  if (showCond) {
    v.cond = std::move(cond);
  } else {
    v.norm = std::move(norm);
  }
  return v;
}

BatchSummaryView batchSummaryOf(const csolve::BatchResult& b) {
  BatchSummaryView v;
  v.alt = b.alt;
  v.errPct.reserve(static_cast<std::size_t>(std::max(b.nAlt, 0)));
  for (int i = 0; i < b.nAlt; ++i)
    v.errPct.push_back(b.err[static_cast<std::size_t>(i)] * 100.0);
  v.V = b.V;
  v.Vc = b.Vc;
  v.Vf = b.Vf;
  v.rmf = b.rmf;
  v.rmc = b.rmc;
  v.reff = b.reff;
  v.Nc = b.Nc;
  v.sgf = b.sgf;
  v.sgc = b.sgc;
  v.sgo = b.sgo;
  if (b.nl > 0 &&
      b.S.size() >= static_cast<std::size_t>(b.nl * b.nAlt)) {
    const int kmax = std::min(b.nl, 8);
    for (int k = 0; k < kmax; ++k) {
      BatchSummaryView::SColumn col;
      col.values.reserve(static_cast<std::size_t>(b.nAlt));
      for (int i = 0; i < b.nAlt; ++i)
        col.values.push_back(b.S[static_cast<std::size_t>(k * b.nAlt + i)]);
      col.name = std::string("S(") +
                 (k < static_cast<int>(b.commonWlNm.size())
                      ? csolve::formatG6(
                            b.commonWlNm[static_cast<std::size_t>(k)])
                      : std::to_string(k + 1)) +
                 " нм)";
      v.sColumns.push_back(std::move(col));
    }
  }
  for (std::size_t k = 0; k < b.dpol.size(); ++k) {
    BatchSummaryView::DpolSeries s;
    s.name = std::string("δ расч ") +
             (k < b.dpolWl.size()
                  ? csolve::formatG6(b.dpolWl[k] * 1e3)
                  : std::to_string(k + 1)) +
             " нм";
    s.values = b.dpol[k];
    v.dpolSeries.push_back(std::move(s));
  }
  for (std::size_t k = 0; k < b.dpolMeas.size(); ++k) {
    BatchSummaryView::DpolSeries s;
    s.name = std::string("δ изм ") +
             (k < b.dpolMeasWl.size()
                  ? csolve::formatG6(b.dpolMeasWl[k] * 1e3)
                  : std::to_string(k + 1)) +
             " нм";
    s.values = b.dpolMeas[k];
    v.dpolSeries.push_back(std::move(s));
  }
  if (static_cast<int>(b.sfVolMean.size()) == b.nAlt) {
    v.hasSfrac = true;
    v.sfVolMean = b.sfVolMean;
    v.sfVolLow = b.sfVolLow;
    v.sfVolHigh = b.sfVolHigh;
  }
  return v;
}

}  // namespace csolve::app::view
