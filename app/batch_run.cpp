// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
//
// Batch processing orchestrator. The parsing/serialization, altitude thinning,
// lidar-ratio constraint and plain-text output writing live in the sibling
// batch_io.cpp / batch_thin.cpp / batch_lidar.cpp / batch_write.cpp files;
// this unit wires them together and emits the per-altitude results.
#include <algorithm>
#include <filesystem>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "csolve/render/batch_report.hpp"
#include "csolve/app/batch_run.hpp"
#include "csolve/data/batch_write.hpp"
#include "csolve/core/common.hpp"
#include "csolve/core/depol.hpp"
#include "csolve/core/design.hpp"
#include "csolve/core/inverse.hpp"
#include "csolve/core/kernels.hpp"
#include "csolve/core/linalg.hpp"
#include "csolve/core/mixture.hpp"
#include "csolve/core/parallel.hpp"
#include "csolve/render/plot.hpp"
#include "csolve/core/prepare.hpp"
#include "csolve/core/profile.hpp"
#include "csolve/render/report.hpp"
#include "csolve/render/report_doc.hpp"
#include "csolve/core/spectra.hpp"

namespace csolve::app {

namespace fs = std::filesystem;

namespace {

struct BatchDepol {
  const BatchInput* b = nullptr;
  std::optional<DepolProj> proj;
  std::vector<int> cols;
  double w = 0.0;
  DepolMode mode = DepolMode::Func;

