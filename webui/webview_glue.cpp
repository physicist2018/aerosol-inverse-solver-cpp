// SPDX-License-Identifier: GPL-3.0-or-later
//
// Isolates <webview/webview.h> in a translation unit compiled as C++20.
// webview 0.12.0's header instantiates std::unique_ptr<incomplete> in a way
// that libc++ rejects in C++23 mode; the rest of csolve stays on C++23.

#include "webview_glue.hpp"

#include <cstdio>
#include <string>

#include <webview/webview.h>

#if defined(__linux__)
// <webview/webview.h> pulls in GTK/X11 headers on Linux, whose Xlib macros
// (Success, Status, None, ...) collide with Eigen, which json_value.hpp
// includes below. Drop them before the project headers are parsed.
#undef Success
#undef Status
#undef None
#undef Bool
#undef CursorShape
#undef Expose
#undef KeyPress
#undef KeyRelease
#undef FocusIn
#undef FocusOut
#undef FontChange
#endif

#include "json_value.hpp"
#include "native_dialog.hpp"

#if defined(__APPLE__)
#include "webview_macos.hpp"
#endif

namespace webview_glue {

namespace {

std::string argString(const std::string& request, std::size_t index) {
  try {
    const webui::Json args = webui::Json::parse(request);
    const auto& items = args.items();
    return index < items.size() ? items[index].asString() : std::string();
  } catch (...) {
    return {};
  }
}

}  // namespace

int run(const char* url, const char* error_html) {
  try {
    webview::webview w(false, nullptr);
    w.set_title("Aerosol Inverse Solver — WebView");
    w.set_size(1440, 900, WEBVIEW_HINT_NONE);
    w.set_size(1024, 700, WEBVIEW_HINT_MIN);

    // Native file dialogs for the Vue client. Synchronous bindings run on the
    // UI thread, so the platform modal dialog can be shown directly.
    w.bind("csolve_open_batch", [](const std::string&) -> std::string {
      return webui::openFileDialog(webui::FileKind::Batch).value_or("");
    });
    w.bind("csolve_open_measurement", [](const std::string&) -> std::string {
      return webui::openFileDialog(webui::FileKind::Measurement).value_or("");
    });
    w.bind("csolve_save_batch", [](const std::string& request) -> std::string {
      const std::string name = argString(request, 0);
      const std::string text = argString(request, 1);
      return webui::saveTextDialog(webui::FileKind::Batch,
                                   name.empty() ? "profile.txt" : name,
                                   text)
          .value_or("");
    });
    w.bind("csolve_save_measurement",
           [](const std::string& request) -> std::string {
             const std::string name = argString(request, 0);
             const std::string text = argString(request, 1);
             return webui::saveTextDialog(webui::FileKind::Measurement,
                                          name.empty() ? "measurements.json" : name,
                                          text)
                 .value_or("");
           });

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
