// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// One serialization for the shared workspace state (plan §3.7). Every UI
// persists/restores the same document: the webui API state (/api/state), the
// browser client's autosaved workspace.json and the desktop GUI's settings all
// go through these functions, so the option model (Args), the measurement and
// batch inputs and the run flags have exactly one mapping.

#include <string>

#include "csolve/data/json_value.hpp"
#include "csolve/app/workspace_state.hpp"

namespace csolve::app {

// ---- model <-> JSON (the web API schema; superset-safe) -----------------
Json argsToJson(const csolve::Args& a);
void applyArgs(const Json& patch, csolve::Args& a);

Json measurementToJson(const csolve::MeasurementInput& in);
csolve::MeasurementInput measurementFromJson(const Json& j);

Json batchToJson(const csolve::BatchInput& b);
csolve::BatchInput batchFromJson(const Json& j);

// ---- workspace document -------------------------------------------------
// Contains "args", "measurement", "batch", the run flags, the source paths,
// the raw-editor markers and a "ui" section with the view-only preferences.
// `includeUi=false` drops the "ui" section (the web API state has no view
// preferences; the browser keeps its own).
Json workspaceToJson(const WorkspaceState& s, bool includeUi = true);
// Applies the document on top of `s` (missing keys keep their values). The
// transient status/error texts are never applied on restore.
void applyWorkspaceJson(const Json& j, WorkspaceState& s);

std::string workspaceJsonText(const WorkspaceState& s);
// Parses a workspace document; returns false and fills `error` on parse
// failures (a corrupt file must not prevent a UI from starting).
bool parseWorkspaceJsonText(const std::string& text, WorkspaceState& s,
                            std::string* error);

// ---- legacy migration ---------------------------------------------------
// Applies the pre-JSON key=value settings written by older GUI versions
// (settings.ini), including the table_cback4pi -> table_cback migration.
void applyWorkspaceLegacySettings(const std::string& text, WorkspaceState& s);

}  // namespace csolve::app