  std::vector<double> targets(int h) const {
    std::vector<double> out(cols.size());
    for (std::size_t k = 0; k < cols.size(); ++k)
      out[k] = b->dep[static_cast<std::size_t>(h * b->ndep + cols[k])];
    return out;
  }
  std::optional<DepolCons> cons(int h) const {
    if (!proj || mode != DepolMode::Func || !(w > 0)) return std::nullopt;
    DepolCons dc;
    dc.proj = &*proj;
    dc.w = w;
    dc.targets = targets(h);
    return dc;
  }
};

void emitProfile(const Args& a, const std::string& outDir, double h,
                 const BatchInput& b, const std::vector<Channel>& solveCh,
                 const std::vector<double>& g1, const Solutions& sols,
                 const std::vector<KTable>& kts,
                 const std::vector<double>& mre,
                 const std::vector<double>& mim,
                 const std::vector<Geom>& geom, double r0Min, double r1Max,
                 const std::vector<CommonWl>& common, int nl, bool writeLidar,
                 Metrics& met, int hi, const DepolSet& ds, TableRepository& src,
                 const MixtureData* mix,
                 std::vector<ReportFigure>* reportFigures, BatchResult* out,
                 Console& c, ProfileScratch* scratch) {
  (void)mre;
  (void)mim;
  std::vector<double> measVals;
  if (b.ndep > 0)
    for (int k = 0; k < b.ndep; ++k)
      measVals.push_back(b.dep[static_cast<std::size_t>(hi * b.ndep + k)]);
  const Profile prof = profileFinalize(a, solveCh, kts, sols, geom, r0Min,
                                       r1Max, g1, &ds, &src, mix, &b.depWl,
                                       &measVals, &c, scratch);

  std::vector<double> calcWl = ds.wl;
  std::vector<double> calcVals(calcWl.size(),
                               std::numeric_limits<double>::quiet_NaN());
  for (std::size_t i = 0; i < calcWl.size(); ++i) {
    const int j = depolWlIndex(prof.deltaLwl, calcWl[i]);
    if (j >= 0 && j < static_cast<int>(prof.deltaL.size()))
      calcVals[i] = prof.deltaL[static_cast<std::size_t>(j)];
  }
  for (std::size_t i = 0; i < met.dpol.size() && i < calcVals.size(); ++i)
    if (hi >= 0 && hi < static_cast<int>(met.dpol[i].size()))
      met.dpol[i][static_cast<std::size_t>(hi)] = calcVals[i];
  const int rawCount =
      (b.thinWindow > 0 && hi < static_cast<int>(b.thinCounts.size()))
          ? b.thinCounts[static_cast<std::size_t>(hi)]
          : 0;
  const double errSum = writeProfileFile(outDir, h, b, g1, rawCount, prof,
                                         calcWl, calcVals, measVals);

  if (!ds.wl.empty()) {
    std::ostringstream fd;
    fd << formatG6(h);
    for (std::size_t i = 0; i < ds.wl.size(); ++i) {
      const double v = i < prof.deltaL.size()
                           ? prof.deltaL[i]
                           : std::numeric_limits<double>::quiet_NaN();
      fd << "  " << formatG6(v);
    }
    for (int k = 0; k < b.ndep; ++k)
      fd << "  " << formatG6(b.dep[static_cast<std::size_t>(hi * b.ndep + k)]);
    fd << '\n';
    appendText((fs::path(outDir) / "delpol.txt").string(), fd.str());
  }

  met.err[static_cast<std::size_t>(hi)] = errSum;
  met.V[static_cast<std::size_t>(hi)] = prof.moments.VolConcUm3PerCm3;
  met.Vc[static_cast<std::size_t>(hi)] = prof.modes.coarse.V / kCm3PerM3;
  met.Vf[static_cast<std::size_t>(hi)] = prof.modes.fine.V / kCm3PerM3;
  met.rmf[static_cast<std::size_t>(hi)] = prof.modes.fine.Rm;
  met.rmc[static_cast<std::size_t>(hi)] = prof.modes.coarse.Rm;
  met.rmo[static_cast<std::size_t>(hi)] = prof.modes.overall.Rm;
  met.reff[static_cast<std::size_t>(hi)] = prof.moments.REffUm;
  met.Nc[static_cast<std::size_t>(hi)] = prof.moments.NCm3;
  met.sgf[static_cast<std::size_t>(hi)] = prof.modes.fine.Sigma;
  met.sgc[static_cast<std::size_t>(hi)] = prof.modes.coarse.Sigma;
  met.sgo[static_cast<std::size_t>(hi)] = prof.modes.overall.Sigma;
  met.mRe[static_cast<std::size_t>(hi)] = prof.mRe;
  met.mIm[static_cast<std::size_t>(hi)] = prof.mIm;
  for (int k = 0; k < nl && met.nl > 0; ++k)
    met.S[static_cast<std::size_t>(k * met.nAlt + hi)] =
        lidarRatioValue(prof.gFit, common, k);
  if (mix != nullptr && met.sfVolMean.size() == static_cast<std::size_t>(b.nAlt)) {
    met.sfNumMean[static_cast<std::size_t>(hi)] = prof.sfracNum;
    met.sfNumLow[static_cast<std::size_t>(hi)] = prof.sfracNumLow;
    met.sfNumHigh[static_cast<std::size_t>(hi)] = prof.sfracNumHigh;
    met.sfVolMean[static_cast<std::size_t>(hi)] = prof.sfracVol;
    met.sfVolLow[static_cast<std::size_t>(hi)] = prof.sfracVolLow;
    met.sfVolHigh[static_cast<std::size_t>(hi)] = prof.sfracVolHigh;
  }
  if (mix != nullptr) {
    std::ostringstream fsf;
    fsf << formatG6(h) << "  " << formatG6(prof.sfracNum) << "  "
        << formatG6(prof.sfracNumLow) << "  " << formatG6(prof.sfracNumHigh)
        << "  " << formatG6(prof.sfracVol) << "  "
        << formatG6(prof.sfracVolLow) << "  " << formatG6(prof.sfracVolHigh)
        << '\n';
    appendText((fs::path(outDir) / "sphere_fraction.txt").string(), fsf.str());
  }

  const std::string ext = plotFormatExt(a.plotFormat);
  const std::string profilePath =
      (fs::path(outDir) / ("plot_" + formatG6(h) + "." + ext)).string();
  const std::string spectrumPath =
      (fs::path(outDir) / ("spectrum_" + formatG6(h) + "." + ext)).string();
  if (!a.noPlot) {
    PlotOptions po;
    po.fontSize = a.plotFontSize;
    po.bestLimit = a.plotBestLimit;
    po.con = &c;
    if (plotProfile(po, profilePath, prof.rGrid, prof.nAvg, prof.nLow,
                    prof.nHigh, prof.vCum, prof.nBest, prof.nBestCount,
                    solveCh, g1, prof.gFit, h) &&
        reportFigures != nullptr) {
      reportFigures->push_back(
          {profilePath, "H = " + formatG6(h) +
                            " м — распределение dV/dln r, V(r) и "
                            "коэффициенты"});
    }
    if (prof.spectra &&
        plotSpectraPanels(po, spectrumPath, *prof.spectra, h) &&
        reportFigures != nullptr) {
      reportFigures->push_back(
          {spectrumPath, "H = " + formatG6(h) +
                             " м — спектры α(λ), β(λ), S(λ), δ_l(λ)"});
    }
  }

  if (prof.spectra) writeSpectrumFile(outDir, h, *prof.spectra);

  std::string sStr;
  if (writeLidar) {
    std::ostringstream fl;
    fl << formatG6(h);
    for (int k = 0; k < nl; ++k) fl << "  " << formatG6(lidarRatioValue(prof.gFit, common, k));
    fl << '\n';
    appendText((fs::path(outDir) / "lidar_ratios.txt").string(), fl.str());
    std::ostringstream acc;
    acc << "  S = ";
    for (int k = 0; k < nl; ++k) {
      if (k) acc << ", ";
      const double v = lidarRatioValue(prof.gFit, common, k);
      acc << (isFinite(v) ? formatG6(v) : "nan");
    }
    sStr = acc.str();
  }
  std::string dStr;
  if (!prof.deltaL.empty()) {
    std::ostringstream acc;
    acc << "  delta_l = ";
    for (std::size_t i = 0; i < prof.deltaL.size(); ++i) {
      if (i) acc << "/";
      acc << (isFinite(prof.deltaL[i]) ? formatG6(prof.deltaL[i]) : "nan");
    }
    acc << " %";
    dStr = acc.str();
  }
  c.printf("  altitude {} m: <m> = {:.3f}{:+.3f}j, N = {:.3g} cm^-3{}{}\n",
           formatG6(h).c_str(), prof.mRe, prof.mIm, prof.moments.NCm3,
           sStr.c_str(), dStr.c_str());

  if (out != nullptr) {
    BatchProfileResult bp;
    bp.alt = h;
    bp.g1 = g1;
    bp.rawCount = rawCount;
    bp.profile = prof;
    bp.calcWl = calcWl;
    bp.calcVals = calcVals;
    bp.measVals = measVals;
    out->profiles.push_back(std::move(bp));
  }
}

}  // namespace

void runBatch(const Args& a, Console& c, BatchResult* out,
              const CancelToken* cancel, const ProgressFn& progress) {
  throwIfCancelled(cancel);
  BatchInput b = parseBatchTxt(a.batch);
  runBatchFrom(a, std::move(b), c, out, cancel, progress);
}

void runBatchFrom(const Args& a, BatchInput b, Console& c, BatchResult* out,
                  const CancelToken* cancel, const ProgressFn& progress) {
  throwIfCancelled(cancel);
  reportProgress(progress, Stage::Prepare, 0.0);
  const int jobs = resolveJobs(a.jobs);
  resetCholFallbackCount();
  c.printf("batch processing: {}\n", a.batch.c_str());
  if (a.batchThin > 0) b = thinBatchAltitudes(b, a.batchThin, c);
  if (out != nullptr) {
    out->input = b;
    out->alt = b.alt;
    out->nAlt = b.nAlt;
    out->nch = b.nch;
    out->ndep = b.ndep;
  }
  if (a.depolRatioCons && b.ndep == 0 && a.depolRatioExplicit)
    throw std::runtime_error(
        "option --depol-ratio-cons requires a dep<nm> column in the batch "
        "file");

  std::vector<Channel> solveCh;
  solveCh.reserve(static_cast<std::size_t>(b.nch));
  for (const auto& bc : b.ch) {
    Channel ch;
    ch.kind = bc.kind;
    ch.wlUm = bc.wlUm;
    ch.refWlUm = kTableRefWlUm;
    ch.cbackScale = 1.0;
    solveCh.push_back(ch);
  }
  c.printf("  altitudes: {}; channels: {}\n", b.nAlt, b.nch);
  for (const auto& bc : b.ch)
    c.printf("  channel: {} ({}, {:g} nm)\n", bc.name.c_str(),
             bc.kind == ChKind::Beta ? "beta" : "alpha", bc.wlUm * 1e3);
  for (std::size_t k = 0; k < b.depWl.size(); ++k)
    c.printf("  measured delta_l column {}: {:.6g} nm, %\n", static_cast<int>(k) + 1,
             b.depWl[k] * 1e3);
  c.printf("lidar ratio S=alpha/beta smoothness constraint along altitude: {}\n",
           a.lidarRatioCons ? "enabled" : "disabled");

  const auto tables = defaultTableRepositoryFactory();
  RunSetup st = prepareRun(a, c, solveCh, false, 1.45, -0.005, b.depWl, *tables);

  const std::vector<double> r0Grid = geomspace(st.r0MinEff, a.r0Max, a.nr0);
  const std::vector<double> r1Grid = geomspace(a.r1Min, st.r1MaxEff, a.nr1);
  DesignSpec spec;
  spec.monotone = (a.method == Method::Monotone);
  spec.degrees = {a.degree};
  spec.nBasis = a.nBasis;
  spec.bins = a.vBins;
  spec.zeroBoundary = !a.noZeroBoundary;
  spec.quadOrder = a.quadOrder;
  spec.maxLogSpan = a.logSpan;
  spec.regOrder = a.regOrder;
  spec.kernelOrder = a.kernelOrder;
  spec.sfrac = st.sfrac;
  const Design design = designBuild(
      b.nch, st.kernels(), st.mRe, st.mIm, r0Grid, r1Grid, a.minRatio, spec,
      cancel,
      [&](double f) {
        reportProgress(progress, Stage::Design, sliceFraction(0.05, 0.35, 0, 1, f));
      },
      jobs);
  throwIfCancelled(cancel);
  reportProgress(progress, Stage::Design, 0.35);
  c.printf("  matrices A precomputed: {} windows x {} m\n", design.nW,
           design.nM);
  reportCondition(design, c);
  c.printf("  kernel order: {} ({}); result converted to dV/dln r\n",
           design.kernelOrder, kernelOrderLabel(design.kernelOrder).c_str());
  reportEnsembleSize(a, design.nW * design.nM, c);

  const std::string outDir = batchOutDir(a);
  std::error_code ec;
  fs::create_directories(outDir, ec);

  const std::vector<CommonWl> common = commonWavelengths(b);
  const int nl = static_cast<int>(common.size());
  const bool writeLidar = a.lidarRatioCons && nl > 0;
  writeBatchHeaders(outDir, b, st.ds, common, writeLidar,
                    st.mix.get());
  Metrics met = newMetrics(b, st.ds, nl, st.mix.get());
  std::vector<ReportFigure> summaryFigures;
  std::vector<ReportFigure> altitudeFigures;
  // The GUI keeps the result in memory and may export a report later, so the
  // figure list is collected even when no report file was requested.
  const bool wantReportFigures = !a.report.empty() || out != nullptr;
  std::vector<ReportFigure>* altitudeOut =
      wantReportFigures ? &altitudeFigures : nullptr;

  BatchDepol bd;
  bd.b = &b;
  bd.w = a.depolRatioW;
  bd.mode = a.depolRatioMode;
  if (a.depolRatioCons && b.ndep > 0 && depolSetAvailable(&st.ds) && a.depolRatioW > 0) {
    std::vector<int> iw;
    depolColumnMatch(st.ds, b.depWl, a.batch, c, iw, bd.cols);
    if (iw.empty()) {
      c.warnf(
          "[warning] --depol-ratio-cons: no measured depolarization matching "
          "S11/S22 wavelengths; constraint is not applied\n");
    } else if (const auto proj = depolProjBuild(st.ds, design, iw)) {
      bd.proj = proj;
      c.printf("depolarization ratio constraint delta_l: enabled (weight {:g}, "
               "mode {})\n",
               a.depolRatioW,
               a.depolRatioMode == DepolMode::Func ? "func" : "rank");
    }
  }

  // Altitude-independent grids and the spectral interpolation cache, built once
  // and reused for every altitude.
  ProfileScratch profileScratch;
  initProfileScratch(a, st.r0MinEff, st.r1MaxEff, profileScratch);

  const bool retain = a.lidarRatioCons && b.nAlt >= 2 && nl > 0;
  if (retain) {
    std::vector<Solutions> per(static_cast<std::size_t>(b.nAlt));
    std::vector<std::vector<double>> depPen(static_cast<std::size_t>(b.nAlt));
    for (int h = 0; h < b.nAlt; ++h) {
      throwIfCancelled(cancel);
      reportProgress(progress, Stage::Scan,
                     sliceFraction(0.35, 0.60, h, b.nAlt),
                     "altitude " + formatG6(b.alt[static_cast<std::size_t>(h)]));
      const std::vector<double> g1(
          b.data.begin() + static_cast<std::ptrdiff_t>(h * b.nch),
          b.data.begin() + static_cast<std::ptrdiff_t>((h + 1) * b.nch));
      c.printf("  scanning altitude {:g} m...\n", b.alt[static_cast<std::size_t>(h)]);
      const auto cons = bd.cons(h);
      per[static_cast<std::size_t>(h)] =
          scanVariants(design, g1, a.gammaSelect, a.gammaRel, a.gammaMin,
                       a.gammaMax, a.ngamma, a.nonneg, !a.absolute, c,
                       cons ? &*cons : nullptr, cancel, {}, jobs, a.solver);
      if (per[static_cast<std::size_t>(h)].n == 0)
        throw std::runtime_error("no valid [r0, r1] window");
      if (bd.proj && bd.mode == DepolMode::Rank) {
        depPen[static_cast<std::size_t>(h)] = depolPenaltyVector(
            per[static_cast<std::size_t>(h)], *bd.proj, bd.targets(h), bd.w);
        rankByDepol(per[static_cast<std::size_t>(h)], *bd.proj, bd.targets(h),
                    bd.w);
      }
    }
    c.printf("  applying lidar-ratio constraint at {} common wavelength(s)\n",
             nl);
    std::vector<std::vector<double>> S(static_cast<std::size_t>(b.nAlt));
    for (int h = 0; h < b.nAlt; ++h) {
      const int n = per[static_cast<std::size_t>(h)].n;
      S[static_cast<std::size_t>(h)].assign(
          static_cast<std::size_t>(n * std::max(nl, 1)),
          std::numeric_limits<double>::quiet_NaN());
      for (int t = 0; t < n; ++t) {
        const int id = per[static_cast<std::size_t>(h)].sol[static_cast<std::size_t>(t)].id;
        for (int k = 0; k < nl; ++k)
          S[static_cast<std::size_t>(h)][static_cast<std::size_t>(id * nl + k)] =
              lidarRatioValue(
                  per[static_cast<std::size_t>(h)].sol[static_cast<std::size_t>(t)].gFit,
                  common, k);
      }
    }
    applyLidarConstraint(a, per, b.alt, nl, a.lidarRatioW, a.lidarRatioIter, S,
                         depPen);
    reportProgress(progress, Stage::Output, 0.62);
    for (int h = 0; h < b.nAlt; ++h) {
      throwIfCancelled(cancel);
      reportProgress(progress, Stage::Output,
                     sliceFraction(0.62, 0.90, h, b.nAlt),
                     "altitude " + formatG6(b.alt[static_cast<std::size_t>(h)]));
      const std::vector<double> g1(
          b.data.begin() + static_cast<std::ptrdiff_t>(h * b.nch),
          b.data.begin() + static_cast<std::ptrdiff_t>((h + 1) * b.nch));
      emitProfile(a, outDir, b.alt[static_cast<std::size_t>(h)], b, solveCh, g1,
                  per[static_cast<std::size_t>(h)], st.kernels(), st.mRe, st.mIm,
                  design.geom, st.r0MinEff, st.r1MaxEff, common, nl,
                  writeLidar, met, h, st.ds, *st.src, st.mix.get(), altitudeOut,
                  out, c, &profileScratch);
    }
  } else {
    if (a.lidarRatioCons && b.nAlt < 2)
      c.printf("  [warning] --lidar-ratio-cons: at least 2 altitudes required\n");
    for (int h = 0; h < b.nAlt; ++h) {
      throwIfCancelled(cancel);
      reportProgress(progress, Stage::Scan,
                     sliceFraction(0.35, 0.90, h, b.nAlt),
                     "altitude " + formatG6(b.alt[static_cast<std::size_t>(h)]));
      const std::vector<double> g1(
          b.data.begin() + static_cast<std::ptrdiff_t>(h * b.nch),
          b.data.begin() + static_cast<std::ptrdiff_t>((h + 1) * b.nch));
      c.printf("  scanning altitude {:g} m...\n", b.alt[static_cast<std::size_t>(h)]);
      const auto cons = bd.cons(h);
      Solutions sols =
          scanVariants(design, g1, a.gammaSelect, a.gammaRel, a.gammaMin,
                       a.gammaMax, a.ngamma, a.nonneg, !a.absolute, c,
                       cons ? &*cons : nullptr, cancel, {}, jobs, a.solver);
      if (sols.n == 0) throw std::runtime_error("no valid [r0, r1] window");
      if (bd.proj && bd.mode == DepolMode::Rank)
        rankByDepol(sols, *bd.proj, bd.targets(h), bd.w);
      reportProgress(progress, Stage::Output,
                     sliceFraction(0.35, 0.90, h, b.nAlt, 0.5),
                     "altitude " + formatG6(b.alt[static_cast<std::size_t>(h)]));
      emitProfile(a, outDir, b.alt[static_cast<std::size_t>(h)], b, solveCh, g1,
                  sols, st.kernels(), st.mRe, st.mIm, design.geom, st.r0MinEff,
                  st.r1MaxEff, common, nl, writeLidar, met, h, st.ds, *st.src,
                  st.mix.get(), altitudeOut, out, c, &profileScratch);
    }
  }

  // Plots and the batch report are the last phases; they get their own slices
  // so the bar advances to 100% instead of stalling and jumping at the end.
  reportProgress(progress, Stage::Output, 0.90);
  if (!a.noPlot) {
    PlotOptions po;
    po.fontSize = a.plotFontSize;
    po.bestLimit = a.plotBestLimit;
    po.con = &c;
    const std::string ext = plotFormatExt(a.plotFormat);

    const std::string refractivePath =
        (fs::path(outDir) / ("refractive." + ext)).string();
    if (plotRefractiveProfile(po, refractivePath, b.alt, met.mRe, met.mIm) &&
        wantReportFigures)
      summaryFigures.push_back(
          {refractivePath, "Показатель преломления по высотам"});

    auto seriesPlot = [&](const std::string& name, const std::string& title,
                          const std::string& xlabel,
                          const std::vector<std::vector<double>>& vals,
                          const std::vector<std::string>& names,
                          const std::vector<bool>& dashed, bool logAuto,
                          const std::string& caption) {
      if (!anyFinite(vals)) return;
      const std::string path =
          (fs::path(outDir) / (name + "." + ext)).string();
      if (plotProfilesStyled(po, path, title, xlabel,
                             static_cast<int>(vals.size()), b.alt, vals, names,
                             dashed, logAuto) &&
          wantReportFigures)
        summaryFigures.push_back({path, caption});
    };
    std::vector<double> errPct(static_cast<std::size_t>(b.nAlt));
    for (int i = 0; i < b.nAlt; ++i)
      errPct[static_cast<std::size_t>(i)] = met.err[static_cast<std::size_t>(i)] * 100.0;
    seriesPlot("error", "Mean relative retrieval error, %", "Err, %", {errPct},
               {"Err"}, {}, true,
               "Средняя относительная ошибка восстановления");
    seriesPlot("volumes", "Volume concentration of modes", "V, um^{3}/cm^{3}",
               {met.V, met.Vc, met.Vf}, {"V", "V_{c}", "V_{f}"}, {}, true,
               "Объёмная концентрация мод");
    seriesPlot("radii", "Mode radii", "r, um", {met.rmf, met.rmc, met.reff},
               {"r_{mf}", "r_{mc}", "r_{eff}"}, {}, true, "Радиусы мод");
    seriesPlot("concentration", "Number concentration", "N, cm^{-3}", {met.Nc},
               {"N"}, {}, true, "Счётная концентрация");
    seriesPlot("sigma", "Lognormal mode widths", "sigma",
               {met.sgf, met.sgc, met.sgo},
               {"sigma_{f}", "sigma_{c}", "sigma"}, {}, true,
               "Ширины логнормальных мод");
    if (nl > 0) {
      std::vector<std::vector<double>> sv;
      std::vector<std::string> sn;
      for (int k = 0; k < std::min(nl, 32); ++k) {
        sv.emplace_back(met.S.begin() + static_cast<std::ptrdiff_t>(k * b.nAlt),
                        met.S.begin() + static_cast<std::ptrdiff_t>((k + 1) * b.nAlt));
        sn.push_back("S_{" + formatG6(common[static_cast<std::size_t>(k)].wl * 1e3) +
                     "}");
      }
      seriesPlot("lidar_ratios", "Lidar ratio S = α/β", "S = α/β, sr",
                 sv, sn, {}, true, "Лидарное отношение S = α/β");
    }
    if (!met.dpol.empty() || !met.dpolMeas.empty()) {
      std::vector<std::vector<double>> dv = met.dpol;
      dv.insert(dv.end(), met.dpolMeas.begin(), met.dpolMeas.end());
      std::vector<std::string> dn;
      std::vector<bool> dashed;
      for (double wl : met.dpolWl) {
        dn.push_back("δ_{l,calc}(" + formatG6(wl * 1e3) + " nm)");
        dashed.push_back(true);
      }
      for (double wl : met.dpolMeasWl) {
        dn.push_back("δ_{l,meas}(" + formatG6(wl * 1e3) + " nm)");
        dashed.push_back(false);
      }
      seriesPlot("delpol", "Linear depolarization ratio δ_{l}", "δ_{l}, %", dv,
                 dn, dashed, false, "Линейная деполяризация δ_l");
    }
    if (!met.sfVolMean.empty())
      seriesPlot("sphere_fraction", "Sphere fraction (by volume)",
                 "sfrac (volume), 0..1",
                 {met.sfVolMean, met.sfVolLow, met.sfVolHigh},
                 {"sfrac_{vol}", "lower", "upper"}, {}, false,
                 "Доля сфер по объёму (смесь)");
  }

  if (a.solver == SolveBackend::Cholesky)
    c.printf("solver chol: SVD fallback count = {}\n",
             static_cast<long long>(cholFallbackCount()));
  c.printf("batch processing finished; results: {}\n", outDir.c_str());

  reportProgress(progress, Stage::Output, 0.95);
  if (!a.report.empty() || out != nullptr) {
    // Report material is captured here (render-free); the document itself is
    // assembled by batchReportDoc() either right below (CLI file) or later at
    // export time (GUI/Web).
    BatchReport rep;
    rep.timestamp = reportTimestamp();
    rep.inputPath = a.batch;
    rep.sourceLabel =
        st.src ? st.src->label() : std::string("встроенные таблицы");
    rep.method = (a.method == Method::Monotone) ? "monotone" : "spline";
    rep.options = appliedOptionLines(a);
    rep.text = c.capturedOut();
    rep.warnings = c.capturedWarnings();
    auto addSection = [&rep](const std::string& title,
                             const std::vector<ReportFigure>& figs) {
      if (figs.empty()) return;
      BatchReportSection s;
      s.title = title;
      for (const ReportFigure& f : figs)
        s.figures.push_back({f.path, f.caption});
      rep.sections.push_back(std::move(s));
    };
    addSection("Сводные графики по высотам", summaryFigures);
    addSection("Графики по высотам", altitudeFigures);
    if (!a.report.empty())
      writeReportDoc(outDir, a.report,
                     batchReportDoc(b, rep, batchReportTables(b, met)), c);
    if (out != nullptr) out->report = std::move(rep);
  }

  if (out != nullptr) {
    out->outDir = outDir;
    out->nl = nl;
    out->err = met.err;
    out->V = met.V;
    out->Vc = met.Vc;
    out->Vf = met.Vf;
    out->rmf = met.rmf;
    out->rmc = met.rmc;
    out->rmo = met.rmo;
    out->reff = met.reff;
    out->Nc = met.Nc;
    out->sgf = met.sgf;
    out->sgc = met.sgc;
    out->sgo = met.sgo;
    out->mRe = met.mRe;
    out->mIm = met.mIm;
    out->S = met.S;
    out->dpol = met.dpol;
    out->dpolMeas = met.dpolMeas;
    out->dpolWl = met.dpolWl;
    out->dpolMeasWl = met.dpolMeasWl;
    out->commonWlNm.resize(static_cast<std::size_t>(nl));
    for (int k = 0; k < nl; ++k)
      out->commonWlNm[static_cast<std::size_t>(k)] =
          common[static_cast<std::size_t>(k)].wl * 1e3;
    out->sfNumMean = met.sfNumMean;
    out->sfNumLow = met.sfNumLow;
    out->sfNumHigh = met.sfNumHigh;
    out->sfVolMean = met.sfVolMean;
    out->sfVolLow = met.sfVolLow;
    out->sfVolHigh = met.sfVolHigh;
  }
  reportProgress(progress, Stage::Done, 1.0);
}

}  // namespace csolve::app
