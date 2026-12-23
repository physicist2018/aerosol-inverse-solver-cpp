// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Reporting hooks for computeRun(). The core computes; how intermediate
// results reach the user is injected by the caller, so the solver core never
// depends on report formatting. The fields mirror the csolve::report* free
// functions one-to-one and are invoked at exactly the points where computeRun
// called them, which keeps the console stream byte-identical.

#include <functional>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "profile.hpp"

namespace csolve {

struct RunReporter {
  std::function<void(const Design&, const Console&)> condition;
  std::function<void(const Args&, int, const Console&)> ensembleSize;
  std::function<void(const Args&, const Solutions&, const std::vector<double>&,
                     const std::vector<Channel>&, const Profile&,
                     const Console&)>
      summary;
  std::function<void(const Moments&, const Console&)> moments;
  std::function<void(const Modes&, double, ModesKind, const Console&)> modes;
  std::function<void(const Profile&, const Console&)> depolarization;
};

}  // namespace csolve
