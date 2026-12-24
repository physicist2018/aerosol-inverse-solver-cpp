// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <cmath>
#include <limits>
#include <string>

#include "test_util.hpp"
#include "csolve/app/workspace_json.hpp"

using namespace csolve;
using csolve::app::WorkspaceState;

TEST(WorkspaceJsonArgsRoundTrip) {
  WorkspaceState s;
  Args& a = s.args;
  a.data = "/tmp/измерения.json";
  a.tables = "/tmp/tables dir";
  a.type = "sphere+agglomerate";
  a.tableExtrapolate = true;
  a.tableRefWl = 6.5;
  a.tableCback = CbackConv::Pi4;
  a.method = Method::Spline;
  a.degree = 2;
  a.nBasis = 9;
  a.vBins = 3;
  a.regOrder = 1;
  a.solver = SolveBackend::ColPivQR;
  a.r0Min = 0.01;
  a.r0Max = 0.42;
  a.nr0 = 4;
  a.r1Min = 0.2;
  a.r1Max = 2.7;
  a.nr1 = 5;
  a.minRatio = 3.5;
  a.best = 42.0;
  a.gammaMin = -3.0;
  a.gammaMax = 4.0;
  a.ngamma = 17;
  a.gammaSelect = GammaSelect::CV;
  a.gammaRel = 0.25;
  a.nonneg = false;
  a.noZeroBoundary = true;
  a.noSmooth = true;
  a.smoothLam = 1e-3;
  a.rSplit = 0.25;
  a.modes = ModesKind::Fit;
  a.absolute = true;
  a.dxMax = 0.2;
  a.nrOut = 33;
  a.quadOrder = 16;
  a.logSpan = 0.05;
  a.kernelOrder = 5;
  a.jobs = 3;
  a.hasMReal = true;
  a.hasMImag = true;
  a.mReal = 1.53;
  a.mImag = -0.021;
  a.nMIm = 13;
  a.mImStep = 2.0;
  a.noise = 0.012;
  a.seed = 77;
  a.outDir = "/tmp/out dir";
  a.out = "res.csv";
  a.json = "res.json";
  a.report = "rep.txt";
  a.plotFormat = "svg";
  a.plotFontSize = 14.5;
  a.plotBestLimit = 3;
  a.noPlot = true;
  a.spectra = false;
  a.spectrumPoints = 21;
  a.spectrumWlMin = 300.0;
  a.spectrumWlMax = 1100.0;
  a.depolRatioCons = false;
  a.depolRatioExplicit = true;
  a.depolRatioW = 0.05;
  a.depolRatioMode = DepolMode::Rank;
  a.batch = "/tmp/batch.txt";
  a.batchOutDir = "/tmp/batch out";
  a.batchThin = 25.0;
  a.lidarRatioCons = true;
  a.lidarRatioW = 0.75;
  a.lidarRatioIter = 9;
  a.sphereFrac = 0.42;
  a.sphereFracSet = true;
  a.sfracMin = 0.1;
  a.sfracMax = 0.9;
  a.nSfrac = 5;

  const Json doc = csolve::app::workspaceToJson(s);
  WorkspaceState t;
  csolve::app::applyWorkspaceJson(doc, t);

  const Args& b = t.args;
  CHECK(b.data == a.data);
  CHECK(b.tables == a.tables);
  CHECK(b.type == a.type);
  CHECK(b.tableExtrapolate == a.tableExtrapolate);
  CHECK_CLOSE("tableRefWl", b.tableRefWl, a.tableRefWl, 0.0);
  CHECK(b.tableCback == a.tableCback);
  CHECK(b.method == a.method);
  CHECK(b.degree == a.degree);
  CHECK(b.nBasis == a.nBasis);
  CHECK(b.vBins == a.vBins);
  CHECK(b.regOrder == a.regOrder);
  CHECK(b.solver == a.solver);
  CHECK_CLOSE("r0Min", b.r0Min, a.r0Min, 0.0);
  CHECK_CLOSE("r0Max", b.r0Max, a.r0Max, 0.0);
  CHECK(b.nr0 == a.nr0);
  CHECK_CLOSE("r1Min", b.r1Min, a.r1Min, 0.0);
  CHECK_CLOSE("r1Max", b.r1Max, a.r1Max, 0.0);
  CHECK(b.nr1 == a.nr1);
  CHECK_CLOSE("minRatio", b.minRatio, a.minRatio, 0.0);
  CHECK_CLOSE("best", b.best, a.best, 0.0);
  CHECK_CLOSE("gammaMin", b.gammaMin, a.gammaMin, 0.0);
  CHECK_CLOSE("gammaMax", b.gammaMax, a.gammaMax, 0.0);
  CHECK(b.ngamma == a.ngamma);
  CHECK(b.gammaSelect == a.gammaSelect);
  CHECK_CLOSE("gammaRel", b.gammaRel, a.gammaRel, 0.0);
  CHECK(b.nonneg == a.nonneg);
  CHECK(b.noZeroBoundary == a.noZeroBoundary);
  CHECK(b.noSmooth == a.noSmooth);
  CHECK_CLOSE("smoothLam", b.smoothLam, a.smoothLam, 0.0);
  CHECK_CLOSE("rSplit", b.rSplit, a.rSplit, 0.0);
  CHECK(b.modes == a.modes);
  CHECK(b.absolute == a.absolute);
  CHECK_CLOSE("dxMax", b.dxMax, a.dxMax, 0.0);
  CHECK(b.nrOut == a.nrOut);
  CHECK(b.quadOrder == a.quadOrder);
  CHECK_CLOSE("logSpan", b.logSpan, a.logSpan, 0.0);
  CHECK(b.kernelOrder == a.kernelOrder);
  CHECK(b.jobs == a.jobs);
  CHECK(b.hasMReal == a.hasMReal);
  CHECK(b.hasMImag == a.hasMImag);
  CHECK_CLOSE("mReal", b.mReal, a.mReal, 0.0);
  CHECK_CLOSE("mImag", b.mImag, a.mImag, 0.0);
  CHECK(b.nMIm == a.nMIm);
  CHECK_CLOSE("mImStep", b.mImStep, a.mImStep, 0.0);
  CHECK_CLOSE("noise", b.noise, a.noise, 0.0);
  CHECK(b.seed == a.seed);
  CHECK(b.outDir == a.outDir);
  CHECK(b.out == a.out);
  CHECK(b.json == a.json);
  CHECK(b.report == a.report);
  CHECK(b.plotFormat == a.plotFormat);
  CHECK_CLOSE("plotFontSize", b.plotFontSize, a.plotFontSize, 0.0);
  CHECK(b.plotBestLimit == a.plotBestLimit);
  CHECK(b.noPlot == a.noPlot);
  CHECK(b.spectra == a.spectra);
  CHECK(b.spectrumPoints == a.spectrumPoints);
  CHECK_CLOSE("spectrumWlMin", b.spectrumWlMin, a.spectrumWlMin, 0.0);
  CHECK_CLOSE("spectrumWlMax", b.spectrumWlMax, a.spectrumWlMax, 0.0);
  CHECK(b.depolRatioCons == a.depolRatioCons);
  CHECK(b.depolRatioExplicit == a.depolRatioExplicit);
  CHECK_CLOSE("depolRatioW", b.depolRatioW, a.depolRatioW, 0.0);
  CHECK(b.depolRatioMode == a.depolRatioMode);
  CHECK(b.batch == a.batch);
  CHECK(b.batchOutDir == a.batchOutDir);
  CHECK_CLOSE("batchThin", b.batchThin, a.batchThin, 0.0);
  CHECK(b.lidarRatioCons == a.lidarRatioCons);
  CHECK_CLOSE("lidarRatioW", b.lidarRatioW, a.lidarRatioW, 0.0);
  CHECK(b.lidarRatioIter == a.lidarRatioIter);
  CHECK_CLOSE("sphereFrac", b.sphereFrac, a.sphereFrac, 0.0);
  CHECK(b.sphereFracSet == a.sphereFracSet);
  CHECK_CLOSE("sfracMin", b.sfracMin, a.sfracMin, 0.0);
  CHECK_CLOSE("sfracMax", b.sfracMax, a.sfracMax, 0.0);
  CHECK(b.nSfrac == a.nSfrac);
}

