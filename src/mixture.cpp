// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "mixture.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>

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

std::vector<double> uniqueSorted(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  v.erase(std::unique(v.begin(), v.end()), v.end());
  return v;
}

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
  int lo = 0, hi = n - 1;
  while (hi - lo > 1) {
    const int mid = (lo + hi) / 2;
    if (g[static_cast<std::size_t>(mid)] <= v)
      lo = mid;
    else
      hi = mid;
  }
  const double g0 = g[static_cast<std::size_t>(lo)];
  const double g1 = g[static_cast<std::size_t>(hi)];
  b.i0 = lo;
  b.i1 = hi;
  b.w = (g1 > g0) ? (v - g0) / (g1 - g0) : 0.0;
  return b;
}

Spline logLogSpline(const std::vector<double>& xs,
                    const std::vector<double>& ys) {
  std::vector<double> lx(xs.size()), ly(ys.size());
  for (std::size_t i = 0; i < xs.size(); ++i) {
    lx[i] = std::log(xs[i]);
    ly[i] = std::log(ys[i]);
  }
  return Spline(std::move(lx), std::move(ly));
}

// Build Channels for a (possibly interpolated) table, mirroring
// loadTableChannels() but without going through the TableSource lookup.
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

// Bilinear interpolation of the sphere cross-section tables over (mre, mim)
// at fixed x. The result is a synthetic Table on the sphere x grid, so all
// downstream consumers (kernels, S11/S22, spectra) evaluate sphere and
// nonsphere cross sections at exactly the same x.
std::unique_ptr<Table> interpolateSphereTable(
    TableSource& src, const std::vector<double>& sReList,
    const std::vector<double>& sImList,
    const std::set<std::pair<double, double>>& avail, double re, double im,
    bool extrapolate, const std::string& disp, const Table& tNear,
    bool& clamped) {
  clamped = re < sReList.front() || re > sReList.back() ||
            im < sImList.front() || im > sImList.back();
  const Bracket br = bracketOf(sReList, re);
  const Bracket bi = bracketOf(sImList, im);
  const double re0 = sReList[static_cast<std::size_t>(br.i0)];
  const double re1 = sReList[static_cast<std::size_t>(br.i1)];
  const double im0 = sImList[static_cast<std::size_t>(bi.i0)];
  const double im1 = sImList[static_cast<std::size_t>(bi.i1)];

  // Fall back to the nearest table if the m grid is not a full product.
  if (avail.count({re0, im0}) == 0 || avail.count({re1, im0}) == 0 ||
      avail.count({re0, im1}) == 0 || avail.count({re1, im1}) == 0)
    return std::make_unique<Table>(tNear);

  const Table& t00 = src.get(re0, im0, extrapolate);
  const Table& t10 = src.get(re1, im0, extrapolate);
  const Table& t01 = src.get(re0, im1, extrapolate);
  const Table& t11 = src.get(re1, im1, extrapolate);

  const std::size_t nx = t00.x.size();
  if (t10.x.size() != nx || t01.x.size() != nx || t11.x.size() != nx)
    return std::make_unique<Table>(tNear);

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
  t.path = disp;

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
  } else if (tNear.hasCext) {
    t.hasCext = true;
    t.cext = tNear.cext;
  }
  if (t00.hasCback && t10.hasCback && t01.hasCback && t11.hasCback) {
    t.hasCback = true;
    blend(t00.cback, t10.cback, t01.cback, t11.cback, t.cback);
  } else if (tNear.hasCback) {
    t.hasCback = true;
    t.cback = tNear.cback;
  }
  if (t00.hasS11 && t10.hasS11 && t01.hasS11 && t11.hasS11) {
    t.hasS11 = true;
    blend(t00.s11, t10.s11, t01.s11, t11.s11, t.s11);
  } else if (tNear.hasS11) {
    t.hasS11 = true;
    t.s11 = tNear.s11;
  }
  if (t00.hasS22 && t10.hasS22 && t01.hasS22 && t11.hasS22) {
    t.hasS22 = true;
    blend(t00.s22, t10.s22, t01.s22, t11.s22, t.s22);
  } else if (tNear.hasS22) {
    t.hasS22 = true;
    t.s22 = tNear.s22;
  }

  if (t.hasCext) t.spCext = logLogSpline(t.x, t.cext);
  if (t.hasCback) t.spCback = logLogSpline(t.x, t.cback);
  if (t.hasS11) t.spS11 = logLogSpline(t.x, t.s11);
  if (t.hasS22) t.spS22 = logLogSpline(t.x, t.s22);
  return out;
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
  std::set<std::pair<double, double>> sSet;
  for (const auto& v : sAvail) {
    sRe.push_back(v.first);
    sIm.push_back(v.second);
    sSet.insert(v);
  }
  for (const auto& v : aAvail) {
    md->aRe.push_back(v.first);
    md->aIm.push_back(v.second);
  }
  const int na = static_cast<int>(md->aRe.size());
  const std::vector<double> sReList = uniqueSorted(sRe);
  const std::vector<double> sImList = uniqueSorted(sIm);

  md->sRe.resize(static_cast<std::size_t>(na));
  md->sIm.resize(static_cast<std::size_t>(na));
  md->sphInterp.resize(static_cast<std::size_t>(na));
  md->aSphTab.resize(static_cast<std::size_t>(na));
  md->aNonTab.resize(static_cast<std::size_t>(na));
  md->ktsSph.resize(static_cast<std::size_t>(na));
  md->ktsNon.resize(static_cast<std::size_t>(na));

  std::vector<Channels> chsNonV(static_cast<std::size_t>(na));
  std::vector<Channels> chsSphV(static_cast<std::size_t>(na));
  std::vector<char> clampedV(static_cast<std::size_t>(na), 0);

  double capmin = std::numeric_limits<double>::infinity();
  double capLoMax = 0.0;
  for (int i = 0; i < na; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    const int jn = nearestSphereIdx(sRe, sIm, md->aRe[ui], md->aIm[ui]);
    md->sRe[ui] = sRe[static_cast<std::size_t>(jn)];
    md->sIm[ui] = sIm[static_cast<std::size_t>(jn)];
    const Table& tNear =
        md->sphereSrc->get(md->sRe[ui], md->sIm[ui], a.tableExtrapolate);

    bool clamped = false;
    md->sphInterp[ui] = interpolateSphereTable(
        *md->sphereSrc, sReList, sImList, sSet, md->aRe[ui], md->aIm[ui],
        a.tableExtrapolate,
        "interp:sphere(" + formatG6(md->aRe[ui]) + "," +
            formatG6(md->aIm[ui]) + ")",
        tNear, clamped);
    clampedV[ui] = clamped ? 1 : 0;
    const Table* sphTab = md->sphInterp[ui].get();
    md->aSphTab[ui] = sphTab;

    Channels chsN = loadTableChannels(
        *md->nonSrc, md->aRe[ui], md->aIm[ui], baseCh, a.tableExtrapolate,
        a.tableRefWl, md->cbackNon);
    Channels chsS =
        channelsForTable(*sphTab, baseCh, a.tableRefWl, md->cbackSph);
    md->aNonTab[ui] = chsN.ch[0].tab;
    capmin = std::min(capmin, std::min(chsN.cap, chsS.cap));
    capLoMax = std::max(capLoMax, std::max(chsN.capLo, chsS.capLo));
    chsNonV[ui] = std::move(chsN);
    chsSphV[ui] = std::move(chsS);
  }

  c.printf("mixture mode: %s (sphere + %s)\n", a.type.c_str(), nonType.c_str());
  c.printf("  Cback convention: sphere/spheroid = 4pi, agglomerate = dsigma\n");
  c.printf(
      "  m interpolation (anchor %s -> sphere grid, bilinear over mre,mim), "
      "%d points:\n",
      nonType.c_str(), na);
  int shown = 0;
  for (int i = 0; i < na && shown < 64; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    const Bracket br = bracketOf(sReList, md->aRe[ui]);
    const Bracket bi = bracketOf(sImList, md->aIm[ui]);
    c.printf("    %g%+gj -> re[%g..%g] im[%g..%g]%s\n", md->aRe[ui],
             md->aIm[ui], sReList[static_cast<std::size_t>(br.i0)],
             sReList[static_cast<std::size_t>(br.i1)],
             sImList[static_cast<std::size_t>(bi.i0)],
             sImList[static_cast<std::size_t>(bi.i1)],
             clampedV[ui] ? "  (clamped to sphere grid edge)" : "");
    ++shown;
  }
  if (na > shown) c.printf("    ... (%d more)\n", na - shown);

  md->r0MinEff = std::max(a.r0Min, capLoMax);
  md->r1MaxEff = std::min(a.r1Max, capmin);
  if (md->r0MinEff > a.r0Max)
    throw std::runtime_error(
        "mixture " + a.type + ": table coverage in x limits r0_min = " +
        formatG6(md->r0MinEff) + " um > r0_max = " + formatG6(a.r0Max));
  if (md->r1MaxEff < a.r1Min)
    throw std::runtime_error(
        "mixture " + a.type + ": table coverage in x limits r1_max = " +
        formatG6(md->r1MaxEff) + " um < r1_min = " + formatG6(a.r1Min));
  if (!(md->r0MinEff < md->r1MaxEff))
    throw std::runtime_error(
        "mixture " + a.type + ": empty x coverage [" +
        formatG6(md->r0MinEff) + ", " + formatG6(md->r1MaxEff) + "] um");
  c.printf("  effective r0_min = %g um (requested: %g)\n", md->r0MinEff,
           a.r0Min);
  c.printf("  effective r1_max = %g um (requested: %g)\n", md->r1MaxEff,
           a.r1Max);

  for (int i = 0; i < na; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    md->ktsNon[ui] =
        ktableBuild(chsNonV[ui], md->r0MinEff, md->r1MaxEff, a.dxMax);
    md->ktsSph[ui] =
        ktableBuild(chsSphV[ui], md->r0MinEff, md->r1MaxEff, a.dxMax);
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
