# Browser front-end (csolve-web). Header-only cpp-httplib + Plotly. Kept
# separate from the desktop GUI so it needs no OpenGL/X11/windowing stack.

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
)
target_include_directories(csolve_webui_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(csolve_webui_lib PUBLIC
  csolve_core csolve_applib httplib::httplib Threads::Threads)
target_link_libraries(csolve_webui_lib PRIVATE csolve_warnings)
target_precompile_headers(csolve_webui_lib PRIVATE "${CSOLVE_PCH_HEADER}")

if(WIN32)
  target_link_libraries(csolve_webui_lib PUBLIC ws2_32)
endif()

add_executable(csolve-web main_web.cpp)
set_target_properties(csolve-web PROPERTIES
  OUTPUT_NAME "aerosol-inverse-solver-cpp-web")
target_link_libraries(csolve-web PRIVATE
  csolve_webui_lib csolve_applib csolve_core csolve_warnings)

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

# --- assets next to the binary ------------------------------------------
# An always-run target so edits to the web sources are re-copied on every
# build without a C++ recompile. Two independent UIs are shipped:
#   webui/       - vanilla legacy
#   webui-vue/   - Vue 3 ESM (no bundler)
set(_webui_dir $<TARGET_FILE_DIR:csolve-web>/webui)
set(_vue_dir $<TARGET_FILE_DIR:csolve-web>/webui-vue)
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
add_custom_target(csolve_webui_assets ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory ${_webui_dir}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${_vue_dir}
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/static ${_webui_dir}
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/vue ${_vue_dir}
  ${_asset_extra}
  COMMENT "Copying web UI assets (legacy + vue)")
add_dependencies(csolve-web csolve_webui_assets)
