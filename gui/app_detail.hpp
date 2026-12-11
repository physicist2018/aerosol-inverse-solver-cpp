// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// UI helpers shared by the App translation units (app.cpp / app_views.cpp /
// app_actions.cpp). They live in app.cpp and are declared here.

#include <string>

#include "batch.hpp"
#include "types.hpp"

namespace gui {

const char* stageName(csolve::Stage s);
std::string readTextFile(const std::string& path);
void writeTextFile(const std::string& path, const std::string& text);
int typeIndex(const std::string& type);
std::string batchColumnName(const csolve::BatchChannel& ch);
bool pathField(const char* label, std::string* value, const char* id);
void menuItemHint(bool available, const char* hint, const char* disabledHint);

}  // namespace gui
