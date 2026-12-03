// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#ifdef CSOLVE_PLOT_INTERNAL

#include <string>
#include <vector>

#include "plot.hpp"

namespace csolve {

bool plotResultsInternal(const PlotOptions& po, const std::string& outPath,
                         const std::vector<double>& rGrid,
                         const std::vector<double>& nTrue,
                         const std::vector<double>& nAvg,
                         const std::vector<double>& nAvgRaw,
                         const std::vector<double>& nLow,
                         const std::vector<double>& nHigh,
                         const std::vector<double>& vCum,
                         const std::vector<std::vector<double>>& nBest,
                         int nBestCount, const std::vector<Channel>& ch,
                         const std::vector<double>& g1,
                         const std::vector<double>& gFit, double mRe,
                         double mIm);

bool plotSpectraPanelsInternal(const PlotOptions& po,
                               const std::string& outPath, const Spectra& sp,
                               double h);

bool plotSpectrumPanelInternal(const PlotOptions& po,
                               const std::string& outPath,
                               const std::vector<double>& wlNm,
                               const SpectrumPanelRef& panel, double h);

bool plotRefractiveProfileInternal(const PlotOptions& po,
                                   const std::string& outPath,
                                   const std::vector<double>& alt,
                                   const std::vector<double>& mRe,
                                   const std::vector<double>& mIm);

bool plotProfilesStyledInternal(
    const PlotOptions& po, const std::string& outPath,
    const std::string& title, const std::string& xlabel, int nSeries,
    const std::vector<double>& alt,
    const std::vector<std::vector<double>>& vals,
    const std::vector<std::string>& names, const std::vector<bool>& dashed,
    bool logAuto);

}  // namespace csolve

#endif  // CSOLVE_PLOT_INTERNAL
