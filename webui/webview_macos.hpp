// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace webui {

// Installs a minimal macOS menu bar (App/Edit/Window) for the WKWebView
// window. Without an Edit menu, Cmd+C/V/A do not reach the web content.
void installMacMenu();

}  // namespace webui
