// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <memory>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "depol.hpp"
#include "kernels.hpp"
#include "mixture.hpp"
#include "tables.hpp"

namespace csolve {

// Tables, coverage, kernels and depolarization kernels for a run (single or
// batch); built once and reused for all altitudes.
struct RunSetup {
  std::shared_ptr<TableRepository> src;
  std::vector<double> mRe, mIm;
  // Owning handles for synthetic Tables built on the refined-Im scan path
  // (one per off-grid point). `kts[i]` references the synthetic Table via
  // the KTable's spline copy (KTable::sp is self-contained), but any
  // consumer that reads `ch.tab` directly must still see the synthetic
  // Table alive -- so we hold the unique_ptrs here for the lifetime of
  // the RunSetup.
  std::vector<std::unique_ptr<Table>> synthTabOwner;
  // Non-mixture kernels; for mixtures the kernels live in `mix` and are
  // reached through kernels() - no duplicate of the na*nSf blend set.
  std::vector<KTable> kts;
  DepolSet ds;
  double r0MinEff = 0.0;
  double r1MaxEff = 0.0;
  std::shared_ptr<MixtureData> mix;
  std::vector<double> sfrac;
  double trueRe = 1.45, trueIm = -0.005;
  double trueSfrac = 0.5;

  [[nodiscard]] const std::vector<KTable>& kernels() const {
    return mix ? mix->kts : kts;
  }
};

RunSetup prepareRun(const Args& a, Console& c, const std::vector<Channel>& baseCh,
                    bool demo, double trueRe, double trueIm,
                    const std::vector<double>& depWl,
                    const TableRepositoryFactory& tables);

}  // namespace csolve
