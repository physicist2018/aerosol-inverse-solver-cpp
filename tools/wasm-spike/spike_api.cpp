// SPDX-License-Identifier: GPL-3.0-or-later
// Spike: minimal Embind bridge over csolve_core for the WASM feasibility check
// (stage 0, see docs/wasm-spike.md). Not part of the product build: the real
// bridge reuses the webui Session layer behind the same /api/... JSON API.
#include <emscripten/bind.h>

#include <algorithm>
#include <chrono>
#include <sstream>
#include <string>

#include "csolve/core/args.hpp"
#include "csolve/core/console.hpp"
#include "csolve/core/parallel.hpp"
#include "csolve/core/service.hpp"

namespace {

// Runs the built-in demo inversion (same as the CLI with no arguments) and
// returns a small JSON summary for the JS harness.
std::string runDemoImpl(int jobs) {
  csolve::Args a;
  if (jobs > 0) a.jobs = jobs;

  csolve::RunRequest req;
  req.args = a;
  req.demo = true;
  req.tables = csolve::defaultTableRepositoryFactory();

  std::ostringstream out, err;
  csolve::Console con(out, err, false);

  const auto t0 = std::chrono::steady_clock::now();
  const csolve::RunResult r = csolve::computeRun(req, con);
  const auto t1 = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

  const csolve::Moments& mm = r.profile.moments;
  const std::string logText = out.str();
  const auto logLines = std::count(logText.begin(), logText.end(), '\n');

  std::ostringstream j;
  j.precision(8);
  j << "{\"ms\":" << ms
    << ",\"jobs\":" << csolve::resolveJobs(0)
    << ",\"rEff\":" << mm.REffUm
    << ",\"vol\":" << mm.VolConcUm3PerCm3
    << ",\"n\":" << mm.NCm3
    << ",\"mRe\":" << r.profile.mRe
    << ",\"mIm\":" << r.profile.mIm
    << ",\"solutions\":" << r.sols.n
    << ",\"channels\":" << r.channels.size()
    << ",\"logLines\":" << logLines
    << "}";
  return j.str();
}

std::string runDemo() { return runDemoImpl(0); }
std::string runDemoJobs(int jobs) { return runDemoImpl(jobs); }

}  // namespace

EMSCRIPTEN_BINDINGS(csolve_spike) {
  emscripten::function("runDemo", &runDemo);
  emscripten::function("runDemoJobs", &runDemoJobs);
}
