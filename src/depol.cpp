// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "depol.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

#include "common.hpp"
#include "stats.hpp"

namespace csolve {

std::vector<double> depolWavelengths(const std::vector<double>& wl) {
  std::vector<double> out;
  for (double w : wl) {
    if (!(w > 0) || !isFinite(w)) continue;
    bool dup = false;
    for (double v : out)
      if (std::abs(v - w) <= 1e-6 * w) {
        dup = true;
        break;
      }
    if (!dup) out.push_back(w);
  }
  if (out.empty()) return {kDepolWl355, kDepolWl532};
  std::sort(out.begin(), out.end());
  return out;
}

bool depolSetAvailable(const DepolSet* ds) { return ds != nullptr && ds->nOK > 0; }

double tableSColumn(const Table& t, const Spline& sp, double x, double wl,
                    Console& c) {
  const double xc = std::clamp(x, t.xMin, t.xMax);
  if (xc != x && !t.sClampWarned) {
    t.sClampWarned = true;
    c.warnf(
        "[warning] {}: S11/S22 requested at x = {:g} outside [{:g}, {:g}] for "
        "lambda = {:g} nm - x is clamped; delta_l may be biased\n",
        t.path.c_str(), x, t.xMin, t.xMax, wl * 1e3);
  }
  return std::exp(sp.eval(std::log(xc)));
}

std::optional<KTable> depolKtableBuild(const Table& tab, double wl, double refWl,
                                       const std::vector<double>& r,
                                       Console& c) {
  KTable kt;
  kt.r = r;
  kt.rMin = r.front();
  kt.rMax = r.back();
  kt.nch = 2;
  kt.sp.resize(2);
  const int nr = static_cast<int>(r.size());
  std::vector<double> lr(static_cast<std::size_t>(nr));
  for (int i = 0; i < nr; ++i) lr[static_cast<std::size_t>(i)] = std::log(r[static_cast<std::size_t>(i)]);
  const double scale = kUm2ToM2 * std::pow(wl / refWl, 2.0);
  const Spline* cols[2] = {&tab.spS11, &tab.spS22};
  std::vector<double> val(static_cast<std::size_t>(nr));
  for (int j = 0; j < 2; ++j) {
    for (int i = 0; i < nr; ++i) {
      const double x = 2.0 * kPi * r[static_cast<std::size_t>(i)] / wl;
      const double K = scale * tableSColumn(tab, *cols[j], x, wl, c);
      if (!(K > 0) || !isFinite(K))
        throw std::runtime_error(
            tab.path +
            ": depolarization kernel S(r) must be positive and finite");
      val[static_cast<std::size_t>(i)] = std::log(K);
    }
    kt.sp[static_cast<std::size_t>(j)] = Spline(lr, val);
  }
  return kt;
}

DepolSet depolSetBuild(TableRepository& src, const std::vector<double>& mre,
                       const std::vector<double>& mim,
                       const std::vector<double>& wl, double refWl,
                       double rMin, double rMax, double dxMax, bool extrapolate,
                       Console& c) {
  DepolSet ds;
  ds.wl = depolWavelengths(wl);
  ds.kt.resize(mre.size());
  for (auto& v : ds.kt) v.resize(ds.wl.size());
  if (!(rMax > rMin) || mre.empty()) return ds;

  double lamMin = ds.wl[0];
  for (double w : ds.wl) lamMin = std::min(lamMin, w);
  const std::vector<double> r = rGridFor(rMin, rMax, dxMax, lamMin);

  for (std::size_t i = 0; i < mre.size(); ++i) {
    const Table& tab = src.get(mre[i], mim[i], extrapolate);
    if (!tab.hasS11 || !tab.hasS22) continue;
    for (std::size_t iw = 0; iw < ds.wl.size(); ++iw) {
      try {
        ds.kt[i][iw] = depolKtableBuild(tab, ds.wl[iw], refWl, r, c);
      } catch (const std::exception& e) {
        c.warnf(
            "[warning] {}: delta_l kernel at {:.6g} nm is not built: {}; "
            "wavelength skipped\n",
            tab.path.c_str(), ds.wl[iw] * 1e3, e.what());
      }
    }
    ++ds.nOK;
  }
  return ds;
}

DepolSet depolSetBuildSynthetic(TableRepository& src, const std::vector<double>& mre,
                                const std::vector<double>& mim,
                                const std::vector<double>& wl, double refWl,
                                double rMin, double rMax, double dxMax,
                                bool extrapolate, Console& c) {
  DepolSet ds;
  ds.wl = depolWavelengths(wl);
  ds.kt.resize(mre.size());
  for (auto& v : ds.kt) v.resize(ds.wl.size());
  if (!(rMax > rMin) || mre.empty()) return ds;

  double lamMin = ds.wl[0];
  for (double w : ds.wl) lamMin = std::min(lamMin, w);
  const std::vector<double> r = rGridFor(rMin, rMax, dxMax, lamMin);

  for (std::size_t i = 0; i < mre.size(); ++i) {
    // 1) Try the exact table node first (cheap path; preserves caching of
    //    TableRepository::cache_ for the embedded table lookup).
    // 2) Fall back to a synthetic table via bilinear interpolation over the
    //    surrounding (mRe, mIm) cell; that table is local to this scope, but
    //    `depolKtableBuild` only reads its splines and copies them into the
    //    new KTable, so we don't need to keep the synthetic Table alive.
    const Table* tabPtr = nullptr;
    std::unique_ptr<Table> synth;
    try {
      const Table& tab = src.get(mre[i], mim[i], extrapolate);
      if (tab.hasS11 && tab.hasS22) tabPtr = &tab;
    } catch (const std::exception&) {
      synth = interpolateTableM(src, mre[i], mim[i], extrapolate);
      if (synth && synth->hasS11 && synth->hasS22) tabPtr = synth.get();
    }
    if (!tabPtr) {
      c.warnf(
          "[warning] m = {:.4f}+{:.5f}j: no S11/S22 (exact or interpolated); "
          "delta_l skipped for this m\n",
          mre[i], mim[i]);
      continue;
    }
    for (std::size_t iw = 0; iw < ds.wl.size(); ++iw) {
      try {
        ds.kt[i][iw] = depolKtableBuild(*tabPtr, ds.wl[iw], refWl, r, c);
      } catch (const std::exception& e) {
        c.warnf(
            "[warning] {}: delta_l kernel at {:.6g} nm is not built: {}; "
            "wavelength skipped\n",
            tabPtr->path.c_str(), ds.wl[iw] * 1e3, e.what());
      }
    }
    ++ds.nOK;
  }
  return ds;
}

int depolWlIndex(const std::vector<double>& wl, double target) {
  for (std::size_t i = 0; i < wl.size(); ++i)
    if (wl[i] > 0 && std::abs(wl[i] - target) <= 1e-6 * target)
      return static_cast<int>(i);
  return -1;
}

void depolColumnMatch(const DepolSet& ds, const std::vector<double>& wl,
                      const std::string& label, Console& c,
                      std::vector<int>& iw, std::vector<int>& col) {
  if (ds.wl.empty()) return;
  for (std::size_t k = 0; k < wl.size(); ++k) {
    const double w = wl[k];
    int j = -1;
    for (std::size_t i = 0; i < ds.wl.size(); ++i)
      if (w > 0 && std::abs(ds.wl[i] - w) <= 1e-6 * w) {
        j = static_cast<int>(i);
        break;
      }
    if (j < 0) {
      std::string list;
      for (std::size_t i = 0; i < ds.wl.size(); ++i) {
        if (i) list += ", ";
        list += formatG6(ds.wl[i] * 1e3) + " nm";
      }
      c.warnf(
          "[warning] {}: measured depolarization at {:.6g} nm does not match "
          "S11/S22 wavelengths ({}) - ignored\n",
          label.c_str(), w * 1e3, list.c_str());
      continue;
    }
    iw.push_back(j);
    col.push_back(static_cast<int>(k));
  }
}

namespace {

void addNodeContribution(const Geom& g, std::vector<double>& row, int q,
                         double w) {
  if (g.kind == BasisKind::Bins) {
    const int b = g.nodeBin[static_cast<std::size_t>(q)];
    row[static_cast<std::size_t>(b)] += w * g.invBinW[static_cast<std::size_t>(b)];
    return;
  }
  const int nu = g.nUnknown;
  for (int i = 0; i < nu; ++i)
    row[static_cast<std::size_t>(i)] +=
        w * g.values[static_cast<std::size_t>(q * nu + i)];
}

}  // namespace

bool DepolProj::d11d22(int im, int iwGeom, int k, const std::vector<double>& c,
                       double& d11, double& d22) const {
  if (k < 0 || k >= static_cast<int>(a11.size())) return false;
  if (im < 0 || im >= nM || iwGeom < 0 || iwGeom >= nW) return false;
  const std::size_t base =
      static_cast<std::size_t>((im * nW + iwGeom) * nu);
  double s11 = 0.0, s22 = 0.0;
  for (int i = 0; i < nu && i < static_cast<int>(c.size()); ++i) {
    s11 += c[static_cast<std::size_t>(i)] *
           a11[static_cast<std::size_t>(k)][base + static_cast<std::size_t>(i)];
    s22 += c[static_cast<std::size_t>(i)] *
           a22[static_cast<std::size_t>(k)][base + static_cast<std::size_t>(i)];
  }
  if (!isFinite(s11) || !isFinite(s22)) return false;
  d11 = s11;
  d22 = s22;
  return true;
}

double DepolProj::depolModel(int im, int iwGeom, int k,
                             const std::vector<double>& c) const {
  double s11 = 0.0, s22 = 0.0;
  if (!d11d22(im, iwGeom, k, c, s11, s22)) return std::numeric_limits<double>::quiet_NaN();
  const double den = s11 + s22;
  if (!(den > 0)) return std::numeric_limits<double>::quiet_NaN();
  return (s11 - s22) / den * 100.0;
}

std::optional<DepolProj> depolProjBuild(const DepolSet& ds, const Design& d,
                                        const std::vector<int>& iwDep) {
  if (d.nW <= 0 || d.nu <= 0 || iwDep.empty()) return std::nullopt;
  DepolProj p;
  p.iw = iwDep;
  p.nM = d.nM;
  p.nW = d.nW;
  p.nu = d.nu;
  for (int iw : iwDep) p.wl.push_back(ds.wl[static_cast<std::size_t>(iw)]);
  const std::size_t sz =
      static_cast<std::size_t>(d.nM * d.nW * d.nu);
  p.a11.resize(iwDep.size());
  p.a22.resize(iwDep.size());
  for (std::size_t k = 0; k < iwDep.size(); ++k) {
    p.a11[k].assign(sz, 0.0);
    p.a22[k].assign(sz, 0.0);
  }
  for (int im = 0; im < d.nM && im < static_cast<int>(ds.kt.size()); ++im) {
    for (int w = 0; w < d.nW; ++w) {
      const Geom& g = d.geom[static_cast<std::size_t>(w)];
      const std::size_t base =
          static_cast<std::size_t>((im * d.nW + w) * d.nu);
      for (std::size_t k = 0; k < iwDep.size(); ++k) {
        const int iw = iwDep[k];
        const auto& ktOpt = ds.kt[static_cast<std::size_t>(im)][static_cast<std::size_t>(iw)];
        if (!ktOpt) continue;
        for (int q = 0; q < g.nNodes(); ++q) {
          const double r = g.nodes[static_cast<std::size_t>(q)];
          const double wgt = g.weights[static_cast<std::size_t>(q)] *
                             kernelWeight(d.kernelOrder, r);
          if (wgt == 0) continue;
          const double s11 = ktableKernel(*ktOpt, 0, r);
          const double s22 = ktableKernel(*ktOpt, 1, r);
          std::vector<double> row11(static_cast<std::size_t>(d.nu), 0.0);
          std::vector<double> row22(static_cast<std::size_t>(d.nu), 0.0);
          addNodeContribution(g, row11, q, wgt * s11);
          addNodeContribution(g, row22, q, wgt * s22);
          for (int i = 0; i < d.nu; ++i) {
            p.a11[k][base + static_cast<std::size_t>(i)] +=
                row11[static_cast<std::size_t>(i)];
            p.a22[k][base + static_cast<std::size_t>(i)] +=
                row22[static_cast<std::size_t>(i)];
          }
        }
      }
    }
  }
  return p;
}

std::vector<double> DepolCons::rows(int im, int iwGeom,
                                    const std::vector<double>& c) const {
  std::vector<double> out;
  if (proj == nullptr || !(w > 0)) return out;
  const DepolProj& p = *proj;
  const int n = std::min(static_cast<int>(targets.size()),
                         static_cast<int>(p.wl.size()));
  for (int k = 0; k < n; ++k) {
    const double t = targets[static_cast<std::size_t>(k)];
    if (!isFinite(t) || !(t > -100.0 && t < 100.0)) continue;
    const double r = t / 100.0;
    const double rho = (1.0 + r) / (1.0 - r);
    if (!isFinite(rho) || !(rho > 0)) continue;
    double d11 = 0.0, d22 = 0.0;
    if (!p.d11d22(im, iwGeom, k, c, d11, d22)) continue;
    double den = rho * d22;
    if (!isFinite(den) || !(den > 0)) den = std::abs(d11) + std::abs(d22);
    if (!isFinite(den) || !(den > 0)) continue;
    const std::size_t base =
        static_cast<std::size_t>((im * p.nW + iwGeom) * p.nu);
    for (int i = 0; i < p.nu; ++i)
      out.push_back(w *
                    (p.a11[static_cast<std::size_t>(k)][base + static_cast<std::size_t>(i)] -
                     rho * p.a22[static_cast<std::size_t>(k)][base + static_cast<std::size_t>(i)]) /
                    den);
  }
  return out;
}

double depolDeviation(const DepolProj& p, int im, int iwGeom,
                      const std::vector<double>& c,
                      const std::vector<double>& targets) {
  double sum = 0.0;
  int cnt = 0;
  const int n = std::min(static_cast<int>(targets.size()),
                         static_cast<int>(p.wl.size()));
  for (int k = 0; k < n; ++k) {
    const double t = targets[static_cast<std::size_t>(k)];
    if (!isFinite(t) || !(t > 0)) continue;
    const double v = p.depolModel(im, iwGeom, k, c);
    if (!isFinite(v)) continue;
    sum += std::abs(v - t) / t;
    ++cnt;
  }
  if (cnt == 0) return std::numeric_limits<double>::quiet_NaN();
  return sum / cnt;
}

void reorderByScore(Solutions& sols, const std::vector<double>& score) {
  const int n = sols.n;
  std::vector<int> order(static_cast<std::size_t>(n));
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    return compareFloats(score[static_cast<std::size_t>(a)],
                         score[static_cast<std::size_t>(b)]) < 0;
  });
  std::vector<Solution> buf(static_cast<std::size_t>(n));
  for (int k = 0; k < n; ++k)
    buf[static_cast<std::size_t>(k)] = sols.sol[static_cast<std::size_t>(order[static_cast<std::size_t>(k)])];
  sols.sol = std::move(buf);
}

