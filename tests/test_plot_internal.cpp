// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>

#ifdef CSOLVE_PLOT_INTERNAL

#include "test_util.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "plot.hpp"

using namespace csolve;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  static int counter = 0;
  const auto stamp =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path p = fs::temp_directory_path() /
                     ("csolve_plot_int_test_" + std::to_string(stamp) + "_" +
                      std::to_string(counter++));
  fs::create_directories(p);
  return p;
}

// Every figure must be a single, non-empty SVG document.
void checkSingleSvg(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  const std::string svg = ss.str();
  CHECK(!svg.empty());
  auto count = [&](const std::string& needle) {
    std::size_t n = 0;
    for (std::size_t pos = 0;
         (pos = svg.find(needle, pos)) != std::string::npos;
         pos += needle.size())
      ++n;
    return n;
  };
  CHECK(count("<?xml") == 1);
  CHECK(count("<svg") == 1);
  CHECK(count("</svg>") == 1);
}

PlotOptions internalOptions() {
  PlotOptions po;
  po.format = "svg";
  po.backend = PlotBackend::Internal;
  return po;
}

}  // namespace

TEST(InternalProfilesStyledSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "styled.svg";
  const PlotOptions po = internalOptions();
  const std::vector<double> alt = {100.0, 200.0, 300.0, 400.0};
  const std::vector<std::vector<double>> vals = {
      {1.0, 2.0, 3.0, 4.0},
      {4.0, 3.0, 2.0, 1.0},
      {1.0, 1.5, 2.0, 2.5},
  };
  const std::vector<std::string> names = {"a", "b", "c"};
  const std::vector<bool> dashed = {false, true, false};
  CHECK(plotProfilesStyled(po, out.string(), "T", "X", 3, alt, vals, names,
                           dashed, false));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalProfilesStyledLogXSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "styled_log.svg";
  const PlotOptions po = internalOptions();
  const std::vector<double> alt = {100.0, 200.0, 300.0, 400.0};
  const std::vector<std::vector<double>> vals = {
      {0.01, 0.1, 1.0, 10.0},
      {0.02, 0.2, 2.0, 20.0},
  };
  const std::vector<std::string> names = {"small", "large"};
  CHECK(plotProfilesStyled(po, out.string(), "log", "X", 2, alt, vals, names,
                           {}, true));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalRefractiveProfileSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "refr.svg";
  const PlotOptions po = internalOptions();
  const std::vector<double> alt = {0.0, 100.0, 200.0, 300.0};
  const std::vector<double> mRe = {1.45, 1.46, 1.47, 1.48};
  const std::vector<double> mIm = {-0.001, -0.002, -0.003, -0.004};
  CHECK(plotRefractiveProfile(po, out.string(), alt, mRe, mIm));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalResultsSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "result.svg";
  const PlotOptions po = internalOptions();
  const std::vector<double> r = {0.1, 0.2, 0.4, 0.8};
  const std::vector<double> nAvg = {1.0, 2.0, 3.0, 4.0};
  const std::vector<double> nLow = {0.5, 1.0, 1.5, 2.0};
  const std::vector<double> nHigh = {1.5, 3.0, 4.0, 5.0};
  const std::vector<double> vCum = {0.0, 0.5, 1.0, 1.5};
  const std::vector<std::vector<double>> best = {
      {1.0, 2.0, 3.0, 4.0},
      {2.0, 3.0, 4.0, 5.0},
  };
  std::vector<Channel> ch(3);
  for (int i = 0; i < 3; ++i) {
    ch[static_cast<std::size_t>(i)].kind = ChKind::Beta;
    ch[static_cast<std::size_t>(i)].wlUm = (355.0 + 300.0 * i) * 1e-3;
  }
  const std::vector<double> g1 = {1e-6, 2e-6, 3e-6};
  const std::vector<double> gFit = {1.1e-6, 2.2e-6, 3.3e-6};
  CHECK(plotResults(po, out.string(), r, {}, nAvg, nAvg, nLow, nHigh, vCum,
                    best, 2, ch, g1, gFit, 1.5, 0.001));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalSpectrumPanelSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "spectrum.svg";
  const PlotOptions po = internalOptions();
  SpectrumSet s;
  s.mean = {1e-4, 2e-4, 1.5e-4};
  s.low = {5e-5, 1e-4, 5e-5};
  s.high = {2e-4, 3e-4, 2e-4};
  s.curves = {{8e-5, 1.5e-4, 9e-5}};
  s.meas = {{400.0, 1e-4}};
  s.computed = {{500.0, 2e-4}};
  SpectrumPanelRef panel;
  panel.suffix = "alpha";
  panel.title = "Alpha";
  panel.ylabel = "alpha, 1/m";
  panel.sciY = true;
  panel.set = &s;
  const std::vector<double> wl = {400.0, 500.0, 600.0};
  CHECK(plotSpectrumPanel(po, out.string(), wl, panel, 100.0));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalSpectraPanelsSvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "spectra.svg";
  const PlotOptions po = internalOptions();
  Spectra sp;
  sp.wlNm = {400.0, 500.0, 600.0};
  SpectrumSet s;
  s.mean = {1e-4, 2e-4, 1.5e-4};
  s.low = {5e-5, 1e-4, 5e-5};
  s.high = {2e-4, 3e-4, 2e-4};
  s.curves = {{8e-5, 1.5e-4, 9e-5}};
  sp.alpha = s;
  sp.beta = s;
  CHECK(plotSpectraPanels(po, out.string(), sp, 100.0));
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

TEST(InternalLabelTypographySvg) {
  const fs::path dir = makeTempDir();
  const fs::path out = dir / "typo.svg";
  const PlotOptions po = internalOptions();
  const std::vector<double> alt = {100.0, 200.0};
  const std::vector<std::vector<double>> vals = {{0.01, 0.02}, {0.02, 0.03}};
  const std::vector<std::string> names = {"sigma_{f}", "r_{mf}"};
  CHECK(plotProfilesStyled(po, out.string(), "sigma", "V, um^{3}/cm^{3}", 2,
                           alt, vals, names, {}, true));

  std::ifstream in(out, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  const std::string svg = ss.str();
  in.close();
  CHECK(svg.find("σ") != std::string::npos);
  CHECK(svg.find("µm") != std::string::npos);
  CHECK(svg.find("<tspan baseline-shift=\"sub\" font-size=\"72%\">f</tspan>") !=
        std::string::npos);
  CHECK(svg.find("<tspan baseline-shift=\"super\" font-size=\"72%\">3</tspan>") !=
        std::string::npos);
  CHECK(svg.find("_{") == std::string::npos);
  CHECK(svg.find("^{") == std::string::npos);
  // Explicit OX/OY axis frame (black style slot) and dashed grid override.
  CHECK(svg.find("svg-plot-s9") != std::string::npos);
  CHECK(svg.find("stroke-dasharray:2 2") != std::string::npos);
  // Thicker envelopes, thinner individual solutions, dotted minor grid.
  CHECK(svg.find(".svg-plot-s4{stroke-width:2.6px}") != std::string::npos);
  CHECK(svg.find(".svg-plot-s8{stroke-width:0.9px}") != std::string::npos);
  CHECK(svg.find("stroke-dasharray:0.4 2.6") != std::string::npos);
  // Vertical profile lines carry markers.
  CHECK(svg.find("<use") != std::string::npos);
  checkSingleSvg(out.string());
  fs::remove_all(dir);
}

#endif  // CSOLVE_PLOT_INTERNAL
