// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace webview_glue {

// Opens the native WebView window. `url` is loaded when non-null; otherwise
// `error_html` is shown (used when the local server could not start).
// Returns 0 on a clean exit, 1 on a WebView error.
int run(const char* url, const char* error_html);

}  // namespace webview_glue