std::vector<double> depolPenaltyVector(const Solutions& sols,
                                       const DepolProj& p,
                                       const std::vector<double>& targets,
                                       double w) {
  if (sols.n == 0 || !(w > 0)) return {};
  std::vector<double> pen(static_cast<std::size_t>(sols.n), 0.0);
  for (int t = 0; t < sols.n; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    if (s.id < 0 || s.id >= sols.n) continue;
    const double dev = depolDeviation(p, s.mIdx, s.geomIndex, s.C, targets);
    if (isFinite(dev)) pen[static_cast<std::size_t>(s.id)] = w * dev;
  }
  return pen;
}

void rankByDepol(Solutions& sols, const DepolProj& p,
                 const std::vector<double>& targets, double w) {
  const std::vector<double> pen = depolPenaltyVector(sols, p, targets, w);
  if (pen.empty()) return;
  std::vector<double> score(static_cast<std::size_t>(sols.n));
  for (int t = 0; t < sols.n; ++t)
    score[static_cast<std::size_t>(t)] =
        sols.sol[static_cast<std::size_t>(t)].err +
        pen[static_cast<std::size_t>(sols.sol[static_cast<std::size_t>(t)].id)];
  reorderByScore(sols, score);
}

void depolSetReport(const DepolSet& ds, const std::string& label, int nm,
                    Console& c) {
  if (ds.wl.empty()) return;
  if (ds.nOK == 0) {
    c.warnf(
        "[warning] tables in {} have no valid S11/S22 columns (or they "
        "contain nan) - linear depolarization is not computed\n",
        label.c_str());
    return;
  }
  std::string list;
  for (std::size_t i = 0; i < ds.wl.size(); ++i) {
    if (i) list += ", ";
    list += formatG6(ds.wl[i] * 1e3) + " nm";
  }
  c.printf("  linear depolarization delta_l at {}: from tables S11/S22 "
           "({} of {} m values)\n",
           list.c_str(), ds.nOK, nm);
  if (ds.nOK < nm)
    c.warnf(
        "[warning] tables in {}: S11/S22 available only for {} of {} m "
        "values - delta_l is averaged over the available ones\n",
        label.c_str(), ds.nOK, nm);
}

