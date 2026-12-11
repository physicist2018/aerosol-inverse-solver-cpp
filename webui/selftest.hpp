// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace webui {

// Headless check of the Session/model code path (no HTTP server).
int runSessionSelfTest();

// Headless check of the HTTP server: binds a free port, queries /api/healthz
// and /api/state, then shuts the server down.
int runServerSelfTest();

}  // namespace webui
