# Browser front-ends: csolve-web (HTTP server), csolve-webview (native window)
# and csolve-wasm (Emscripten bridge for a static browser page).
#
# The framework-agnostic core (Session, JSON views, API dispatcher) is built
# as csolve_webui_core and shared by all three; the HTTP server, launcher,
# selftest and embedded assets are native-only.

include(FetchContent)

option(CSOLVE_EMBED_WEBUI "Embed web UI assets into the binaries" ON)

find_package(Threads REQUIRED)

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
  if(_plotly_code EQUAL 0)
    # A partial download can still report success; the full bundle is ~4.5 MB,
    # so anything below 1 MB is a truncated file that would break Plotly.
    file(SIZE ${_webui_assets}/plotly.min.js _plotly_size)
    if(_plotly_size LESS 1000000)
      message(WARNING
        "plotly.min.js download looks truncated (${_plotly_size} bytes)")
      set(_plotly_code 1)
    endif()
  endif()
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


# --- framework-agnostic webui core (no HTTP, no assets) ------------------
add_library(csolve_webui_core STATIC
  session.cpp
  view_model.cpp
  api_dispatch.cpp
)
target_include_directories(csolve_webui_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(csolve_webui_core PUBLIC
  csolve_core csolve_app Threads::Threads)
target_link_libraries(csolve_webui_core PRIVATE csolve_warnings)
target_precompile_headers(csolve_webui_core PRIVATE "${CSOLVE_PCH_HEADER}")

# --- csolve-wasm (browser-only bridge, Emscripten only) ------------------
if(CSOLVE_BUILD_WASM)
  if(NOT EMSCRIPTEN)
    message(FATAL_ERROR
      "CSOLVE_BUILD_WASM requires the Emscripten toolchain: "
      "emcmake cmake -S . -B build-wasm -DCSOLVE_BUILD_WASM=ON ...")
  endif()
  # Browser bridge: the embind `call(method, path, query, body)` returns the
  # same JSON responses as the HTTP API (api_dispatch.cpp). The pthread pool
  # must be pre-allocated: lazy worker creation deadlocks in Chromium while
  # the runtime thread waits in Atomics.wait (see docs/wasm-spike.md).
  add_executable(csolve-wasm wasm_api.cpp)
  set_target_properties(csolve-wasm PROPERTIES OUTPUT_NAME "csolve-wasm")
  target_link_libraries(csolve-wasm PRIVATE
    csolve_webui_core csolve_app csolve_core csolve_warnings)
  target_link_options(csolve-wasm PRIVATE
    --bind
    --pre-js "${CMAKE_CURRENT_SOURCE_DIR}/wasm/persist.js"
    -lidbfs.js
    -sMODULARIZE=1
    -sEXPORT_NAME=createCsolve
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=64MB
    -sSTACK_SIZE=8MB
    -sMAXIMUM_MEMORY=2GB
    -sPTHREAD_POOL_SIZE=8
    -sPTHREAD_POOL_SIZE_STRICT=0
    "-sINCOMING_MODULE_JS_API=ENVIRONMENT,arguments,locateFile,print,printErr,onAbort,onRuntimeInitialized,mainScriptUrlOrBlob,wasmBinary,instantiateWasm,noInitialRun,noExitRuntime")

  # --- stage the static browser page --------------------------------------
  # Static files only (no server): the Vue UI as-is + the worker/bridge + the
  # wasm module. Host it anywhere; coi-serviceworker.js adds COOP/COEP on
  # static hosts such as GitHub Pages.
  set(_wasm_www "${CMAKE_CURRENT_BINARY_DIR}/www")
  set(_wasm_stage_assets)
  foreach(_a plotly.min.js vue.esm-browser.prod.js)
    if(EXISTS "${_webui_assets}/${_a}")
      list(APPEND _wasm_stage_assets "${_webui_assets}/${_a}")
    endif()
  endforeach()
  set(_wasm_stage_asset_cmds)
  foreach(_a IN LISTS _wasm_stage_assets)
    get_filename_component(_n "${_a}" NAME)
    list(APPEND _wasm_stage_asset_cmds
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_a}" "${_wasm_www}/${_n}")
  endforeach()
  add_custom_target(csolve-wasm-web ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_wasm_www}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/vue" "${_wasm_www}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/index.html" "${_wasm_www}/index.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/bridge.js" "${_wasm_www}/wasm-bridge.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/worker.js" "${_wasm_www}/wasm-worker.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/coi-serviceworker.js" "${_wasm_www}/coi-serviceworker.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/favicon.ico" "${_wasm_www}/favicon.ico"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/wasm/diag.js" "${_wasm_www}/diag.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:csolve-wasm>" "${_wasm_www}/csolve-wasm.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE_DIR:csolve-wasm>/csolve-wasm.wasm" "${_wasm_www}/csolve-wasm.wasm"
    ${_wasm_stage_asset_cmds}
    DEPENDS csolve-wasm
    COMMENT "Staging the WASM browser page (${_wasm_www})")
