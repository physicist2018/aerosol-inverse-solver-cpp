cmake_minimum_required(VERSION 3.20)

project(csolve VERSION 1.1.19 LANGUAGES CXX)

if(WIN32)
  # Needed so .rc icon resources can be compiled into the GUI/WebView exes.
  enable_language(RC)
endif()
if(APPLE)
  # webview_macos.mm provides the minimal App/Edit/Window menu.
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Version reported by `csolve --version`. Bump PROJECT_VERSION above; CI may
# override it with -DCSOLVE_VERSION_OVERRIDE=<version> (e.g. from the git tag).
set(CSOLVE_VERSION_OVERRIDE "" CACHE STRING
    "Override version string reported by csolve --version")
set(CSOLVE_VERSION_STRING "${PROJECT_VERSION}")
if(CSOLVE_VERSION_OVERRIDE)
  set(CSOLVE_VERSION_STRING "${CSOLVE_VERSION_OVERRIDE}")
endif()

option(CSOLVE_BUILD_TESTS "Build csolve tests" ON)
option(CSOLVE_FETCH_EIGEN "Download Eigen if it is not installed" ON)
option(CSOLVE_EMBED_BASES "Embed built-in tables into the binary" ON)
option(CSOLVE_BUILD_GUI "Build the Dear ImGui desktop application" OFF)
option(CSOLVE_BUILD_WEBUI "Build the browser UI (csolve-web)" OFF)
option(CSOLVE_BUILD_WASM "Build the browser-only WASM bridge (Emscripten)" OFF)

# Emscripten defaults to -fignore-exceptions (csolve throws/catches), and
# pthreads (gui::Job, Session poller, parallelFor) need -pthread. Applies to
# every target of the WASM build.
if(EMSCRIPTEN AND CSOLVE_BUILD_WASM)
  add_compile_options(-pthread -fexceptions)
  add_link_options(-pthread -fexceptions)
endif()

# Native WebView front-end (WKWebView / WebView2 / WebKitGTK). It reuses the
# web server library, so it is only meaningful together with the webui target.
if(APPLE OR WIN32)
  set(_csolve_webview_default ON)
else()
  set(_csolve_webview_default OFF)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(_csolve_webkit2 QUIET webkit2gtk-4.1)
    if(_csolve_webkit2_FOUND)
      set(_csolve_webview_default ON)
    endif()
  endif()
endif()
option(CSOLVE_BUILD_WEBVIEW "Build the native WebView front-end"
       ${_csolve_webview_default})

include(cmake/CsolveAppIcons.cmake)

