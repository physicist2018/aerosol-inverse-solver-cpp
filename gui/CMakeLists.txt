# Dear ImGui desktop application. Kept optional so the CLI stays dependency
# free and headless builds/tests do not need X11/OpenGL.

include(FetchContent)

find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# --- GLFW ---------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG 3.5.1
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(glfw)

# --- ImGui / ImPlot (sources only, custom targets) -----------------------
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.91.9-docking
  GIT_SHALLOW TRUE)
FetchContent_Declare(
  implot
  GIT_REPOSITORY https://github.com/epezent/implot.git
  GIT_TAG v0.16
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui implot)

add_library(csolve_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(csolve_imgui SYSTEM PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
  ${imgui_SOURCE_DIR}/misc/cpp)
target_compile_definitions(csolve_imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
target_link_libraries(csolve_imgui PUBLIC glfw OpenGL::GL Threads::Threads)

add_library(csolve_implot STATIC
  ${implot_SOURCE_DIR}/implot.cpp
  ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(csolve_implot SYSTEM PUBLIC ${implot_SOURCE_DIR})
target_link_libraries(csolve_implot PUBLIC csolve_imgui)

if(APPLE)
  target_compile_definitions(csolve_imgui PUBLIC GL_SILENCE_DEPRECATION)
endif()

# --- application ---------------------------------------------------------
add_library(csolve_gui_lib STATIC
  app.cpp
  app_views.cpp
  app_actions.cpp
  plot_views.cpp
  file_dialog.cpp
  fonts.cpp
)
target_include_directories(csolve_gui_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(csolve_gui_lib PUBLIC csolve_core csolve_applib csolve_imgui csolve_implot)
if(WIN32)
  # GetProcessMemoryInfo lives in Psapi; used by the memory indicator.
  target_link_libraries(csolve_gui_lib PUBLIC psapi)
endif()

target_link_libraries(csolve_gui_lib PRIVATE csolve_warnings)
target_precompile_headers(csolve_gui_lib PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/pch.hpp")

if(APPLE)
  add_executable(csolve-gui MACOSX_BUNDLE main_gui.cpp)
elseif(WIN32)
  add_executable(csolve-gui WIN32 main_gui.cpp)
else()
  add_executable(csolve-gui main_gui.cpp)
endif()
set_target_properties(csolve-gui PROPERTIES
  OUTPUT_NAME "aerosol-inverse-solver-cpp-gui")
target_link_libraries(csolve-gui PRIVATE csolve_gui_lib csolve_warnings)
# Reuse the GUI PCH (STL + Eigen + ImGui/ImPlot) for the executable too.
# main_gui.cpp pulls Eigen transitively (app.hpp -> args.hpp -> inverse.hpp),
# so the shared PCH pays off here as well. GLFW/OpenGL stay in the translation
# unit: they need per-platform macros (GLFW_INCLUDE_NONE, NOMINMAX,
# GL_SILENCE_DEPRECATION) defined before the include and differ by platform.
target_precompile_headers(csolve-gui PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/pch.hpp")

if(APPLE)
  set(CSOLVE_MACOS_BUNDLE_IDENTIFIER "ru.dvo.aerosol-inverse-solver-cpp" CACHE STRING
      "CFBundleIdentifier of the macOS application bundle")
  csolve_configure_macos_bundle(csolve-gui
    BUNDLE_NAME "Aerosol Inverse Solver"
    BUNDLE_IDENTIFIER "${CSOLVE_MACOS_BUNDLE_IDENTIFIER}"
    ICON_FILE "${CSOLVE_ICONS_DIR}/macos/csolve-gui.icns")
elseif(WIN32)
  csolve_configure_windows_icon(csolve-gui
    "${CSOLVE_ICONS_DIR}/windows/csolve-gui.ico")
endif()

if(UNIX AND NOT APPLE)
  csolve_install_linux_icons(csolve-gui "aerosol-inverse-solver-cpp-gui")
endif()

# Keep a font with Cyrillic/Greek glyphs next to the binary; inside a macOS
# bundle the font lives in Contents/Resources/fonts instead.
if(APPLE)
  set(CSOLVE_GUI_RESOURCE_DIR "$<TARGET_BUNDLE_CONTENT_DIR:csolve-gui>/Resources")
else()
  set(CSOLVE_GUI_RESOURCE_DIR "$<TARGET_FILE_DIR:csolve-gui>")
endif()
set(CSOLVE_GUI_FONT_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/NotoSans-Regular.ttf")
set(CSOLVE_GUI_FONT_LICENSE
    "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/LICENSE-NotoSans.txt")
if(EXISTS "${CSOLVE_GUI_FONT_FILE}")
  add_custom_command(TARGET csolve-gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            "${CSOLVE_GUI_RESOURCE_DIR}/fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CSOLVE_GUI_FONT_FILE}"
            "${CSOLVE_GUI_RESOURCE_DIR}/fonts/NotoSans-Regular.ttf"
    COMMENT "Copying bundled GUI font")
  if(EXISTS "${CSOLVE_GUI_FONT_LICENSE}")
    add_custom_command(TARGET csolve-gui POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              "${CSOLVE_GUI_FONT_LICENSE}"
              "${CSOLVE_GUI_RESOURCE_DIR}/fonts/LICENSE-NotoSans.txt"
      COMMENT "Copying bundled GUI font license")
  endif()
endif()