TEST(WorkspaceJsonNaNAndFlags) {
  // NaN sphereFrac survives as JSON null with its "set" marker (the GUI
  // SettingsRoundTrip contract on the shared serializer).
  WorkspaceState s;
  s.args.sphereFrac = std::numeric_limits<double>::quiet_NaN();
  s.args.sphereFracSet = true;
  s.demo = false;
  s.batchMode = true;
  s.batchReport = true;
  s.batchReportOdt = false;
  s.jsonPath = "/tmp/j.json";
  s.batchPath = "/tmp/b.txt";
  s.jsonRaw = true;
  s.batchRaw = false;
  s.batchLoaded = true;
  s.batchDirty = true;
  s.status = "x";
  s.error = "y";
  s.distLogY = true;
  s.coefLogY = false;
  s.showBest = false;
  s.showCond = false;
  s.logAutoScroll = false;
  s.maxBest = 7;
  s.selectedSolution = 3;
  s.selectedAlt = 2;
  s.selectedM = 1;

  WorkspaceState t;
  csolve::app::applyWorkspaceJson(csolve::app::workspaceToJson(s), t);

  CHECK(t.args.sphereFracSet);
  CHECK(std::isnan(t.args.sphereFrac));
  CHECK(!t.demo);
  CHECK(t.batchMode);
  CHECK(t.batchReport);
  CHECK(!t.batchReportOdt);
  CHECK(t.jsonPath == s.jsonPath);
  CHECK(t.batchPath == s.batchPath);
  CHECK(t.jsonRaw);
  CHECK(!t.batchRaw);
  CHECK(t.batchLoaded);
  // batchDirty/status/error are transient: serialized for the API snapshot,
  // never restored onto another state.
  CHECK(!t.batchDirty);
  CHECK(t.status.empty());
  CHECK(t.error.empty());
  CHECK(t.distLogY);
  CHECK(!t.coefLogY);
  CHECK(!t.showBest);
  CHECK(!t.showCond);
  CHECK(!t.logAutoScroll);
  CHECK(t.maxBest == 7);
  CHECK(t.selectedSolution == 3);
  CHECK(t.selectedAlt == 2);
  CHECK(t.selectedM == 1);
}

