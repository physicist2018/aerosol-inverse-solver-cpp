// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "batch_detail.hpp"
#include "common.hpp"
#include "depol.hpp"
#include "plot.hpp"
#include "profile.hpp"
#include "report_doc.hpp"
#include "spectra.hpp"

namespace csolve {

namespace fs = std::filesystem;

namespace {

void writeText(const std::string& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary);
  if (!out) throw std::runtime_error("failed to open file for writing: " + path);
  out << text;
}

void appendText(const std::string& path, const std::string& text) {
  std::ofstream out(path, std::ios::app | std::ios::binary);
  if (!out) throw std::runtime_error("failed to open file for writing: " + path);
  out << text;
}

std::string join(const std::vector<std::string>& v, const char* sep) {
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i) {
    if (i) out += sep;
    out += v[i];
  }
  return out;
}

void writeSpectrumFile(const std::string& outDir, double h, const Spectra& sp) {
  std::ostringstream sb;
  sb << "# altitude H = " << formatG6(h) << " m\n";
  sb << "# alpha [1/m], beta [1/(m sr)], lidar_ratio [sr], delta_l [%]\n";
  sb << "# measured:";
  auto writeMeas = [&](const char* prefix, const std::vector<WlPoint>& pts) {
    for (const auto& p : pts)
      sb << ' ' << prefix << formatG6(p.wlNm) << '=' << formatG6(p.value);
  };
  if (sp.alpha) writeMeas("a", sp.alpha->meas);
  if (sp.beta) writeMeas("b", sp.beta->meas);
  if (sp.lidar) writeMeas("S", sp.lidar->meas);
  if (sp.delta) writeMeas("dep", sp.delta->meas);
  sb << "\n# lambda_nm alpha_mean alpha_low alpha_high beta_mean beta_low "
        "beta_high delta_mean delta_low delta_high lidar_mean lidar_low "
        "lidar_high\n";
  auto val = [](const std::optional<SpectrumSet>& s, std::size_t i) {
    return s && i < s->mean.size() ? s->mean[i]
                                   : std::numeric_limits<double>::quiet_NaN();
  };
  auto lo = [](const std::optional<SpectrumSet>& s, std::size_t i) {
    return s && i < s->low.size() ? s->low[i]
                                  : std::numeric_limits<double>::quiet_NaN();
  };
  auto hi = [](const std::optional<SpectrumSet>& s, std::size_t i) {
    return s && i < s->high.size() ? s->high[i]
                                   : std::numeric_limits<double>::quiet_NaN();
  };
  for (std::size_t i = 0; i < sp.wlNm.size(); ++i) {
    sb << formatG6(sp.wlNm[i]) << "  " << formatG6(val(sp.alpha, i)) << "  "
       << formatG6(lo(sp.alpha, i)) << "  " << formatG6(hi(sp.alpha, i)) << "  "
       << formatG6(val(sp.beta, i)) << "  " << formatG6(lo(sp.beta, i)) << "  "
       << formatG6(hi(sp.beta, i)) << "  " << formatG6(val(sp.delta, i)) << "  "
       << formatG6(lo(sp.delta, i)) << "  " << formatG6(hi(sp.delta, i)) << "  "
       << formatG6(val(sp.lidar, i)) << "  " << formatG6(lo(sp.lidar, i)) << "  "
       << formatG6(hi(sp.lidar, i)) << '\n';
  }
  writeText((fs::path(outDir) / ("spectrum_" + formatG6(h) + ".txt")).string(),
            sb.str());
}

