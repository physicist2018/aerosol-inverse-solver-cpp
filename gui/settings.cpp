// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "settings.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "csolve/app/platform_paths.hpp"
#include "csolve/app/workspace_json.hpp"

namespace gui {

namespace {

namespace fs = std::filesystem;

using csolve::app::pathToUtf8;

// Whole-file read; empty when the file is missing or unreadable (a first
// start must not fail).
std::string tryRead(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

std::string imguiIniPath() {
  return pathToUtf8(csolve::app::configDir() / "imgui.ini");
}

bool saveSettings(const GuiSettings& s, std::string* error) {
  std::error_code ec;
  fs::create_directories(csolve::app::configDir(), ec);
  if (ec) {
    if (error != nullptr)
      *error = "не удалось создать каталог настроек: " + ec.message();
    return false;
  }
  try {
    // One workspace document (JSON) shared with the web UI (plan §3.7).
    csolve::app::writeTextFile(
        pathToUtf8(csolve::app::workspaceJsonPath()),
        csolve::app::workspaceJsonText(s));
  } catch (const std::exception& e) {
    if (error != nullptr)
      *error = "не удалось сохранить файл настроек: " + std::string(e.what());
    return false;
  }
  return true;
}

bool loadSettings(GuiSettings& s, std::string* error) {
  // Preferred format: the shared JSON workspace document.
  const std::string jsonText = tryRead(csolve::app::workspaceJsonPath());
  if (!jsonText.empty()) {
    std::string parseError;
    if (csolve::app::parseWorkspaceJsonText(jsonText, s, &parseError)) {
      if (error != nullptr) error->clear();
      return true;
    }
    if (error != nullptr)
      *error = "не удалось разобрать файл настроек: " + parseError;
    return false;
  }

  // Legacy pre-JSON format: key=value settings.ini of older builds.
  const std::string legacyText = tryRead(csolve::app::settingsPath());
  if (legacyText.empty()) {
    // Nothing saved yet: keep the incoming values, report nothing.
    return false;
  }
  csolve::app::applyWorkspaceLegacySettings(legacyText, s);
  if (error != nullptr) error->clear();
  return true;
}

}  // namespace gui