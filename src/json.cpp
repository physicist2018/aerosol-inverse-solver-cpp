// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "common.hpp"
#include "json_value.hpp"

namespace csolve {

namespace {

std::vector<double> numbersOf(const Json* v) {
  std::vector<double> out;
  if (!v || !v->isArray()) return out;
  for (const Json& e : v->items())
    if (e.isNumber()) out.push_back(e.asNumber());
  return out;
}

void writeIndent(std::ostringstream& o, int n) {
  for (int i = 0; i < n; ++i) o << ' ';
}

void writeNumberArray(std::ostringstream& o, const std::vector<double>& v,
                      int indent) {
  if (v.empty()) {
    o << "[]";
    return;
  }
  o << "[\n";
  for (std::size_t i = 0; i < v.size(); ++i) {
    writeIndent(o, indent + 2);
    o << jnum(v[i]);
    if (i + 1 < v.size()) o << ',';
    o << '\n';
  }
  writeIndent(o, indent);
  o << ']';
}

std::vector<double> perCm3(const std::vector<double>& v) {
  std::vector<double> out(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) out[i] = v[i] / kCm3PerM3;
  return out;
}

void writeMode(std::ostringstream& o, const CsMode& m) {
  o << "{\n";
  o << "        \"V_um3_per_cm3\": "
    << (isFinite(m.V) ? jnum(m.V / kCm3PerM3) : "null") << ",\n";
  o << "        \"rm_um\": " << jnum(m.Rm) << ",\n";
  o << "        \"sigma\": " << jnum(m.Sigma) << ",\n";
  o << "        \"ok\": " << (m.ok ? "true" : "false") << ",\n";
  o << "        \"method\": \"" << m.method << "\"\n";
  o << "      }";
}

}  // namespace

std::string jnum(double v) {
  if (!isFinite(v)) return "null";
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
  {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    if (res.ec == std::errc()) return std::string(buf, res.ptr);
  }
#endif
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.17g", v);
  return buf;
}

MeasurementInput parseJsonInput(const std::string& text,
                                const std::string& disp) {
  const Json root = Json::parse(text);
  if (!root.isObject())
    throw std::runtime_error("failed to parse input JSON " + disp +
                             ": root must be an object");

  MeasurementInput out;
  if (const Json* m = root.find("m"); m && m->isObject()) {
    if (const Json* re = m->find("real"); re && re->isNumber()) {
      out.hasMRe = true;
      out.mRe = re->asNumber();
    }
    if (const Json* im = m->find("imag"); im && im->isNumber()) {
      out.hasMIm = true;
      out.mIm = im->asNumber();
    }
  }

  auto add = [&](const Json* grp, ChKind kind) {
    if (!grp || !grp->isObject()) return;
    const std::vector<double> wl = numbersOf(grp->find("wavelengths_nm"));
    const std::vector<double> coef = numbersOf(grp->find("coefficients"));
    const std::size_t cnt = std::min(wl.size(), coef.size());
    for (std::size_t i = 0; i < cnt; ++i) {
      if (out.channels.size() >= static_cast<std::size_t>(kMaxChannels))
        throw std::runtime_error("too many channels in input data");
      Channel ch;
      ch.kind = kind;
      ch.wlUm = wl[i] * 1e-3;
      ch.refWlUm = kTableRefWlUm;
      ch.cbackScale = 1.0;
      out.channels.push_back(ch);
      out.g1.push_back(coef[i]);
    }
  };
  add(root.find("backscatter"), ChKind::Beta);
  add(root.find("extinction"), ChKind::Alpha);
  if (out.channels.empty())
    throw std::runtime_error("no channels in data");

  if (const Json* grp = root.find("depolarization"); grp && grp->isObject()) {
    const std::vector<double> wl = numbersOf(grp->find("wavelengths_nm"));
    const std::vector<double> coef = numbersOf(grp->find("coefficients"));
    const std::size_t cnt = std::min(wl.size(), coef.size());
    for (std::size_t i = 0; i < cnt; ++i) {
      out.depWl.push_back(wl[i] * 1e-3);
      out.depVal.push_back(coef[i]);
    }
  }
  return out;
}

MeasurementInput loadJsonInput(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("failed to open file: " + path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return parseJsonInput(ss.str(), path);
}

std::string measurementJsonText(const MeasurementInput& in) {
  std::ostringstream o;
  o << "{\n";
  bool first = true;
  auto comma = [&]() {
    if (!first) o << ",\n";
    first = false;
  };
  if (in.hasMRe || in.hasMIm) {
    comma();
    o << "  \"m\": {\"real\": " << jnum(in.hasMRe ? in.mRe : 0.0)
      << ", \"imag\": " << jnum(in.hasMIm ? in.mIm : 0.0) << "}";
  }
  auto group = [&](const char* key, ChKind kind) {
    std::vector<double> wl, coef;
    for (std::size_t i = 0; i < in.channels.size(); ++i) {
      if (in.channels[i].kind != kind) continue;
      wl.push_back(in.channels[i].wlUm * 1e3);
      coef.push_back(i < in.g1.size()
                         ? in.g1[i]
                         : std::numeric_limits<double>::quiet_NaN());
    }
    if (wl.empty()) return;
    comma();
    o << "  \"" << key << "\": {\"wavelengths_nm\": [";
    for (std::size_t i = 0; i < wl.size(); ++i) {
      if (i) o << ", ";
      o << jnum(wl[i]);
    }
    o << "], \"coefficients\": [";
    for (std::size_t i = 0; i < coef.size(); ++i) {
      if (i) o << ", ";
      o << jnum(coef[i]);
    }
    o << "]}";
  };
  group("backscatter", ChKind::Beta);
  group("extinction", ChKind::Alpha);
  if (!in.depWl.empty()) {
    comma();
    o << "  \"depolarization\": {\"wavelengths_nm\": [";
    for (std::size_t i = 0; i < in.depWl.size(); ++i) {
      if (i) o << ", ";
      o << jnum(in.depWl[i] * 1e3);
    }
    o << "], \"coefficients\": [";
    for (std::size_t i = 0; i < in.depVal.size(); ++i) {
      if (i) o << ", ";
      o << jnum(in.depVal[i]);
    }
    o << "]}";
  }
  o << "\n}\n";
  return o.str();
}

void writeJsonResult(const std::string& path, const Solutions& sols,
                     const Profile& p, const std::vector<Channel>& ch,
                     const std::vector<double>& g1, const std::string& nonType,
                     bool sfFixed) {
  std::ostringstream o;
  o << "{\n";
  o << "  \"model\": {\n";
  o << "    \"name\": \"" << (sols.monotone ? "monotone" : "spline") << "\",\n";
  if (sols.monotone) {
    o << "    \"bins\": " << sols.bins << ",\n";
    o << "    \"reg_order\": " << sols.regOrder << ",\n";
  }
  const int ko = normalizeKernelOrder(sols.kernelOrder);
  o << "    \"kernel_order\": " << ko << ",\n";
  o << "    \"kernel_distribution\": \"" << kernelOrderLabel(ko) << "\",\n";
  o << "    \"kernel_volume_conversion\": \""
    << kernelVolumeConversion(ko, sols.monotone) << "\"\n";
  o << "  },\n";

  o << "  \"m_avg\": {\"real\": " << jnum(p.mRe) << ", \"imag\": " << jnum(p.mIm)
    << "},\n";

  o << "  \"moments\": {\n";
  o << "    \"N_cm-3\": " << jnum(p.moments.NCm3) << ",\n";
  o << "    \"vol_mean_um3\": " << jnum(p.moments.VolMeanUm3) << ",\n";
  o << "    \"vol_conc_um3_per_cm3\": " << jnum(p.moments.VolConcUm3PerCm3)
    << ",\n";
  o << "    \"r_eff_um\": " << jnum(p.moments.REffUm) << ",\n";
  o << "    \"r_cov_min_um\": " << jnum(p.moments.RCovMinUm) << ",\n";
  o << "    \"r_cov_max_um\": " << jnum(p.moments.RCovMaxUm) << ",\n";
  o << "    \"cov_frac\": " << jnum(p.moments.CovFrac) << "\n";
  o << "  },\n";

  o << "  \"units_input\": {\"beta\": \"1/(m sr)\", \"alpha\": \"1/m\"},\n";

  o << "  \"channels\": [\n";
  for (std::size_t j = 0; j < ch.size(); ++j) {
    o << "    {\"kind\": \""
      << (ch[j].kind == ChKind::Beta ? "beta" : "alpha") << "\", \"wl_nm\": "
      << jnum(ch[j].wlUm * 1e3) << ", \"g1\": " << jnum(g1[j])
      << ", \"g_fit\": " << jnum(p.gFit[j]) << "}";
    o << (j + 1 < ch.size() ? ",\n" : "\n");
  }
  o << "  ],\n";

  o << "  \"r_um\": ";
  writeNumberArray(o, p.rGrid, 2);
  o << ",\n  \"n_avg\": ";
  writeNumberArray(o, perCm3(p.nAvg), 2);
  o << ",\n  \"n_low\": ";
  writeNumberArray(o, perCm3(p.nLow), 2);
  o << ",\n  \"n_high\": ";
  writeNumberArray(o, perCm3(p.nHigh), 2);
  o << ",\n  \"v_cum_um3_per_cm3\": ";
  writeNumberArray(o, perCm3(p.vCum), 2);
  o << ",\n  \"n_avg_raw\": ";
  writeNumberArray(o, perCm3(p.nAvgRaw), 2);
  o << ",\n";

  o << "  \"best_solutions\": [\n";
  for (int t = 0; t < sols.n; ++t) {
    const Solution& s = sols.sol[static_cast<std::size_t>(t)];
    o << "    {\"rank\": " << t + 1 << ", \"m_real\": " << jnum(s.mRe)
      << ", \"m_imag\": " << jnum(s.mIm) << ", \"degree\": " << s.degree
      << ", \"bins\": " << s.bins << ", \"r0\": " << jnum(s.r0)
      << ", \"r1\": " << jnum(s.r1) << ", \"gamma\": " << jnum(s.gamma)
      << ", \"err\": " << jnum(s.err) << ", ";
    const std::vector<double> vals = sols.monotone ? perCm3(s.C) : s.C;
    o << (sols.monotone ? "\"v_bins\": " : "\"C\": ");
    writeNumberArray(o, vals, 4);
    o << "}";
    o << (t + 1 < sols.n ? ",\n" : "\n");
  }
  o << "  ],\n";

  o << "  \"modes\": {\n";
  o << "    \"fine\": ";
  writeMode(o, p.modes.fine);
  o << ",\n    \"coarse\": ";
  writeMode(o, p.modes.coarse);
  o << ",\n    \"overall\": ";
  writeMode(o, p.modes.overall);
  o << "\n  },\n";

  o << "  \"depolarization\": {\"wl_nm\": ";
  {
    std::vector<double> wlNm(p.deltaLwl.size());
    for (std::size_t i = 0; i < p.deltaLwl.size(); ++i)
      wlNm[i] = p.deltaLwl[i] * 1e3;
    std::ostringstream tmp;
    writeNumberArray(tmp, wlNm, 0);
    o << tmp.str();
  }
  o << ", \"delta_l_percent\": ";
  {
    std::ostringstream tmp;
    writeNumberArray(tmp, p.deltaL, 0);
    o << tmp.str();
  }
  o << "}";

  if (p.sfracMix) {
    o << ",\n  \"sphere_fraction\": {\n";
    o << "    \"nonsphere_type\": \"" << nonType << "\",\n";
    o << "    \"fixed\": " << (sfFixed ? "true" : "false") << ",\n";
    o << "    \"concentration_mean\": " << jnum(p.sfracNum) << ",\n";
    o << "    \"concentration_low\": " << jnum(p.sfracNumLow) << ",\n";
    o << "    \"concentration_high\": " << jnum(p.sfracNumHigh) << ",\n";
    o << "    \"volume_mean\": " << jnum(p.sfracVol) << ",\n";
    o << "    \"volume_low\": " << jnum(p.sfracVolLow) << ",\n";
    o << "    \"volume_high\": " << jnum(p.sfracVolHigh) << "\n";
    o << "  }";
  }

  if (p.spectra) {
    const Spectra& sp = *p.spectra;
    o << ",\n  \"spectra\": {\n    \"wl_nm\": ";
    {
      std::ostringstream tmp;
      writeNumberArray(tmp, sp.wlNm, 0);
      o << tmp.str();
    }
    auto curves = [&](const char* name, const std::optional<SpectrumSet>& s,
                      bool last) {
      o << ",\n    \"" << name << "\": {";
      const std::vector<double> empty;
      o << "\"mean\": ";
      {
        std::ostringstream t;
        writeNumberArray(t, s ? s->mean : empty, 0);
        o << t.str();
      }
      o << ", \"low\": ";
      {
        std::ostringstream t;
        writeNumberArray(t, s ? s->low : empty, 0);
        o << t.str();
      }
      o << ", \"high\": ";
      {
        std::ostringstream t;
        writeNumberArray(t, s ? s->high : empty, 0);
        o << t.str();
      }
      o << "}";
      (void)last;
    };
    curves("alpha", sp.alpha, false);
    curves("beta", sp.beta, false);
    curves("lidar_ratio", sp.lidar, false);
    curves("depolarization", sp.delta, true);

    auto points = [&](const char* name, const std::optional<SpectrumSet>& s,
                      bool last) {
      o << "\n      \"" << name << "\": [";
      if (s) {
        for (std::size_t i = 0; i < s->meas.size(); ++i) {
          if (i) o << ", ";
          o << "{\"wl_nm\": " << jnum(s->meas[i].wlNm)
            << ", \"value\": " << jnum(s->meas[i].value) << "}";
        }
      }
      o << "]";
      if (!last) o << ",";
    };
    o << ",\n    \"measured\": {";
    points("alpha", sp.alpha, false);
    points("beta", sp.beta, false);
    points("lidar_ratio", sp.lidar, false);
    points("depolarization", sp.delta, true);
    o << "\n    }\n  }";
  }

  o << "\n}\n";

  std::ofstream out(path, std::ios::binary);
  if (!out) throw std::runtime_error("failed to open file for writing: " + path);
  out << o.str();
}

}  // namespace csolve