// Writes dist_<h>.txt and appends the summary rows; returns the mean error.
double writeProfileFile(const std::string& outDir, double h, const BatchInput& b,
                        const std::vector<double>& g1, int rawCount,
                        const Profile& p, const std::vector<double>& calcWl,
                        const std::vector<double>& calcVals,
                        const std::vector<double>& measVals) {
  std::ostringstream sb;
  sb << "# altitude H = " << formatG6(h) << " m\n";
  if (b.thinWindow > 0)
    sb << "# altitude averaging: window " << formatG6(b.thinWindow) << " m, "
       << rawCount << " input rows\n";
  sb << "# input data (beta [1/(m sr)], alpha [1/m]):";
  for (int j = 0; j < b.nch; ++j)
    sb << ' ' << b.ch[static_cast<std::size_t>(j)].name << '='
       << formatG6(g1[static_cast<std::size_t>(j)]);
  sb << "\n# r, um  dV/dln r, um3/cm3  V, um3/cm3";
  for (double wl : calcWl) sb << "  depol_calc_" << formatG6(wl * 1e3);
  for (double wl : b.depWl) sb << "  depol_meas_" << formatG6(wl * 1e3);
  sb << "  n_low  n_high\n";
  sb << "# V - cumulative volume (monotone)\n";
  sb << "# depol - linear depolarization, % (nan if no S11/S22 or "
        "measurement)\n";
  sb << "# n_low/n_high - min/max over the best solutions, before smoothing\n";
  for (int i = 0; i < p.nr; ++i) {
    const double nv = p.nAvg[static_cast<std::size_t>(i)] / kCm3PerM3;
    if (!isFinite(nv)) continue;
    const double vv = i < static_cast<int>(p.vCum.size())
                          ? p.vCum[static_cast<std::size_t>(i)] / kCm3PerM3
                          : std::numeric_limits<double>::quiet_NaN();
    sb << formatG6(p.rGrid[static_cast<std::size_t>(i)]) << "  " << formatG6(nv)
       << "  " << formatG6(vv);
    for (double v : calcVals) sb << "  " << formatG6(v);
    for (double v : measVals) sb << "  " << formatG6(v);
    const double lowv =
        i < static_cast<int>(p.nLow.size())
            ? p.nLow[static_cast<std::size_t>(i)] / kCm3PerM3
            : std::numeric_limits<double>::quiet_NaN();
    const double highv =
        i < static_cast<int>(p.nHigh.size())
            ? p.nHigh[static_cast<std::size_t>(i)] / kCm3PerM3
            : std::numeric_limits<double>::quiet_NaN();
    sb << "  " << formatG6(lowv) << "  " << formatG6(highv) << '\n';
  }
  writeText((fs::path(outDir) / ("dist_" + formatG6(h) + ".txt")).string(),
            sb.str());

  std::ostringstream mf;
  mf << formatG6(h) << "  " << formatG6(p.modes.fine.V / kCm3PerM3) << "  "
     << formatG6(p.modes.coarse.V / kCm3PerM3) << "  "
     << formatG6(p.moments.VolConcUm3PerCm3) << "  "
     << formatG6(p.modes.fine.Rm) << "  " << formatG6(p.modes.coarse.Rm) << "  "
     << formatG6(p.modes.overall.Rm) << "  " << formatG6(p.moments.REffUm)
     << "  " << formatG6(p.moments.NCm3) << "  "
     << formatG6(p.modes.fine.Sigma) << "  "
     << formatG6(p.modes.coarse.Sigma) << "  "
     << formatG6(p.modes.overall.Sigma) << '\n';
  appendText((fs::path(outDir) / "moments.txt").string(), mf.str());

  std::ostringstream rf;
  rf << formatG6(h) << "  " << formatG6(p.mRe) << "  " << formatG6(p.mIm)
     << '\n';
  appendText((fs::path(outDir) / "refractive.txt").string(), rf.str());

  std::ostringstream ef;
  ef << formatG6(h);
  double errSum = 0.0;
  for (int j = 0; j < b.nch; ++j) {
    const double rel =
        std::abs(p.gFit[static_cast<std::size_t>(j)] -
                 g1[static_cast<std::size_t>(j)]) /
        g1[static_cast<std::size_t>(j)];
    ef << "  " << formatG6(rel);
    errSum += rel;
  }
  errSum /= b.nch;
  ef << "  " << formatG6(errSum) << '\n';
  appendText((fs::path(outDir) / "errors.txt").string(), ef.str());
  return errSum;
}

double reportAt(const std::vector<double>& v, int i) {
  return i >= 0 && i < static_cast<int>(v.size())
             ? v[static_cast<std::size_t>(i)]
             : std::numeric_limits<double>::quiet_NaN();
}

}  // namespace