TEST(WorkspaceJsonTextAndErrors) {
  WorkspaceState s;
  s.args.jobs = 2;
  const std::string text = csolve::app::workspaceJsonText(s);
  WorkspaceState t;
  std::string error;
  CHECK(csolve::app::parseWorkspaceJsonText(text, t, &error));
  CHECK(error.empty());
  CHECK(t.args.jobs == 2);

  CHECK(!csolve::app::parseWorkspaceJsonText("{ not json", t, &error));
  CHECK(!error.empty());
  CHECK(!csolve::app::parseWorkspaceJsonText("[]", t, &error));
  CHECK(!error.empty());
}

TEST(WorkspaceLegacyMigration) {
  WorkspaceState s;
  csolve::app::applyWorkspaceLegacySettings("version=1\ntable_cback4pi=1\n", s);
  CHECK(s.args.tableCback == CbackConv::Pi4);

  csolve::app::applyWorkspaceLegacySettings("version=1\ntable_cback4pi=0\n", s);
  CHECK(s.args.tableCback == CbackConv::Auto);

  csolve::app::applyWorkspaceLegacySettings(
      "version=1\ntable_cback4pi=1\ntable_cback=1\n", s);
  CHECK(s.args.tableCback == CbackConv::DSigma);

  csolve::app::applyWorkspaceLegacySettings("version=1\n", s);
  CHECK(s.args.tableCback == CbackConv::DSigma);  // incoming default survives

  csolve::app::applyWorkspaceLegacySettings(
      "version=1\n"
      "input_channels=2\n"
      "input_channel_0=0,0.355,3e-4\n"
      "input_channel_1=1,0.532,1.25e-4\n"
      "input_dep=1\n"
      "input_dep_0=0.532,18.3\n"
      "max_best=7\n"
      "selected_solution=3\n",
      s);
  CHECK(s.input.channels.size() == 2);
  CHECK(s.input.g1.size() == 2);
  CHECK(s.input.channels[0].kind == ChKind::Alpha);
  CHECK(s.input.channels[1].kind == ChKind::Beta);
  CHECK_CLOSE("wl 0", s.input.channels[0].wlUm, 0.355, 0.0);
  CHECK_CLOSE("wl 1", s.input.channels[1].wlUm, 0.532, 0.0);
  CHECK_CLOSE("g1 0", s.input.g1[0], 3e-4, 0.0);
  CHECK_CLOSE("g1 1", s.input.g1[1], 1.25e-4, 0.0);
  CHECK(s.input.depWl.size() == 1 && s.input.depVal.size() == 1);
  CHECK_CLOSE("dep wl", s.input.depWl[0], 0.532, 0.0);
  CHECK_CLOSE("dep val", s.input.depVal[0], 18.3, 0.0);
  CHECK(s.maxBest == 7);
  CHECK(s.selectedSolution == 3);
}

