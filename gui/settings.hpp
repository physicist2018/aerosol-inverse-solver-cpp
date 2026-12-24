// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Desktop settings persistence. The GUI keeps no option model of its own: it
// drives the solver through csolve::app::WorkspaceState and saves/loads it with
// the one shared serializer (app/workspace_json.*), the same document the web
// API state uses. Legacy pre-JSON settings.ini files are still read on load.

#include <string>

#include "csolve/app/workspace_state.hpp"

namespace gui {

// The GUI view of the shared workspace model. One options struct (Args) plus
// the workspace payload - see app/workspace_state.hpp.
using GuiSettings = csolve::app::WorkspaceState;

// Per-user configuration directory: see csolve::app::configDir()
// (app/platform_paths.hpp). `imguiIniPath` is the GUI-only layout file.
std::string imguiIniPath();

bool loadSettings(GuiSettings& settings, std::string* error = nullptr);
bool saveSettings(const GuiSettings& settings, std::string* error = nullptr);

}  // namespace gui