Metrics newMetrics(const BatchInput& b, const DepolSet& ds, int nl,
                   const MixtureData* mix) {
  Metrics m;
  m.nAlt = b.nAlt;
  m.nl = nl;
  m.err.assign(static_cast<std::size_t>(b.nAlt), std::numeric_limits<double>::quiet_NaN());
  m.V = m.Vc = m.Vf = m.rmf = m.rmc = m.rmo = m.reff = m.Nc = m.sgf = m.sgc =
      m.sgo = m.mRe = m.mIm = m.err;
  m.S.assign(static_cast<std::size_t>(b.nAlt * std::max(nl, 1)),
             std::numeric_limits<double>::quiet_NaN());
  if (depolSetAvailable(&ds)) {
    m.dpolWl = ds.wl;
    m.dpol.assign(ds.wl.size(), m.err);
  }
  if (b.ndep > 0) {
    m.dpolMeasWl = b.depWl;
    m.dpolMeas.assign(static_cast<std::size_t>(b.ndep), m.err);
    for (int k = 0; k < b.ndep; ++k)
      for (int h = 0; h < b.nAlt; ++h)
        m.dpolMeas[static_cast<std::size_t>(k)][static_cast<std::size_t>(h)] =
            b.dep[static_cast<std::size_t>(h * b.ndep + k)];
  }
  if (mix != nullptr) {
    m.sfNumMean = m.sfNumLow = m.sfNumHigh = m.sfVolMean = m.sfVolLow =
        m.sfVolHigh = m.err;
  }
  return m;
}

std::string batchOutDir(const Args& a) {
  if (!a.batchOutDir.empty()) return a.batchOutDir;
  if (!a.outDir.empty()) return a.outDir;
  std::error_code ec;
  const fs::path p = fs::absolute(a.batch, ec);
  if (ec) return fs::path(a.batch).parent_path().string();
  return p.parent_path().string();
}

void writeBatchHeaders(const std::string& outDir, const BatchInput& b,
                       const DepolSet& ds, const std::vector<CommonWl>& common,
                       bool writeLidar, const MixtureData* mix) {
  writeText((fs::path(outDir) / "moments.txt").string(),
            "# H  Vf  Vc  V  rmf  rmc  rm  reff  N  sigma_f  sigma_c  sigma\n"
            "# V - um3/cm3; rm/reff - um; N - cm^-3; sigma - dimensionless.\n");
  writeText((fs::path(outDir) / "refractive.txt").string(), "# H  Re(m)  Im(m)\n");
  {
    std::vector<std::string> names;
    for (const auto& ch : b.ch) names.push_back(ch.name);
    writeText((fs::path(outDir) / "errors.txt").string(),
              "# H  " + join(names, "  ") +
                  "  Err\n# relative errors |g_fit-g1|/g1 (Err = mean)\n");
  }
  {
    std::string h = "# H";
    for (double wl : ds.wl) h += "  delta_l_" + formatG6(wl * 1e3);
    for (double wl : b.depWl) h += "  delta_l_meas_" + formatG6(wl * 1e3);
    h += "\n# linear depolarization at 180 deg, % (delta_l = "
         "(S11-S22)/(S11+S22)*100)\n";
    if (!depolSetAvailable(&ds))
      h += "# nan: tables have no valid S11/S22 columns\n";
    writeText((fs::path(outDir) / "delpol.txt").string(), h);
  }
  if (writeLidar) {
    std::string h = "# H  ";
    for (std::size_t k = 0; k < common.size(); ++k) {
      if (k) h += "  ";
      h += "S_" + formatG6(common[k].wl * 1e3);
    }
    h += "\n# retrieved lidar ratio S = alpha/beta at common wavelengths\n";
    writeText((fs::path(outDir) / "lidar_ratios.txt").string(), h);
  }
  if (mix != nullptr) {
    writeText((fs::path(outDir) / "sphere_fraction.txt").string(),
              "# H  sf_num_mean  sf_num_low  sf_num_high  sf_vol_mean  "
              "sf_vol_low  sf_vol_high\n# sphere fraction in the mixture "
              "sphere+" +
                  mix->nonType +
                  ": num - by concentration, vol - by volume\n");
  }
}