TEST(WorkspaceJsonMeasurementBatchRoundTrip) {
  MeasurementInput in;
  Channel a;
  a.kind = ChKind::Beta;
  a.wlUm = 0.532;
  Channel b;
  b.kind = ChKind::Alpha;
  b.wlUm = 0.355;
  in.channels = {a, b};
  in.g1 = {1.25e-4, 3.0e-4};
  in.hasMRe = true;
  in.mRe = 1.45;
  in.hasMIm = true;
  in.mIm = -0.005;
  in.depWl = {0.532};
  in.depVal = {18.3};

  const MeasurementInput in2 =
      csolve::app::measurementFromJson(csolve::app::measurementToJson(in));
  CHECK(in2.channels.size() == 2);
  CHECK(in2.channels[0].kind == ChKind::Beta);
  CHECK(in2.channels[1].kind == ChKind::Alpha);
  CHECK_CLOSE("m wl 0", in2.channels[0].wlUm, 0.532, 0.0);
  CHECK_CLOSE("m wl 1", in2.channels[1].wlUm, 0.355, 0.0);
  CHECK_CLOSE("g1 0", in2.g1[0], 1.25e-4, 0.0);
  CHECK_CLOSE("g1 1", in2.g1[1], 3.0e-4, 0.0);
  CHECK(in2.hasMRe && in2.hasMIm);
  CHECK_CLOSE("m re", in2.mRe, 1.45, 0.0);
  CHECK_CLOSE("m im", in2.mIm, -0.005, 0.0);
  CHECK(in2.depWl.size() == 1 && in2.depVal.size() == 1);
  CHECK_CLOSE("dep wl", in2.depWl[0], 0.532, 0.0);
  CHECK_CLOSE("dep val", in2.depVal[0], 18.3, 0.0);

  BatchInput bat;
  BatchChannel c0;
  c0.kind = ChKind::Beta;
  c0.wlUm = 0.532;
  c0.name = "b532";
  BatchChannel c1;
  c1.kind = ChKind::Alpha;
  c1.wlUm = 0.355;
  bat.ch = {c0, c1};
  bat.alt = {0.0, 1.0};
  bat.data = {1.0, 2.0, 3.0, 4.0};
  bat.depWl = {0.532};
  bat.dep = {18.3, 18.4};
  bat.nAlt = 2;
  bat.nch = 2;
  bat.ndep = 1;

  const BatchInput bat2 =
      csolve::app::batchFromJson(csolve::app::batchToJson(bat));
  CHECK(bat2.ch.size() == 2);
  CHECK(bat2.ch[0].kind == ChKind::Beta);
  CHECK(bat2.ch[0].name == "b532");
  CHECK(bat2.ch[1].kind == ChKind::Alpha);
  CHECK(bat2.alt.size() == 2);
  CHECK(bat2.data.size() == 4);
  CHECK_CLOSE("b d0", bat2.data[0], 1.0, 0.0);
  CHECK_CLOSE("b d3", bat2.data[3], 4.0, 0.0);
  CHECK(bat2.depWl.size() == 1 && bat2.dep.size() == 2);
  CHECK_CLOSE("b dep0", bat2.dep[0], 18.3, 0.0);
  CHECK(bat2.nAlt == 2 && bat2.nch == 2 && bat2.ndep == 1);
}

TEST(WorkspaceJsonPatchClearsMImStep) {
  // WebUI patches arrive as small JSON objects; an explicit JSON null for
  // mImStep must clear the field (rather than silently retaining the
  // previous value, which would surface as a spurious 'mutually exclusive'
  // failure with --nmim). A missing key, on the other hand, must NOT
  // touch the existing value -- otherwise workspaces predating
  // --nmim/--mim-step would lose state on partial reloads.
  csolve::Args a;
  a.nMIm = 0;
  a.mImStep = std::numeric_limits<double>::quiet_NaN();
  a.r0Min = 0.05;  // anchor some other field
  csolve::app::applyArgs(Json::parse("{\"r0Min\":0.07}"), a);
  CHECK(std::isnan(a.mImStep));      // missing key -> no change
  CHECK_CLOSE("r0Min untouched", a.r0Min, 0.07, 0.0);

  csolve::app::applyArgs(Json::parse("{\"mImStep\":2.0}"), a);
  CHECK_CLOSE("mImStep set", a.mImStep, 2.0, 0.0);

  // Explicit null clears mImStep back to NaN; nMIm must NOT be carried in
  // because it is absent from the patch.
  csolve::app::applyArgs(Json::parse("{\"mImStep\":null}"), a);
  CHECK(std::isnan(a.mImStep));
  CHECK(a.nMIm == 0);  // missing key -> no change

  // Non-finite numeric tokens (Infinity / NaN via JSON) also clear, so
  // a misbehaving client cannot wedge the server.
  csolve::app::applyArgs(Json::parse("{\"mImStep\":1e9999}"), a);
  CHECK(std::isnan(a.mImStep));
}