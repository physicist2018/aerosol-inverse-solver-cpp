// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "run.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "args.hpp"
#include "batch.hpp"
#include "basis.hpp"
#include "common.hpp"
#include "console.hpp"
#include "depol.hpp"
#include "design.hpp"
#include "inverse.hpp"
#include "json.hpp"
#include "kernels.hpp"
#include "mixture.hpp"
#include "monotone.hpp"
#include "plot.hpp"
#include "prepare.hpp"
#include "profile.hpp"
#include "report.hpp"
#include "report_doc.hpp"
#include "spectra.hpp"
#include "stats.hpp"
#include "tables.hpp"

#ifndef CSOLVE_VERSION
#define CSOLVE_VERSION "1.0.0"
#endif

namespace csolve {

namespace {

constexpr double kMEps = 1e-6;

struct RunInput {
  std::vector<Channel> channels;
  std::vector<double> g1;
  std::vector<double> depWl, depVal;
  bool demo = false;
  double trueRe = 1.45;
  double trueIm = -0.005;
};

int mIndex(const std::vector<double>& mre, const std::vector<double>& mim,
           double re, double im) {
  for (std::size_t i = 0; i < mre.size(); ++i)
    if (std::abs(mre[i] - re) <= kMEps && std::abs(mim[i] - im) <= kMEps)
      return static_cast<int>(i);
  return -1;
}

struct XorShift {
  std::uint64_t state;
  explicit XorShift(int seed)
      : state(seed == 0 ? 88172645463325252ULL
                        : static_cast<std::uint64_t>(seed) * 6364136223846793005ULL +
                              1442695040888963407ULL) {}
  std::uint64_t next() {
    state ^= state >> 12;
    state ^= state << 25;
    state ^= state >> 27;
    return state * 2685821657736338717ULL;
  }
  double uniform() {
    return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
  }
  double normal() {
    double u1 = uniform();
    const double u2 = uniform();
    if (u1 <= 0) u1 = 1e-300;
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
  }
};

std::vector<double> forwardMeasurements(const KTable& kt,
                                        const std::vector<double>& rGrid,
                                        int order, double span) {
  const auto [nodes, weights] = quadratureGrid(rGrid, order, span);
  std::vector<double> out(static_cast<std::size_t>(kt.nch), 0.0);
  for (int j = 0; j < kt.nch; ++j) {
    double s = 0.0;
    for (std::size_t k = 0; k < nodes.size(); ++k) {
      const double r = nodes[k];
      s += weights[k] * ktableKernel(kt, j, r) * qDvol(r) *
           demoTrueDistribution(r);
    }
    out[static_cast<std::size_t>(j)] = s;
  }
  return out;
}

std::string resolveOutPath(const std::string& dir, const std::string& path) {
  if (dir.empty() || path.empty() || std::filesystem::path(path).is_absolute())
    return path;
  return (std::filesystem::path(dir) / path).string();
}

void ensureParentDir(const std::string& path) {
  const auto parent = std::filesystem::path(path).parent_path();
  if (!parent.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
  }
}

std::string lowercase(std::string s) {
  for (char& ch : s)
    ch = static_cast<char>(
        std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

ReportDoc singleReportDoc(const Args& a, const Console& c,
                          const Profile& prof,
                          const std::vector<ReportFigure>& figures) {
  ReportDoc doc;
  doc.title = "csolve: результат восстановления";
  doc.meta = "Дата: " + reportTimestamp() +
             "; входные данные: " +
             (a.data.empty() ? "демо-данные" : a.data);
  doc.options = appliedOptionLines(a);
  doc.text = c.capturedOut();
  doc.warnings = c.capturedWarnings();

  if (prof.sfracMix) {
    std::string nonType;
    splitMixType(a.type, nonType);
    ReportTable t;
    t.title = "Доля сфер (смесь sphere + " + nonType + ")";
    t.headers = {"величина", "значение"};
    t.rows = {
        {"доля сфер по концентрации (среднее)", reportNum(prof.sfracNum)},
        {"доля сфер по концентрации (диапазон)",
         reportNum(prof.sfracNumLow) + " … " + reportNum(prof.sfracNumHigh)},
        {"доля сфер по объёму (среднее)", reportNum(prof.sfracVol)},
        {"доля сфер по объёму (диапазон)",
         reportNum(prof.sfracVolLow) + " … " + reportNum(prof.sfracVolHigh)},
    };
    doc.tables.push_back(t);
  }
  if (!figures.empty()) doc.sections.push_back({"", figures});
  return doc;
}

void run(const Args& a, Console& c, double tAll) {
  RunInput in;
  if (a.data.empty()) {
    in.demo = true;
    if (a.hasMReal) in.trueRe = a.mReal;
    if (a.hasMImag) in.trueIm = a.mImag;
    for (double wl : {355.0, 532.0, 1064.0}) {
      Channel ch;
      ch.kind = ChKind::Beta;
      ch.wlUm = wl * 1e-3;
      ch.refWlUm = kTableRefWlUm;
      in.channels.push_back(ch);
    }
    for (double wl : {355.0, 532.0}) {
      Channel ch;
      ch.kind = ChKind::Alpha;
      ch.wlUm = wl * 1e-3;
      ch.refWlUm = kTableRefWlUm;
      in.channels.push_back(ch);
    }
    c.printf("demo on synthetic data\n");
  } else {
    MeasurementInput mi = loadJsonInput(a.data);
    in.channels = mi.channels;
    in.g1 = mi.g1;
    in.depWl = mi.depWl;
    in.depVal = mi.depVal;
    if (mi.hasMRe) in.trueRe = mi.mRe;
    if (mi.hasMIm) in.trueIm = mi.mIm;
    c.printf("data: %s; channels: %d\n", a.data.c_str(),
             static_cast<int>(in.channels.size()));
  }
  for (const Channel& ch : in.channels)
    c.printf("  channel: %s\n", ch.name().c_str());
  c.printf("input units: beta [1/(m sr)], alpha [1/m]\n");
  c.printf("kernel order: %d (%s; result converted to dV/dln r)\n",
           normalizeKernelOrder(a.kernelOrder),
           kernelOrderLabel(a.kernelOrder).c_str());
  if (a.method == Method::Monotone)
    c.printf("method: monotone functions (V(r) from non-negative bin "
             "increments)\n");
  else
    c.printf("method: B-splines (degree %d)\n", a.degree);
  c.printf("smoothing of the mean: %s (rel-lam=%g)\n",
           a.noSmooth ? "disabled" : "enabled", a.smoothLam);

  if (a.depolRatioCons && in.depWl.empty() && a.depolRatioExplicit)
    throw std::runtime_error(
        "option --depol-ratio-cons requires measured depolarization: add a "
        "\"depolarization\" group to the input JSON (or a dep<nm> column in "
        "batch mode)");

  RunSetup st = prepareRun(a, c, in.channels, in.demo, in.trueRe, in.trueIm,
                           in.depWl);

  if (in.demo) {
    if (st.mix) {
      const KTable* kt =
          st.mix->demoKernel(st.trueRe, st.trueIm, st.trueSfrac);
      if (kt == nullptr)
        throw std::runtime_error("demo: no combined kernel for the true m");
      in.g1 = forwardMeasurements(*kt, {a.r0Min, st.r1MaxEff}, 24, 0.05);
    } else {
      const int idx = mIndex(st.mRe, st.mIm, st.trueRe, st.trueIm);
      if (idx < 0) throw std::runtime_error("demo: m index not found");
      in.g1 = forwardMeasurements(st.kts[static_cast<std::size_t>(idx)],
                                  {a.r0Min, st.r1MaxEff}, 24, 0.05);
    }
    if (a.noise > 0) {
      XorShift rng(a.seed);
      for (double& g : in.g1) g *= 1.0 + a.noise * rng.normal();
    }
    std::string line = "measured coefficients g1: [";
    for (std::size_t j = 0; j < in.g1.size(); ++j) {
      if (j) line += ' ';
      line += formatG6(in.g1[j]);
    }
    line += "]\n";
    c.print(line);
  }

  const std::vector<double> r0Grid = geomspace(a.r0Min, a.r0Max, a.nr0);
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

  c.printf("scan (m, r0, r1, degree)...\n");
  const double tDesign = nowSec();
  const Design design = designBuild(static_cast<int>(in.channels.size()),
                                    st.kts, st.mRe, st.mIm, r0Grid, r1Grid,
                                    a.minRatio, spec);
  c.phase("design", tDesign);
  reportCondition(design, c);

  // Depolarization constraint setup.
  std::optional<DepolProj> depProj;
  std::vector<double> depTargets;
  std::optional<DepolCons> dc;
  if (a.depolRatioCons && !in.depWl.empty()) {
    if (!depolSetAvailable(&st.ds)) {
      c.warnf(
          "[warning] --depol-ratio-cons: tables have no valid S11/S22 "
          "columns; constraint is not applied\n");
    } else {
      std::vector<int> iw, col;
      depolColumnMatch(st.ds, in.depWl, "input data", c, iw, col);
      if (iw.empty()) {
        c.warnf(
            "[warning] --depol-ratio-cons: no measured depolarization "
            "matching S11/S22 wavelengths; constraint is not applied\n");
      } else if (!(a.depolRatioW > 0)) {
        c.printf("depolarization ratio constraint delta_l: disabled "
                 "(--depol-ratio-w 0)\n");
      } else {
        depProj = depolProjBuild(st.ds, design, iw);
        if (depProj) {
          depTargets.resize(col.size());
          for (std::size_t k = 0; k < col.size(); ++k)
            depTargets[k] = in.depVal[static_cast<std::size_t>(col[k])];
          c.printf("depolarization ratio constraint delta_l: enabled (weight "
                   "%g, mode %s)\n",
                   a.depolRatioW,
                   a.depolRatioMode == DepolMode::Func ? "func" : "rank");
          if (a.depolRatioMode == DepolMode::Func) {
            DepolCons cons;
            cons.proj = &*depProj;
            cons.w = a.depolRatioW;
            cons.targets = depTargets;
            dc = cons;
          }
        }
      }
    }
  }

  const double tScan = nowSec();
  Solutions sols = scanVariants(design, in.g1, a.gammaSelect, a.gammaRel,
                                a.gammaMin, a.gammaMax, a.ngamma, a.nonneg,
                                !a.absolute, c, dc ? &*dc : nullptr);
  c.phase("scan", tScan);
  if (sols.n == 0)
    throw std::runtime_error(
        "no valid window [r0, r1] - check the bounds and min-ratio");
  reportEnsembleSize(a, sols.n, c);
  if (depProj && a.depolRatioMode == DepolMode::Rank)
    rankByDepol(sols, *depProj, depTargets, a.depolRatioW);

  const double tOut = nowSec();
  const Profile prof =
      profileFinalize(a, in.channels, st.kts, sols, design.geom, a.r0Min,
                      st.r1MaxEff, in.g1, &st.ds, st.src.get(), st.mix.get(),
                      &in.depWl, &in.depVal, &c);
  c.phase("output", tOut);

  reportSummary(a, sols, in.g1, in.channels, prof, c);
  reportMoments(prof.moments, c);
  reportDepolarization(prof, c);
  reportModes(prof.modes, a.rSplit, a.modes, c);

  std::vector<ReportFigure> reportFigures;

  std::string nonType;
  if (isMixedType(a.type)) splitMixType(a.type, nonType);

  if (!a.json.empty()) {
    const std::string path = resolveOutPath(a.outDir, a.json);
    ensureParentDir(path);
    writeJsonResult(path, sols, prof, in.channels, in.g1, nonType,
                    a.sphereFracSet);
    c.printf("results saved: %s\n", path.c_str());
  }

  if (!a.noPlot) {
    const std::string ext = plotFormatExt(a.plotFormat);
    std::string plotPath = a.out;
    if (plotPath.empty()) plotPath = "result." + ext;
    plotPath = resolveOutPath(a.outDir, plotPath);
    ensureParentDir(plotPath);
    PlotOptions po;
    po.format = a.plotFormat;
    po.dpi = a.plotDpi;
    po.fontSize = a.plotFontSize;
    po.bestLimit = a.plotBestLimit;
    po.keepFiles = a.keepPlotTmp;
    po.backend = (a.plotting == "internal") ? PlotBackend::Internal
                                            : PlotBackend::Gnuplot;
    po.con = &c;
    std::vector<double> nTrue;
    if (in.demo) {
      nTrue.resize(static_cast<std::size_t>(prof.nr));
      for (int i = 0; i < prof.nr; ++i)
        nTrue[static_cast<std::size_t>(i)] =
            demoTrueDistribution(prof.rGrid[static_cast<std::size_t>(i)]);
    }
    if (plotResults(po, plotPath, prof.rGrid, nTrue, prof.nAvg, prof.nAvgRaw,
                    prof.nLow, prof.nHigh, prof.vCum, prof.nBest,
                    prof.nBestCount, in.channels, in.g1, prof.gFit, prof.mRe,
                    prof.mIm) &&
        !a.report.empty()) {
      reportFigures.push_back(
          {plotPath,
           "Результат восстановления: dV/dln r, V(r) и сравнение "
           "коэффициентов"});
    }
    if (prof.spectra) {
      for (const auto& panel : spectrumPanels(*prof.spectra)) {
        const std::string sp = spectrumPlotPath(plotPath, panel.suffix, ext);
        if (plotSpectrumPanel(po, sp, prof.spectra->wlNm, panel,
                              std::numeric_limits<double>::quiet_NaN()) &&
            !a.report.empty()) {
          reportFigures.push_back({sp, panel.title});
        }
      }
    }
  }

  c.phase("total", tAll);
  if (!a.report.empty()) {
    const ReportDoc doc = singleReportDoc(a, c, prof, reportFigures);
    writeReportDoc(a.outDir, a.report, doc, c);
  }
}

}  // namespace

int runMain(const std::vector<std::string>& argv) {
  try {
    Args a = parseArgs(argv);
    if (a.version) {
      std::cout << "csolve " << CSOLVE_VERSION << "\n";
      return 0;
    }
    if (a.help) {
      std::cout << usageText();
      return 0;
    }
    const bool timing = std::getenv("CSOLVE_TIME") != nullptr;
    std::ostringstream capOut, capErr;
    const bool capture = !a.report.empty();
    Console c(std::cout, std::cerr, timing, capture ? &capOut : nullptr,
              capture ? &capErr : nullptr);
#ifndef CSOLVE_PLOT_INTERNAL
    if (a.plotting == "internal") {
      c.warnf(
          "[warning] --plotting=internal is not available in this build; "
          "using gnuplot\n");
      a.plotting = "gnuplot";
    }
#else
    if (a.plotting == "internal" && a.plotFormat != "svg") {
      c.warnf(
          "[warning] --plotting=internal renders SVG; plot format switched "
          "from %s to svg\n",
          a.plotFormat.c_str());
      a.plotFormat = "svg";
      if (!a.out.empty()) {
        std::filesystem::path outPath(a.out);
        if (lowercase(outPath.extension().string()) != ".svg") {
          outPath.replace_extension(".svg");
          c.warnf("[warning] --plotting=internal: plot output renamed to %s\n",
                  outPath.string().c_str());
          a.out = outPath.string();
        }
      }
    }
#endif
    if (!a.report.empty() && !a.noPlot) {
      if (a.plotFormat != "svg") {
        c.warnf("[warning] --report: plot format switched from %s to svg\n",
                a.plotFormat.c_str());
        a.plotFormat = "svg";
      }
      if (!a.out.empty()) {
        std::filesystem::path outPath(a.out);
        if (lowercase(outPath.extension().string()) != ".svg") {
          outPath.replace_extension(".svg");
          c.warnf("[warning] --report: plot output renamed to %s\n",
                  outPath.string().c_str());
          a.out = outPath.string();
        }
      }
    }
    const double tAll = nowSec();
    if (!a.batch.empty()) {
      runBatch(a, c);
      c.phase("total", tAll);
      return 0;
    }
    run(a, c, tAll);
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}

}  // namespace csolve
