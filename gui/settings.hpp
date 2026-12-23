// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>

#include "args.hpp"
#include "json.hpp"
#include "platform_paths.hpp"

namespace gui {

// Persistent GUI state. Solver options, mode and paths are enough to restore
// the form; the measurement editor is saved as a small channel list.
struct GuiSettings {
  csolve::Args args;
  csolve::MeasurementInput input;
  bool demo = true;
  bool batchMode = false;
  bool batchReport = false;
  bool batchReportOdt = false;
  std::string jsonPath;
  std::string batchPath;
  bool distLogY = false;
  bool coefLogY = true;
  bool showBest = true;
  bool showCond = true;
  bool logAutoScroll = true;
  int maxBest = 20;
  int selectedSolution = 0;
  int selectedAlt = 0;
  int selectedM = 0;
};

// Per-user configuration directory: see csolve::app::configDir()
// (app/platform_paths.hpp). `imguiIniPath` is the GUI-only layout file.
std::string imguiIniPath();

bool loadSettings(GuiSettings& settings, std::string* error = nullptr);
bool saveSettings(const GuiSettings& settings, std::string* error = nullptr);

}  // namespace gui