void depolFromProfile(const DepolSet* ds, const std::vector<int>& mIdx,
                      const std::vector<double>& rq,
                      const std::vector<double>& wq,
                      const std::vector<double>& nq,
                      std::vector<double>& d11, std::vector<double>& d22,
                      std::vector<double>& delta) {
  const int nw = ds ? static_cast<int>(ds->wl.size()) : 0;
  d11.assign(static_cast<std::size_t>(nw), std::numeric_limits<double>::quiet_NaN());
  d22.assign(static_cast<std::size_t>(nw), std::numeric_limits<double>::quiet_NaN());
  delta.assign(static_cast<std::size_t>(nw), std::numeric_limits<double>::quiet_NaN());
  if (nw == 0) return;

  std::vector<double> dvol(rq.size());
  for (std::size_t k = 0; k < rq.size(); ++k) dvol[k] = qDvol(rq[k]);

  for (int iw = 0; iw < nw; ++iw) {
    double s11 = 0.0, s22 = 0.0;
    int cnt = 0;
    for (int im : mIdx) {
      if (im < 0 || im >= static_cast<int>(ds->kt.size())) continue;
      const auto& ktOpt = ds->kt[static_cast<std::size_t>(im)][static_cast<std::size_t>(iw)];
      if (!ktOpt) continue;
      double a = 0.0, b = 0.0;
      for (std::size_t k = 0; k < rq.size(); ++k) {
        const double w = wq[k] * dvol[k] * nq[k];
        if (w == 0) continue;
        a += w * ktableKernel(*ktOpt, 0, rq[k]);
        b += w * ktableKernel(*ktOpt, 1, rq[k]);
      }
      s11 += a;
      s22 += b;
      ++cnt;
    }
    if (cnt == 0) continue;
    s11 /= cnt;
    s22 /= cnt;
    d11[static_cast<std::size_t>(iw)] = s11;
    d22[static_cast<std::size_t>(iw)] = s22;
    if (s11 + s22 > 0)
      delta[static_cast<std::size_t>(iw)] = (s11 - s22) / (s11 + s22) * 100.0;
  }
}

}  // namespace csolve