# --- compiler warnings (shared by all first-party targets) ---------------
# An INTERFACE target keeps the flags in one place; every first-party target
# links it so the CLI, tests, the embed tool and the GUI are checked alike.
add_library(csolve_warnings INTERFACE)
if(MSVC)
  target_compile_options(csolve_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(csolve_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# --- Eigen ---------------------------------------------------------------
find_package(Eigen3 3.3 QUIET NO_MODULE)
if(NOT Eigen3_FOUND)
  if(NOT CSOLVE_FETCH_EIGEN)
    message(FATAL_ERROR "Eigen3 not found. Install it or enable CSOLVE_FETCH_EIGEN")
  endif()
  include(FetchContent)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  FetchContent_Declare(
    eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
    URL_HASH SHA256=8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72
    SOURCE_SUBDIR cmake/do-not-configure
  )
  FetchContent_MakeAvailable(eigen)
  add_library(Eigen3::Eigen INTERFACE IMPORTED)
  set_target_properties(Eigen3::Eigen PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${eigen_SOURCE_DIR}")
endif()

# --- threads -------------------------------------------------------------
find_package(Threads REQUIRED)

# --- embedded tables -----------------------------------------------------
set(CSOLVE_EMBED_SRC)
if(CSOLVE_EMBED_BASES)
  add_executable(csolve_embed_gen tools/embed_tables.cpp)
  target_include_directories(csolve_embed_gen PRIVATE src)
  target_link_libraries(csolve_embed_gen PRIVATE csolve_warnings)
  if(EMSCRIPTEN)
    # The embed tool runs at build time under node; NODERAWFS gives it the
    # real filesystem instead of MEMFS (the tool reads bases/ and writes the
    # generated source).
    target_link_options(csolve_embed_gen PRIVATE -sNODERAWFS=1)
  endif()

  file(GLOB _csolve_base_sets LIST_DIRECTORIES true CONFIGURE_DEPENDS
       "${CMAKE_CURRENT_SOURCE_DIR}/bases/*")
  set(CSOLVE_BASE_TABLES)
  foreach(_set IN LISTS _csolve_base_sets)
    if(IS_DIRECTORY "${_set}/average")
      file(GLOB _tables CONFIGURE_DEPENDS "${_set}/average/*/data.txt")
      list(APPEND CSOLVE_BASE_TABLES ${_tables})
    endif()
  endforeach()

  set(CSOLVE_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
  set(CSOLVE_EMBED_CPP "${CSOLVE_GEN_DIR}/embedded_bases.cpp")
  file(MAKE_DIRECTORY "${CSOLVE_GEN_DIR}")
  add_custom_command(
    OUTPUT "${CSOLVE_EMBED_CPP}"
    COMMAND csolve_embed_gen --root "${CMAKE_CURRENT_SOURCE_DIR}/bases"
                             --out "${CSOLVE_EMBED_CPP}"
    DEPENDS csolve_embed_gen ${CSOLVE_BASE_TABLES}
    COMMENT "Embedding built-in cross-section tables"
    VERBATIM)
  set(CSOLVE_EMBED_SRC "${CSOLVE_EMBED_CPP}")
endif()

# --- precompiled header --------------------------------------------------
# Stable system / third-party headers shared by the first-party targets. Only
# the standard library and Eigen live in the PCH; project and platform headers
# stay per translation unit (see src/pch.hpp).
set(CSOLVE_PCH_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.hpp")

# --- core library --------------------------------------------------------
# Pure computation: numeric primitives, the domain math and the compute entry
# points. No filesystem, JSON parsing, file writers or rendering here - those
# live in csolve_data / csolve_render below.
add_library(csolve_core
  src/common.cpp
  src/spline.cpp
  src/linalg.cpp
  src/basis.cpp
  src/monotone.cpp
  src/tables.cpp
  src/kernels.cpp
  src/design.cpp
  src/inverse.cpp
  src/ensemble.cpp
  src/smoothing.cpp
  src/stats.cpp
  src/depol.cpp
  src/spectra.cpp
  src/mixture.cpp
  src/prepare.cpp
  src/batch_thin.cpp
  src/batch_lidar.cpp
  src/batch_metrics.cpp
  src/profile.cpp
  src/args.cpp
  src/console.cpp
  src/service.cpp
)
# PUBLIC include: only the stable public surface under include/csolve/.
# Internal sources in src/ are PRIVATE so any cross-layer include would fail
# at compile time (csolve_layers ctest enforces the same rule on the source).
target_include_directories(csolve_core PUBLIC include)
target_include_directories(csolve_core PRIVATE src)
target_link_libraries(csolve_core PUBLIC Eigen3::Eigen Threads::Threads)
target_compile_features(csolve_core PUBLIC cxx_std_23)
target_link_libraries(csolve_core PRIVATE csolve_warnings)
target_precompile_headers(csolve_core PRIVATE "${CSOLVE_PCH_HEADER}")

# --- data layer ----------------------------------------------------------
# Everything that reads or writes structured data: cross-section table
# repositories (files + embedded blob), the measurement/result JSON and the
# batch file formats.
add_library(csolve_data STATIC
  src/tables_source.cpp
  src/embedded.cpp
  ${CSOLVE_EMBED_SRC}
  src/json_value.cpp
  src/json.cpp
  src/batch_io.cpp
  src/batch_write.cpp
)
target_include_directories(csolve_data PUBLIC include)
target_include_directories(csolve_data PRIVATE src)
target_link_libraries(csolve_data PUBLIC csolve_core)
if(NOT CSOLVE_EMBED_BASES)
  target_compile_definitions(csolve_data PRIVATE CSOLVE_NO_EMBEDDED_TABLES)
endif()
target_link_libraries(csolve_data PRIVATE csolve_warnings)
target_precompile_headers(csolve_data PRIVATE "${CSOLVE_PCH_HEADER}")

# --- render layer --------------------------------------------------------
# SVG plot rendering plus the console/.docx/.odt report builders. Depends on
# the model in csolve_core, never on csolve_data.
add_library(csolve_render STATIC
  src/plot.cpp
  src/plot_internal.cpp
  src/report.cpp
  src/report_doc.cpp
  src/batch_report.cpp
)
target_include_directories(csolve_render PUBLIC include)
target_include_directories(csolve_render PRIVATE src)
# Vendored, header-only Signalsmith plot (0BSD). SYSTEM keeps its warnings
# out of the project's -Wall -Wextra -Wpedantic build.
target_include_directories(csolve_render SYSTEM PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
target_link_libraries(csolve_render PUBLIC csolve_core)
target_link_libraries(csolve_render PRIVATE csolve_warnings)
target_precompile_headers(csolve_render PRIVATE "${CSOLVE_PCH_HEADER}")

# --- shared application layer --------------------------------------------
# Framework-agnostic orchestration used by every front-end (CLI adapters, the
# desktop Dear ImGui app and the browser/WebView clients): the background run
# controller, platform paths, settings persistence, the run/export policy
# helpers, the memory probe and the shared stage captions. None of these pull
# in ImGui, httplib or any windowing dependency, so headless targets can link
# them too.
add_library(csolve_app STATIC
  app/batch_run.cpp
  app/run_controller.cpp
  app/platform_paths.cpp
  app/policy.cpp
  app/export_service.cpp
  app/stage_name.cpp
  app/workspace_json.cpp
  app/view_models.cpp
  gui/settings.cpp
)
# PUBLIC: the shared orchestration headers under include/csolve/app/ and the
# local app/ directory. PRIVATE: src/ (the core/data/render implementation
# files front-ends must not reach) and gui/ (only needed so gui/settings.cpp
# can see gui/settings.hpp; front-ends must not include gui/).
target_include_directories(csolve_app PUBLIC include app)
target_include_directories(csolve_app PRIVATE src gui)
target_link_libraries(csolve_app PUBLIC csolve_core csolve_data csolve_render)
if(WIN32)
  # GetProcessMemoryInfo lives in Psapi (app/process_memory.hpp).
  target_link_libraries(csolve_app PUBLIC psapi)
endif()
target_link_libraries(csolve_app PRIVATE csolve_warnings)
target_precompile_headers(csolve_app PRIVATE "${CSOLVE_PCH_HEADER}")

# Compatibility alias for the previous target name.
add_library(csolve_applib ALIAS csolve_app)

# --- optional unity build (big compile-time win) -------------------------
# Merging csolve_core's translation units into batches lets the compiler
# instantiate the shared Eigen/STL templates once per batch instead of once per
# file. On an 8-core machine this is ~3x faster wall-clock and ~4x less CPU for
# a clean build, at the cost of a larger peak memory footprint per batch.
# Opt-in because unity builds are sensitive to same-named internal-linkage
# symbols across TUs (the test helpers already collide, hence csolve_tests is
# deliberately left out) and the batch size trades parallelism for memory.
# Only csolve_core is merged: data/render stay per-TU so their error strings
# and small utilities keep one home.
option(CSOLVE_UNITY_BUILD "Faster builds via a CMake unity build for csolve_core" OFF)
if(CSOLVE_UNITY_BUILD)
  set_target_properties(csolve_core PROPERTIES
    UNITY_BUILD ON
    UNITY_BUILD_BATCH_SIZE 8)
endif()

# --- CLI adapter ---------------------------------------------------------
# Command-line parsing (parseArgs/usageText), the run command and the process
# entry point. Everything CLI-specific lives here so the solver core stays
# free of the option parser; the GUI/Web/WASM targets never link this.
add_library(csolve_cli STATIC
  cli/cli_args.cpp
  cli/run.cpp
)
target_include_directories(csolve_cli PRIVATE cli)
# csolve_app supplies the shared export helpers (export_service.hpp); csolve_core
# comes in transitively through it.
target_link_libraries(csolve_cli PUBLIC csolve_app)
target_compile_definitions(csolve_cli PRIVATE CSOLVE_VERSION="${CSOLVE_VERSION_STRING}")
target_link_libraries(csolve_cli PRIVATE csolve_warnings)
target_precompile_headers(csolve_cli PRIVATE "${CSOLVE_PCH_HEADER}")

# --- binary --------------------------------------------------------------
add_executable(csolve cli/main.cpp)
set_target_properties(csolve PROPERTIES
  OUTPUT_NAME "aerosol-inverse-solver-cpp")
target_link_libraries(csolve PRIVATE csolve_cli csolve_warnings)
# No PCH here: the binary has a single translation unit (main.cpp), so building
# a per-target PCH costs more than it saves. csolve_cli already compiles one.

# --- tests ---------------------------------------------------------------
if(CSOLVE_BUILD_TESTS)
  enable_testing()
  add_executable(csolve_tests
    tests/test_main.cpp
    tests/test_numeric.cpp
    tests/test_pipeline.cpp
    tests/test_accuracy.cpp
    tests/test_ensemble.cpp
    tests/test_report.cpp
    tests/test_report_text.cpp
    tests/test_plot_internal.cpp
    tests/test_service.cpp
    tests/test_settings.cpp
    tests/test_workspace_json.cpp
    tests/test_progress.cpp
    tests/test_parallel.cpp
    tests/test_run_controller.cpp
    tests/test_view_models.cpp
  )
  target_link_libraries(csolve_tests PRIVATE csolve_core csolve_app csolve_cli csolve_warnings)
  target_include_directories(csolve_tests PRIVATE tests gui cli)
  target_compile_definitions(csolve_tests PRIVATE
    CSOLVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME csolve_tests COMMAND csolve_tests)
  target_precompile_headers(csolve_tests PRIVATE "${CSOLVE_PCH_HEADER}")

  # Layer boundary check (plan §6.3): core/data/render/app/cli/gui/webui may
  # only include headers owned by the layers they depend on.
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_FOUND)
    add_test(NAME csolve_layers
             COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_layers.py")
  endif()
endif()

# --- GUI (Dear ImGui + ImPlot) ------------------------------------------
if(CSOLVE_BUILD_GUI)
  add_subdirectory(gui)
endif()

# --- Web UI (cpp-httplib + Plotly) and WASM bridge ----------------------
if(CSOLVE_BUILD_WEBUI OR CSOLVE_BUILD_WEBVIEW OR CSOLVE_BUILD_WASM)
  add_subdirectory(webui)
endif()
