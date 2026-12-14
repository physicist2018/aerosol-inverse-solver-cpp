// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
// Public plotting API: thin wrappers around the native SVG backend
// (Signalsmith plot). The gnuplot backend was removed.
#include "plot.hpp"

#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "plot_internal.hpp"

namespace csolve {

namespace fs = std::filesystem;

std::string plotFormatExt(const std::string& fmt) {
  if (fmt == "pdf") return "pdf";
  if (fmt == "svg") return "svg";
  return "png";
}

std::string spectrumPlotPath(const std::string& base,
                             const std::string& suffix,
                             const std::string& fmt) {
  fs::path p(base);
  std::string ext = p.extension().string();
  fs::path stem = p;
  if (!ext.empty()) stem.replace_extension();
  std::string out = stem.string() + "_" + suffix;
  if (ext.empty()) ext = "." + plotFormatExt(fmt);
  return out + ext;
}

bool plotResults(const PlotOptions& po, const std::string& outPath,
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
                 const std::vector<double>& gFit, double mRe, double mIm) {
  return plotResultsInternal(po, outPath, rGrid, nTrue, nAvg, nAvgRaw, nLow,
                             nHigh, vCum, nBest, nBestCount, ch, g1, gFit, mRe,
                             mIm);
}

bool plotProfile(const PlotOptions& po, const std::string& outPath,
                 const std::vector<double>& rGrid,
                 const std::vector<double>& nAvg,
                 const std::vector<double>& nLow,
                 const std::vector<double>& nHigh,
                 const std::vector<double>& vCum,
                 const std::vector<std::vector<double>>& nBest,
                 int nBestCount, const std::vector<Channel>& ch,
                 const std::vector<double>& g1,
                 const std::vector<double>& gFit, double h) {
  // Reuse plotResults with an empty "true" curve; the altitude is encoded in
  // the channel panel title via mRe/mIm (title line above).
  (void)h;
  return plotResults(po, outPath, rGrid, {}, nAvg, nAvg, nLow, nHigh, vCum,
                     nBest, nBestCount, ch, g1, gFit,
                     std::numeric_limits<double>::quiet_NaN(),
                     std::numeric_limits<double>::quiet_NaN());
}

bool plotSpectraPanels(const PlotOptions& po, const std::string& outPath,
                       const Spectra& sp, double h) {
  return plotSpectraPanelsInternal(po, outPath, sp, h);
}

bool plotSpectrumPanel(const PlotOptions& po, const std::string& outPath,
                       const std::vector<double>& wlNm,
                       const SpectrumPanelRef& panel, double h) {
  return plotSpectrumPanelInternal(po, outPath, wlNm, panel, h);
}

bool plotRefractiveProfile(const PlotOptions& po, const std::string& outPath,
                           const std::vector<double>& alt,
                           const std::vector<double>& mRe,
                           const std::vector<double>& mIm) {
  return plotRefractiveProfileInternal(po, outPath, alt, mRe, mIm);
}

bool plotProfilesStyled(const PlotOptions& po, const std::string& outPath,
                        const std::string& title, const std::string& xlabel,
                        int nSeries, const std::vector<double>& alt,
                        const std::vector<std::vector<double>>& vals,
                        const std::vector<std::string>& names,
                        const std::vector<bool>& dashed, bool logAuto) {
  return plotProfilesStyledInternal(po, outPath, title, xlabel, nSeries, alt,
                                    vals, names, dashed, logAuto);
}

}  // namespace csolve