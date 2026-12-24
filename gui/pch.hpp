// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Precompiled header for the GUI library: the shared core set (STL + Eigen)
// plus the stable, version-pinned Dear ImGui / ImPlot headers. Platform
// headers (GLFW, OpenGL, <windows.h>, ...) stay in the translation units that
// actually need them.

#include "csolve/core/pch.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <implot.h>