void emitProfile(const Args& a, const std::string& outDir, double h,
                 const BatchInput& b, const std::vector<Channel>& solveCh,
                 const std::vector<double>& g1, const Solutions& sols,
                 const std::vector<KTable>& kts,
                 const std::vector<double>& mre,
                 const std::vector<double>& mim,
                 const std::vector<Geom>& geom, double r0Min, double r1Max,
                 const std::vector<CommonWl>& common, int nl, bool writeLidar,
                 Metrics& met, int hi, const DepolSet& ds, TableSource& src,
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

bool anyFinite(const std::vector<std::vector<double>>& vals) {
  for (const auto& s : vals)
    for (double v : s)
      if (isFinite(v)) return true;
  return false;
}

// Tables of the batch report: microphysics/optics, log-normal modes and
// linear depolarization (the latter only when finite values exist). Shared by
// the in-run path (Metrics, fresh from emitProfile) and the export path
// (BatchResult, the in-memory mirror).
template <class M>
std::vector<ReportTable> batchReportTablesImpl(const BatchInput& b,
                                               const M& met) {
  std::vector<ReportTable> tables;
  ReportTable micro;
  micro.title =
      "Микрофизика и оптика по высотам (V — µm³/cm³; r — µm; N — cm⁻³; "
      "Err — %)";
  micro.headers = {"H, м", "V", "Vc", "Vf", "N", "reff", "Re(m)",
                   "Im(m)", "Err"};
  const bool withSfrac =
      static_cast<int>(met.sfVolMean.size()) == b.nAlt && b.nAlt > 0;
  if (withSfrac) micro.headers.push_back("sfrac (объём)");

  ReportTable modes;
  modes.title = "Параметры логнормальных мод";
  modes.headers = {"H, м", "rmf", "rmc", "rm", "σf", "σc", "σ"};

  for (int i = 0; i < b.nAlt; ++i) {
    std::vector<std::string> row = {
        formatG6(b.alt[static_cast<std::size_t>(i)]),
        reportNum(reportAt(met.V, i)),
        reportNum(reportAt(met.Vc, i)),
        reportNum(reportAt(met.Vf, i)),
        reportNum(reportAt(met.Nc, i)),
        reportNum(reportAt(met.reff, i)),
        reportNum(reportAt(met.mRe, i)),
        reportNum(reportAt(met.mIm, i)),
        reportNum(reportAt(met.err, i) * 100.0),
    };
    if (withSfrac) row.push_back(reportNum(reportAt(met.sfVolMean, i)));
    micro.rows.push_back(row);
    modes.rows.push_back({
        formatG6(b.alt[static_cast<std::size_t>(i)]),
        reportNum(reportAt(met.rmf, i)),
        reportNum(reportAt(met.rmc, i)),
        reportNum(reportAt(met.rmo, i)),
        reportNum(reportAt(met.sgf, i)),
        reportNum(reportAt(met.sgc, i)),
        reportNum(reportAt(met.sgo, i)),
    });
  }
  tables.push_back(micro);
  tables.push_back(modes);

  if (!anyFinite(met.dpol) && !anyFinite(met.dpolMeas)) return tables;

  ReportTable dep;
  dep.title = "Линейная деполяризация δ_l, %";
  dep.headers.push_back("H, м");
  for (double wl : met.dpolWl)
    dep.headers.push_back("δ_l(" + formatG6(wl * 1e3) + ")");
  for (double wl : met.dpolMeasWl)
    dep.headers.push_back("δ_l^meas(" + formatG6(wl * 1e3) + ")");
  for (int i = 0; i < b.nAlt; ++i) {
    std::vector<std::string> row;
    row.push_back(formatG6(b.alt[static_cast<std::size_t>(i)]));
    for (const auto& v : met.dpol) row.push_back(reportNum(reportAt(v, i)));
    for (const auto& v : met.dpolMeas)
      row.push_back(reportNum(reportAt(v, i)));
    dep.rows.push_back(row);
  }
  tables.push_back(dep);
  return tables;
}

std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const Metrics& met) {
  return batchReportTablesImpl(b, met);
}

std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const BatchResult& r) {
  return batchReportTablesImpl(b, r);
}

ReportDoc batchReportDoc(const BatchInput& b, const BatchReport& rep,
                         const std::vector<ReportTable>& tables) {
  ReportDoc doc;
  doc.title = "aerosol-inverse-solver-cpp: пакетный отчёт по высотам";
  doc.meta = "Дата: " + rep.timestamp +
             "; входные данные: " + rep.inputPath +
             "; высот: " + std::to_string(b.nAlt) +
             "; таблицы: " + rep.sourceLabel;
  if (b.thinWindow > 0)
    doc.meta += "; усреднение по высоте: окно " + formatG6(b.thinWindow) +
                " м";
  doc.meta += "; метод: ";
  doc.meta += rep.method;
  doc.options = rep.options;
  doc.text = rep.text;
  doc.warnings = rep.warnings;
  doc.tables = tables;
  for (const BatchReportSection& s : rep.sections) {
    ReportSection rs;
    rs.title = s.title;
    for (const BatchReportFigure& f : s.figures)
      rs.figures.push_back({f.path, f.caption});
    doc.sections.push_back(std::move(rs));
  }
  return doc;
}

}  // namespace csolve