endif()

# --- native front-ends ---------------------------------------------------
if(CSOLVE_BUILD_WEBUI OR CSOLVE_BUILD_WEBVIEW)

  set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(httplib)

  add_library(csolve_webui_lib STATIC
    server.cpp
    launcher.cpp
    selftest.cpp
    webui_assets.cpp
  )
  target_include_directories(csolve_webui_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(csolve_webui_lib PUBLIC
    csolve_webui_core httplib::httplib Threads::Threads)
  target_link_libraries(csolve_webui_lib PRIVATE csolve_warnings)
  target_precompile_headers(csolve_webui_lib PRIVATE "${CSOLVE_PCH_HEADER}")

  if(WIN32)
    target_link_libraries(csolve_webui_lib PUBLIC ws2_32)
  endif()

  # --- embed assets into the binaries -------------------------------------
  if(CSOLVE_EMBED_WEBUI)
    add_executable(csolve_embed_webui ${CMAKE_CURRENT_SOURCE_DIR}/../tools/embed_webui.cpp)
    target_link_libraries(csolve_embed_webui PRIVATE csolve_warnings)

    file(GLOB_RECURSE _webui_vue_src CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/vue/*")

    set(_webui_embed_extra)
    set(_webui_embed_deps)
    if(EXISTS ${_webui_assets}/plotly.min.js)
      list(APPEND _webui_embed_extra
           --extra plotly.min.js=${_webui_assets}/plotly.min.js)
      list(APPEND _webui_embed_deps ${_webui_assets}/plotly.min.js)
    endif()
    if(EXISTS ${_webui_assets}/vue.esm-browser.prod.js)
      list(APPEND _webui_embed_extra
           --extra vue.esm-browser.prod.js=${_webui_assets}/vue.esm-browser.prod.js)
      list(APPEND _webui_embed_deps ${_webui_assets}/vue.esm-browser.prod.js)
    endif()

    set(_webui_data_hpp
        "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_webui_data.hpp")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
    add_custom_command(
      OUTPUT "${_webui_data_hpp}"
      COMMAND csolve_embed_webui
              --root "${CMAKE_CURRENT_SOURCE_DIR}/vue"
              --out "${_webui_data_hpp}"
              ${_webui_embed_extra}
      DEPENDS csolve_embed_webui ${_webui_vue_src} ${_webui_embed_deps}
      COMMENT "Embedding web UI assets"
      VERBATIM)

    target_include_directories(csolve_webui_lib
      PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_definitions(csolve_webui_lib PRIVATE CSOLVE_EMBED_WEBUI=1)
    set_source_files_properties(webui_assets.cpp PROPERTIES
      OBJECT_DEPENDS "${_webui_data_hpp}")
    add_dependencies(csolve_webui_lib csolve_embed_webui)
  endif()

  # --- assets next to the executable / inside the bundle ------------------
  # An always-run target so edits to the web sources are re-copied on every
  # build without a C++ recompile. The Vue 3 ESM client (no bundler) is the
  # only web UI shipped.
  function(csolve_stage_webui_assets name out_dir)
    set(_vue_dir "${out_dir}/webui-vue")
    set(_asset_extra)
    if(EXISTS ${_webui_assets}/plotly.min.js)
      list(APPEND _asset_extra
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
      COMMAND ${CMAKE_COMMAND} -E make_directory ${_vue_dir}
      COMMAND ${CMAKE_COMMAND} -E copy_directory
              ${CMAKE_CURRENT_SOURCE_DIR}/vue ${_vue_dir}
      ${_asset_extra}
      COMMENT "Copying Vue web UI assets (${name})")
  endfunction()

  # --- csolve-web (browser server) ---------------------------------------
  if(CSOLVE_BUILD_WEBUI)
    add_executable(csolve-web main_web.cpp)
    set_target_properties(csolve-web PROPERTIES
      OUTPUT_NAME "aerosol-inverse-solver-cpp-web")
    target_link_libraries(csolve-web PRIVATE
      csolve_webui_lib csolve_app csolve_core csolve_warnings)

    if(NOT CSOLVE_EMBED_WEBUI)
      csolve_stage_webui_assets(csolve_web_assets "$<TARGET_FILE_DIR:csolve-web>")
      add_dependencies(csolve-web csolve_web_assets)
    endif()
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
        webview_macos.mm
        native_dialog_macos.mm)
    elseif(WIN32)
      add_executable(csolve-webview WIN32
        webview_main.cpp
        webview_glue.cpp
        native_dialog_windows.cpp)
    else()
      add_executable(csolve-webview
        webview_main.cpp
        webview_glue.cpp
        native_dialog_linux.cpp)
    endif()
    set_target_properties(csolve-webview PROPERTIES
      OUTPUT_NAME "aerosol-inverse-solver-cpp-webview")
    # webview 0.12.0's header instantiates std::unique_ptr<incomplete>, which
    # libc++ rejects in C++23 mode. Compile only the glue TU as C++20.
    set_source_files_properties(webview_glue.cpp PROPERTIES COMPILE_FLAGS
      "$<$<CXX_COMPILER_ID:MSVC>:/std:c++20>$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-std=c++20>")
    target_link_libraries(csolve-webview PRIVATE
      csolve_webui_lib csolve_app csolve_core csolve_warnings webview::core)
    if(APPLE)
      find_library(CSOLVE_COCOA_FRAMEWORK Cocoa REQUIRED)
      find_library(CSOLVE_UNIFORMTYPE_FRAMEWORK UniformTypeIdentifiers REQUIRED)
      target_link_libraries(csolve-webview PRIVATE
        ${CSOLVE_COCOA_FRAMEWORK} ${CSOLVE_UNIFORMTYPE_FRAMEWORK})
    endif()

    if(APPLE)
      csolve_configure_macos_bundle(csolve-webview
        BUNDLE_NAME "Aerosol Inverse Solver WebView"
        BUNDLE_IDENTIFIER "ru.dvo.aerosol-inverse-solver-cpp.webview"
        ICON_FILE "${CSOLVE_ICONS_DIR}/macos/csolve-webview.icns")
    endif()

    if(NOT CSOLVE_EMBED_WEBUI)
      if(APPLE)
        csolve_stage_webui_assets(csolve_webview_assets
          "$<TARGET_BUNDLE_CONTENT_DIR:csolve-webview>/Resources")
      else()
        csolve_stage_webui_assets(csolve_webview_assets
          "$<TARGET_FILE_DIR:csolve-webview>")
      endif()
    endif()

    if(WIN32)
      target_link_libraries(csolve-webview PRIVATE comdlg32)
      csolve_configure_windows_icon(csolve-webview
        "${CSOLVE_ICONS_DIR}/windows/csolve-webview.ico")
    endif()

    if(UNIX AND NOT APPLE)
      csolve_install_linux_icons(csolve-webview
        "aerosol-inverse-solver-cpp-webview")
    endif()

    if(NOT CSOLVE_EMBED_WEBUI)
      add_dependencies(csolve-webview csolve_webview_assets)
    endif()
  endif()

endif()
