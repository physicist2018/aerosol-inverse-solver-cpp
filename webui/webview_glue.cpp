// SPDX-License-Identifier: GPL-3.0-or-later
//
// Isolates <webview/webview.h> in a translation unit compiled as C++20.
// webview 0.12.0's header instantiates std::unique_ptr<incomplete> in a way
// that libc++ rejects in C++23 mode; the rest of csolve stays on C++23.

#include "webview_glue.hpp"

#include <cstdio>

#include <webview/webview.h>

#if defined(__APPLE__)
#include "webview_macos.hpp"
#endif

namespace webview_glue {

int run(const char* url, const char* error_html) {
  try {
    webview::webview w(false, nullptr);
    w.set_title("Aerosol Inverse Solver — WebView");
    w.set_size(1440, 900, WEBVIEW_HINT_NONE);
    w.set_size(1024, 700, WEBVIEW_HINT_MIN);

#if defined(__APPLE__)
    webui::installMacMenu();
#endif

    if (url != nullptr)
      w.navigate(url);
    else
      w.set_html(error_html != nullptr ? error_html : "");

    w.run();
  } catch (const webview::exception& e) {
    std::fprintf(stderr, "aerosol-inverse-solver-cpp-webview: %s\n", e.what());
    return 1;
  }
  return 0;
}

}  // namespace webview_glue
