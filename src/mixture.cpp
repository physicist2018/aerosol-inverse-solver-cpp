// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "mixture.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "common.hpp"
#include "inverse.hpp"

namespace csolve {

namespace {

KTable mixKtable(const KTable& a, const KTable& b, double sfrac) {
  KTable kt = a;
  const int n = static_cast<int>(a.r.size());
  std::vector<double> lr(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) lr[static_cast<std::size_t>(i)] = std::log(a.r[static_cast<std::size_t>(i)]);
  std::vector<double> val(static_cast<std::size_t>(n));
  for (int j = 0; j < a.nch; ++j) {
    for (int i = 0; i < n; ++i) {
      const double k1 = std::exp(a.sp[static_cast<std::size_t>(j)].eval(lr[static_cast<std::size_t>(i)]));
      const double k2 = std::exp(b.sp[static_cast<std::size_t>(j)].eval(lr[static_cast<std::size_t>(i)]));
      double km = sfrac * k1 + (1.0 - sfrac) * k2;
      if (!(km > 0)) km = 1e-300;
      val[static_cast<std::size_t>(i)] = std::log(km);
    }
    kt.sp[static_cast<std::size_t>(j)] = Spline(lr, val);
  }
  return kt;
}

KTable blendDepolKt(const KTable& a, const KTable& b, double sfrac,
                    const std::vector<double>& r) {
  KTable kt;
  kt.r = r;
  kt.rMin = r.front();
  kt.rMax = r.back();
  kt.nch = 2;
  kt.sp.resize(2);
  const int n = static_cast<int>(r.size());
  std::vector<double> lr(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) lr[static_cast<std::size_t>(i)] = std::log(r[static_cast<std::size_t>(i)]);
  std::vector<double> val(static_cast<std::size_t>(n));
  for (int j = 0; j < 2; ++j) {
    for (int i = 0; i < n; ++i) {
      const double k1 = std::exp(a.sp[static_cast<std::size_t>(j)].eval(lr[static_cast<std::size_t>(i)]));
      const double k2 = std::exp(b.sp[static_cast<std::size_t>(j)].eval(lr[static_cast<std::size_t>(i)]));
      double km = sfrac * k1 + (1.0 - sfrac) * k2;
      if (!(km > 0)) km = 1e-300;
      val[static_cast<std::size_t>(i)] = std::log(km);
    }
    kt.sp[static_cast<std::size_t>(j)] = Spline(lr, val);
  }
  return kt;
}

int nearestSphereIdx(const std::vector<double>& sre,
                     const std::vector<double>& sim, double re, double im) {
  int best = 0;
  double bestD = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < sre.size(); ++i) {
    const double d = std::abs(sre[i] - re) + std::abs(sim[i] - im);
    if (d < bestD) {
      bestD = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

std::pair<std::vector<double>, bool> sfracGridFromArgs(const Args& a) {
  if (a.sphereFracSet) {
    double v = std::clamp(a.sphereFrac, 0.0, 1.0);
    return {{v}, true};
  }
  double lo = std::clamp(a.sfracMin, 0.0, 1.0);
  double hi = std::clamp(a.sfracMax, 0.0, 1.0);
  if (!(hi > lo)) return {{lo}, true};
  const int n = std::max(a.nSfrac, 1);
  if (n == 1) return {{lo}, true};
  return {linspace(lo, hi, n), false};
}

}  // namespace

bool splitMixType(const std::string& type, std::string& nonType) {
  const std::string p = "sphere+";
  if (type.rfind(p, 0) != 0) return false;
  nonType = type.substr(p.size());
  // agglomerate-cs is intentionally not a valid mixture component.
  return nonType == "spheroid" || nonType == "agglomerate";
}

bool isMixedType(const std::string& type) {
  std::string non;
  return splitMixType(type, non);
}

// Cback convention per table family: sphere/spheroid store 4*pi*dsigma,
// agglomerate/agglomerate-cs store dsigma/dOmega.
double nonCbackScale(const std::string& nonType) {
  return nonType == "spheroid" ? 1.0 / (4.0 * kPi) : 1.0;
}

int nearestAnchorIdx(const MixtureData& md, double re, double im) {
  int best = 0;
  double bestD = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < md.aRe.size(); ++i) {
    const double d = std::abs(md.aRe[i] - re) + std::abs(md.aIm[i] - im);
    if (d < bestD) {
      bestD = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

const KTable* MixtureData::demoKernel(double re, double im, double sf) const {
  const int ai = nearestAnchorIdx(*this, re, im);
  int si = 0;
  double bestD = std::numeric_limits<double>::infinity();
  for (std::size_t k = 0; k < sfracGrid.size(); ++k) {
    const double d = std::abs(sfracGrid[k] - sf);
    if (d < bestD) {
      bestD = d;
      si = static_cast<int>(k);
    }
  }
  const int ci = ai * nSf + si;
  if (ci < 0 || ci >= static_cast<int>(kts.size())) return nullptr;
  return &kts[static_cast<std::size_t>(ci)];
}

std::shared_ptr<MixtureData> buildMixtureKernels(
    const Args& a, Console& c, const std::vector<Channel>& baseCh) {
  std::string nonType;
  if (!splitMixType(a.type, nonType))
    throw std::runtime_error("not a mixture type " + a.type);

  auto md = std::make_shared<MixtureData>();
  md->nonType = nonType;
  md->sphereSrc = std::make_shared<TableSource>(
      TableSource::builtinType("sphere"));
  md->nonSrc = std::make_shared<TableSource>(
      TableSource::builtinType(nonType));
  md->cbackSph = 1.0 / (4.0 * kPi);
  md->cbackNon = nonCbackScale(nonType);

  const auto sAvail = md->sphereSrc->collectAvailable();
  const auto aAvail = md->nonSrc->collectAvailable();
  if (aAvail.empty() || sAvail.empty())
    throw std::runtime_error("mixture " + a.type + ": empty refractive index grid");
  std::vector<double> sRe, sIm;
  for (const auto& v : sAvail) {
    sRe.push_back(v.first);
    sIm.push_back(v.second);
  }
  for (const auto& v : aAvail) {
    md->aRe.push_back(v.first);
    md->aIm.push_back(v.second);
  }
  const int na = static_cast<int>(md->aRe.size());
  md->sRe.resize(static_cast<std::size_t>(na));
  md->sIm.resize(static_cast<std::size_t>(na));
  for (int i = 0; i < na; ++i) {
    const int j = nearestSphereIdx(sRe, sIm, md->aRe[static_cast<std::size_t>(i)],
                                   md->aIm[static_cast<std::size_t>(i)]);
    md->sRe[static_cast<std::size_t>(i)] = sRe[static_cast<std::size_t>(j)];
    md->sIm[static_cast<std::size_t>(i)] = sIm[static_cast<std::size_t>(j)];
  }

  c.printf("mixture mode: %s (sphere + %s)\n", a.type.c_str(), nonType.c_str());
  c.printf("  Cback convention: sphere/spheroid = 4pi, agglomerate = dsigma\n");
  c.printf("  m mapping (anchor %s -> nearest sphere), %d points:\n",
           nonType.c_str(), na);
  int shown = 0;
  for (int i = 0; i < na; ++i) {
    const double dRe = std::abs(md->sRe[static_cast<std::size_t>(i)] -
                                md->aRe[static_cast<std::size_t>(i)]);
    const double relIm =
        md->aIm[static_cast<std::size_t>(i)] > 0
            ? std::abs(md->sIm[static_cast<std::size_t>(i)] -
                       md->aIm[static_cast<std::size_t>(i)]) /
                  md->aIm[static_cast<std::size_t>(i)]
            : 0.0;
    const bool warn = dRe > 0.02 || relIm > 0.2;
    if (shown < 64) {
      c.printf("    %g%+gj -> %g%+gj%s\n",
               md->aRe[static_cast<std::size_t>(i)],
               md->aIm[static_cast<std::size_t>(i)],
               md->sRe[static_cast<std::size_t>(i)],
               md->sIm[static_cast<std::size_t>(i)],
               warn ? "  (large offset)" : "");
      ++shown;
    }
    if (warn && shown <= 64)
      c.printf("      [warning] m offset is large; sphere cross section is "
               "taken at a different m (approximation)\n");
  }
  if (na > 64) c.printf("    ... (%d more)\n", na - 64);

  double capmin = std::numeric_limits<double>::infinity();
  for (int i = 0; i < na; ++i) {
    const Channels chs = loadTableChannels(
        *md->nonSrc, md->aRe[static_cast<std::size_t>(i)],
        md->aIm[static_cast<std::size_t>(i)], baseCh, a.tableExtrapolate,
        a.tableRefWl, md->cbackNon);
    capmin = std::min(capmin, chs.cap);
    const Channels chsS = loadTableChannels(
        *md->sphereSrc, md->sRe[static_cast<std::size_t>(i)],
        md->sIm[static_cast<std::size_t>(i)], baseCh, a.tableExtrapolate,
        a.tableRefWl, md->cbackSph);
    capmin = std::min(capmin, chsS.cap);
  }
  md->r1MaxEff = std::min(a.r1Max, capmin);
  if (md->r1MaxEff < a.r1Min)
    throw std::runtime_error(
        "mixture " + a.type + ": table coverage in x limits r1_max = " +
        formatG6(md->r1MaxEff) + " um < r1_min = " + formatG6(a.r1Min));
  c.printf("  effective r1_max = %g um (requested: %g)\n", md->r1MaxEff,
           a.r1Max);

  md->aSphTab.resize(static_cast<std::size_t>(na));
  md->aNonTab.resize(static_cast<std::size_t>(na));
  md->ktsSph.resize(static_cast<std::size_t>(na));
  md->ktsNon.resize(static_cast<std::size_t>(na));
  for (int i = 0; i < na; ++i) {
    const Channels chsN = loadTableChannels(
        *md->nonSrc, md->aRe[static_cast<std::size_t>(i)],
        md->aIm[static_cast<std::size_t>(i)], baseCh, a.tableExtrapolate,
        a.tableRefWl, md->cbackNon);
    md->ktsNon[static_cast<std::size_t>(i)] =
        ktableBuild(chsN, a.r0Min, md->r1MaxEff, a.dxMax);
    const Channels chsS = loadTableChannels(
        *md->sphereSrc, md->sRe[static_cast<std::size_t>(i)],
        md->sIm[static_cast<std::size_t>(i)], baseCh, a.tableExtrapolate,
        a.tableRefWl, md->cbackSph);
    md->ktsSph[static_cast<std::size_t>(i)] =
        ktableBuild(chsS, a.r0Min, md->r1MaxEff, a.dxMax);
    md->aNonTab[static_cast<std::size_t>(i)] = chsN.ch[0].tab;
    md->aSphTab[static_cast<std::size_t>(i)] = chsS.ch[0].tab;
  }
  c.printf("  table: %d r points per m\n", md->ktsNon[0].size());

  const auto [grid, fixed] = sfracGridFromArgs(a);
  md->sfracGrid = grid;
  md->fixed = fixed;
  md->nSf = static_cast<int>(grid.size());
  const int total = na * md->nSf;
  md->mRe.resize(static_cast<std::size_t>(total));
  md->mIm.resize(static_cast<std::size_t>(total));
  md->sfrac.resize(static_cast<std::size_t>(total));
  md->anchor.resize(static_cast<std::size_t>(total));
  md->kts.resize(static_cast<std::size_t>(total));
  md->sphTab.resize(static_cast<std::size_t>(total));
  md->nonTab.resize(static_cast<std::size_t>(total));
  int cidx = 0;
  for (int i = 0; i < na; ++i) {
    for (int si = 0; si < md->nSf; ++si) {
      const double s = grid[static_cast<std::size_t>(si)];
      md->mRe[static_cast<std::size_t>(cidx)] = md->aRe[static_cast<std::size_t>(i)];
      md->mIm[static_cast<std::size_t>(cidx)] = md->aIm[static_cast<std::size_t>(i)];
      md->sfrac[static_cast<std::size_t>(cidx)] = s;
      md->anchor[static_cast<std::size_t>(cidx)] = i;
      md->kts[static_cast<std::size_t>(cidx)] = mixKtable(
          md->ktsSph[static_cast<std::size_t>(i)],
          md->ktsNon[static_cast<std::size_t>(i)], s);
      md->sphTab[static_cast<std::size_t>(cidx)] = md->aSphTab[static_cast<std::size_t>(i)];
      md->nonTab[static_cast<std::size_t>(cidx)] = md->aNonTab[static_cast<std::size_t>(i)];
      ++cidx;
    }
  }
  if (fixed)
    c.printf("  sphere fraction sfrac: fixed at %g\n", grid[0]);
  else
    c.printf("  sphere fraction sfrac: scanned over [%g, %g] (%d values)\n",
             grid.front(), grid.back(), md->nSf);
  return md;
}

DepolSet depolSetBuildMixed(const MixtureData& md,
                            const std::vector<double>& wl, double refWl,
                            double rMin, double rMax, double dxMax,
                            Console& c) {
  DepolSet ds;
  ds.wl = depolWavelengths(wl);
  ds.kt.resize(static_cast<std::size_t>(md.nM()));
  for (auto& v : ds.kt) v.resize(ds.wl.size());
  if (!(rMax > rMin) || md.nM() == 0) return ds;

  double lamMin = ds.wl[0];
  for (double w : ds.wl) lamMin = std::min(lamMin, w);
  const std::vector<double> r = rGridFor(rMin, rMax, dxMax, lamMin);
  const int na = static_cast<int>(md.aRe.size());

  for (int i = 0; i < na; ++i) {
    const Table* sphTab = md.aSphTab[static_cast<std::size_t>(i)];
    const Table* nonTab = md.aNonTab[static_cast<std::size_t>(i)];
    if (sphTab == nullptr || nonTab == nullptr || !sphTab->hasS11 ||
        !sphTab->hasS22 || !nonTab->hasS11 || !nonTab->hasS22)
      continue;
    std::vector<std::optional<KTable>> sphKt(ds.wl.size());
    std::vector<std::optional<KTable>> nonKt(ds.wl.size());
    bool okAny = false;
    for (std::size_t iw = 0; iw < ds.wl.size(); ++iw) {
      try {
        sphKt[iw] = depolKtableBuild(*sphTab, ds.wl[iw], refWl, r, c);
        nonKt[iw] = depolKtableBuild(*nonTab, ds.wl[iw], refWl, r, c);
        okAny = true;
      } catch (const std::exception&) {
        sphKt[iw].reset();
        nonKt[iw].reset();
      }
    }
    if (!okAny) continue;
    for (int si = 0; si < md.nSf; ++si) {
      const int cidx = i * md.nSf + si;
      const double s = md.sfracGrid[static_cast<std::size_t>(si)];
      for (std::size_t iw = 0; iw < ds.wl.size(); ++iw) {
        if (!sphKt[iw] || !nonKt[iw]) continue;
        ds.kt[static_cast<std::size_t>(cidx)][iw] =
            blendDepolKt(*sphKt[iw], *nonKt[iw], s, r);
      }
    }
    ++ds.nOK;
  }
  return ds;
}

void depolSetReportMixed(const DepolSet& ds, const MixtureData& md,
                         Console& c) {
  if (ds.wl.empty()) return;
  if (ds.nOK == 0) {
    c.warnf(
        "[warning] mixture %s: tables have no valid S11/S22 columns (or they "
        "contain nan) - linear depolarization is not computed\n",
        md.nonType.c_str());
    return;
  }
  c.printf("  linear depolarization delta_l: from mixed S11/S22 (%d of %d m "
           "values)\n",
           ds.nOK, static_cast<int>(md.aRe.size()));
}

double meanSfracOf(const Solutions& sols, int g) {
  double sum = 0.0;
  int cnt = 0;
  for (int t = 0; t < sols.n && t < g; ++t) {
    const double v = sols.sol[static_cast<std::size_t>(t)].sfrac;
    if (isFinite(v)) {
      sum += v;
      ++cnt;
    }
  }
  return cnt == 0 ? std::numeric_limits<double>::quiet_NaN() : sum / cnt;
}

double sfracRange(const Solutions& sols, int g, bool lo) {
  double best = lo ? std::numeric_limits<double>::infinity()
                   : -std::numeric_limits<double>::infinity();
  int cnt = 0;
  for (int t = 0; t < sols.n && t < g; ++t) {
    const double v = sols.sol[static_cast<std::size_t>(t)].sfrac;
    if (!isFinite(v)) continue;
    ++cnt;
    best = lo ? std::min(best, v) : std::max(best, v);
  }
  return cnt == 0 ? std::numeric_limits<double>::quiet_NaN() : best;
}

}  // namespace csolve
