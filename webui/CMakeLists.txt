# Browser front-end (csolve-web) and native WebView front-end (csolve-webview).
# Header-only cpp-httplib + Plotly; the WebView window is provided by the
# cross-platform webview library (WKWebView / WebView2 / WebKitGTK).

include(FetchContent)

find_package(Threads REQUIRED)

set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.18.3
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(httplib)

add_library(csolve_webui_lib STATIC
  session.cpp
  view_model.cpp
  state_json.cpp
  server.cpp
  launcher.cpp
  selftest.cpp
)
target_include_directories(csolve_webui_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(csolve_webui_lib PUBLIC
  csolve_core csolve_applib httplib::httplib Threads::Threads)
target_link_libraries(csolve_webui_lib PRIVATE csolve_warnings)
target_precompile_headers(csolve_webui_lib PRIVATE "${CSOLVE_PCH_HEADER}")

if(WIN32)
  target_link_libraries(csolve_webui_lib PUBLIC ws2_32)
endif()

# --- vendored JS runtimes (optional, for offline use) -------------------
option(CSOLVE_FETCH_PLOTLY "Download plotly.min.js for the web UI" ON)
option(CSOLVE_FETCH_VUE "Download vue.esm-browser.prod.js for the Vue UI" ON)
set(_webui_assets ${CMAKE_CURRENT_BINARY_DIR}/static)
file(MAKE_DIRECTORY ${_webui_assets})

if(CSOLVE_FETCH_PLOTLY AND NOT EXISTS ${_webui_assets}/plotly.min.js)
  file(DOWNLOAD https://cdn.plot.ly/plotly-2.35.2.min.js
       ${_webui_assets}/plotly.min.js
       TLS_VERIFY ON STATUS _plotly_status)
  list(GET _plotly_status 0 _plotly_code)
  if(NOT _plotly_code EQUAL 0)
    message(WARNING
      "plotly.min.js download failed; the web UI will fall back to the CDN")
    file(REMOVE ${_webui_assets}/plotly.min.js)
  endif()
endif()

if(CSOLVE_FETCH_VUE AND NOT EXISTS ${_webui_assets}/vue.esm-browser.prod.js)
  file(DOWNLOAD https://unpkg.com/vue@3.5.13/dist/vue.esm-browser.prod.js
       ${_webui_assets}/vue.esm-browser.prod.js
       TLS_VERIFY ON STATUS _vue_status)
  list(GET _vue_status 0 _vue_code)
  if(NOT _vue_code EQUAL 0)
    message(WARNING
      "vue.esm-browser.prod.js download failed; the Vue UI will not run "
      "(place the file in webui/vue/ to use it offline)")
    file(REMOVE ${_webui_assets}/vue.esm-browser.prod.js)
  endif()
endif()

# --- assets next to the executable / inside the bundle ------------------
# An always-run target so edits to the web sources are re-copied on every
# build without a C++ recompile. Two independent UIs are shipped:
#   webui/       - vanilla legacy
#   webui-vue/   - Vue 3 ESM (no bundler)
function(csolve_stage_webui_assets name out_dir)
  set(_webui_dir "${out_dir}/webui")
  set(_vue_dir "${out_dir}/webui-vue")
  set(_asset_extra)
  if(EXISTS ${_webui_assets}/plotly.min.js)
    list(APPEND _asset_extra
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              ${_webui_assets}/plotly.min.js ${_webui_dir}/plotly.min.js
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              ${_webui_assets}/plotly.min.js ${_vue_dir}/plotly.min.js)
  endif()
  if(EXISTS ${_webui_assets}/vue.esm-browser.prod.js)
    list(APPEND _asset_extra
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              ${_webui_assets}/vue.esm-browser.prod.js
              ${_vue_dir}/vue.esm-browser.prod.js)
  endif()
  add_custom_target(${name} ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_webui_dir}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_vue_dir}
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/static ${_webui_dir}
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/vue ${_vue_dir}
    ${_asset_extra}
    COMMENT "Copying web UI assets (${name})")
endfunction()

# --- csolve-web (browser server) ---------------------------------------
if(CSOLVE_BUILD_WEBUI)
  add_executable(csolve-web main_web.cpp)
  set_target_properties(csolve-web PROPERTIES
    OUTPUT_NAME "aerosol-inverse-solver-cpp-web")
  target_link_libraries(csolve-web PRIVATE
    csolve_webui_lib csolve_applib csolve_core csolve_warnings)

  csolve_stage_webui_assets(csolve_web_assets "$<TARGET_FILE_DIR:csolve-web>")
  add_dependencies(csolve-web csolve_web_assets)
endif()

# --- csolve-webview (native window) ------------------------------------
if(CSOLVE_BUILD_WEBVIEW)
  set(WEBVIEW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_INSTALL_TARGETS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_ENABLE_PACKAGING OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_ENABLE_CHECKS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    webview
    GIT_REPOSITORY https://github.com/webview/webview.git
    GIT_TAG 0.12.0
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(webview)

  if(APPLE)
    add_executable(csolve-webview MACOSX_BUNDLE
      webview_main.cpp
      webview_glue.cpp
      webview_macos.mm)
  elseif(WIN32)
    add_executable(csolve-webview WIN32 webview_main.cpp webview_glue.cpp)
  else()
    add_executable(csolve-webview webview_main.cpp webview_glue.cpp)
  endif()
  set_target_properties(csolve-webview PROPERTIES
    OUTPUT_NAME "aerosol-inverse-solver-cpp-webview")
  # webview 0.12.0's header instantiates std::unique_ptr<incomplete>, which
  # libc++ rejects in C++23 mode. Compile only the glue TU as C++20.
  set_source_files_properties(webview_glue.cpp PROPERTIES COMPILE_FLAGS
    "$<$<CXX_COMPILER_ID:MSVC>:/std:c++20>$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-std=c++20>")
  target_link_libraries(csolve-webview PRIVATE
    csolve_webui_lib csolve_applib csolve_core csolve_warnings webview::core)
  if(APPLE)
    find_library(CSOLVE_COCOA_FRAMEWORK Cocoa REQUIRED)
    target_link_libraries(csolve-webview PRIVATE ${CSOLVE_COCOA_FRAMEWORK})
  endif()

  if(APPLE)
    csolve_configure_macos_bundle(csolve-webview
      BUNDLE_NAME "Aerosol Inverse Solver WebView"
      BUNDLE_IDENTIFIER "ru.dvo.aerosol-inverse-solver-cpp.webview"
      ICON_FILE "${CSOLVE_ICONS_DIR}/macos/csolve-webview.icns")
    csolve_stage_webui_assets(csolve_webview_assets
      "$<TARGET_BUNDLE_CONTENT_DIR:csolve-webview>/Resources")
  else()
    csolve_stage_webui_assets(csolve_webview_assets
      "$<TARGET_FILE_DIR:csolve-webview>")
  endif()

  if(WIN32)
    csolve_configure_windows_icon(csolve-webview
      "${CSOLVE_ICONS_DIR}/windows/csolve-webview.ico")
  endif()

  if(UNIX AND NOT APPLE)
    csolve_install_linux_icons(csolve-webview
      "aerosol-inverse-solver-cpp-webview")
  endif()

  add_dependencies(csolve-webview csolve_webview_assets)
endif()
