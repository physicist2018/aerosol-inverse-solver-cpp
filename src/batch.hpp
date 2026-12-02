// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <vector>

#include "args.hpp"
#include "console.hpp"
#include "tables.hpp"

namespace csolve {

struct BatchChannel {
  ChKind kind = ChKind::Beta;
  double wlUm = 0.0;
  std::string name;
};

struct BatchInput {
  std::vector<BatchChannel> ch;
  int nch = 0;
  std::vector<double> alt;
  std::vector<double> data;  // nAlt x nch, row-major
  int nAlt = 0;
  std::vector<double> depWl;
  std::vector<double> dep;  // nAlt x ndep, row-major
  int ndep = 0;
  double thinWindow = 0.0;
  std::vector<int> thinCounts;
};

BatchInput parseBatchTxt(const std::string& path);
BatchInput thinBatchAltitudes(const BatchInput& b, double w, Console& c);

struct CommonWl {
  double wl = 0.0;
  int ib = -1;
  int ia = -1;
};

std::vector<CommonWl> commonWavelengths(const BatchInput& b);
double lidarRatioValue(const std::vector<double>& gFit,
                       const std::vector<CommonWl>& common, int k);

void runBatch(const Args& a, Console& c);

}  // namespace csolve
