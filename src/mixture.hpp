// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "depol.hpp"
#include "kernels.hpp"
#include "tables.hpp"

namespace csolve {

// "sphere+X" mixture: K_mix = sfrac*K_sphere + (1-sfrac)*K_nonsphere.
struct MixtureData {
  std::shared_ptr<TableRepository> sphereSrc, nonSrc;
  std::string nonType;
  double cbackSph = 1.0 / (4.0 * kPi);
  double cbackNon = 1.0;

  std::vector<double> aRe, aIm;  // anchor grid (nonsphere m)
  std::vector<double> sRe, sIm;  // nearest sphere m (for display/fallback)
  // Sphere tables interpolated in (mre, mim) at fixed x for each anchor.
  std::vector<std::unique_ptr<Table>> sphInterp;
  std::vector<const Table*> aSphTab, aNonTab;
  // Owning handles for synthetic non-phase tables (one per anchor). Non-null
  // only when the anchor (re, im) is a refined-Im point that fell through
  // the exact-node lookup to bilinear interpolation; in that case
  // `aNonTab[i]` aliases `nonSynthTab[i]->...`. Keep alive for as long as
  // any of `aNonTab`, `ktsNon`, `depNon` reference the synthetic table.
  std::vector<std::unique_ptr<Table>> nonSynthTab;
  std::vector<KTable> ktsSph, ktsNon;
  // Per-anchor depolarization kernels (S11/S22) used as the blend bases for
  // `ds.kt` views; kept here so the borrowed pointers stay valid.
  std::vector<std::vector<std::optional<KTable>>> depSph, depNon;  // [anchor][iw]

  int nSf = 1;
  std::vector<double> sfracGrid;
  bool fixed = false;
  double r0MinEff = 0.0;  // lower r bound where both tables cover x
  double r1MaxEff = 0.0;  // upper r bound where both tables cover x

  // Expanded (anchor x sfrac) arrays.
  std::vector<double> mRe, mIm, sfrac;
  std::vector<int> anchor;
  std::vector<KTable> kts;
  std::vector<const Table*> sphTab, nonTab;

  [[nodiscard]] int nM() const { return static_cast<int>(kts.size()); }
  const KTable* demoKernel(double re, double im, double sf) const;
};

bool splitMixType(const std::string& type, std::string& nonType);
bool isMixedType(const std::string& type);
double nonCbackScale(const std::string& nonType);
// Cback convention of a table family: sphere/spheroid tables store
// 4*pi*dSigma/dOmega, agglomerate families dSigma/dOmega (the same rule
// nonCbackScale encodes for the non-sphere mixture component).
bool familyCback4pi(const std::string& type);
int nearestAnchorIdx(const MixtureData& md, double re, double im);

std::shared_ptr<MixtureData> buildMixtureKernels(
    const Args& a, Console& c, const std::vector<Channel>& baseCh,
    const TableRepositoryFactory& tables);

DepolSet depolSetBuildMixed(MixtureData& md,
                            const std::vector<double>& wl, double refWl,
                            double rMin, double rMax, double dxMax,
                            Console& c);
void depolSetReportMixed(const DepolSet& ds, const MixtureData& md, Console& c);

double meanSfracOf(const Solutions& sols, int g);
double sfracRange(const Solutions& sols, int g, bool lo);

}  // namespace csolve
