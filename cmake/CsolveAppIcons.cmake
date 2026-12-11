# SPDX-License-Identifier: GPL-3.0-or-later
#
# Shared application-icon helpers. Only the GUI and WebView front-ends carry
# icons; the CLI and the browser-server executable stay plain binaries.
#
#   Windows: a generated .rc resource embeds the .ico into the .exe.
#   macOS:   a .icns is copied into the .app bundle's Resources directory.
#   Linux:   .desktop + PNG files are installed into the hicolor theme (ELF
#            binaries have no standard icon resource).

include_guard(GLOBAL)

set(CSOLVE_ICONS_DIR "${CMAKE_SOURCE_DIR}/icons" CACHE PATH
    "Shared application icons")

function(csolve_macos_min_version out_var)
  if(CMAKE_OSX_DEPLOYMENT_TARGET)
    set(_version "${CMAKE_OSX_DEPLOYMENT_TARGET}")
  else()
    execute_process(COMMAND sw_vers -productVersion
      OUTPUT_VARIABLE _macos_version OUTPUT_STRIP_TRAILING_WHITESPACE)
    # clang defaults the deployment target to the host major version, so match
    # that instead of claiming a newer minimum than the binary requires.
    string(REGEX MATCH "^[0-9]+" _macos_major "${_macos_version}")
    if(_macos_major)
      set(_version "${_macos_major}.0")
    else()
      set(_version "14.0")
    endif()
  endif()
  set(${out_var} "${_version}" PARENT_SCOPE)
endfunction()

function(csolve_configure_macos_bundle target)
  cmake_parse_arguments(ARG "" "BUNDLE_NAME;BUNDLE_IDENTIFIER;ICON_FILE" "" ${ARGN})
  if(NOT APPLE)
    return()
  endif()
  if(NOT ARG_BUNDLE_NAME)
    set(ARG_BUNDLE_NAME "${target}")
  endif()
  if(NOT ARG_ICON_FILE)
    message(FATAL_ERROR
      "csolve_configure_macos_bundle(${target}): ICON_FILE is required")
  endif()
  get_filename_component(_icon_name "${ARG_ICON_FILE}" NAME)

  csolve_macos_min_version(_min_version)
  # Info.plist.in substitutes this from the calling directory scope.
  set(CSOLVE_MACOS_MIN_VERSION "${_min_version}" PARENT_SCOPE)

  set_target_properties(${target} PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "${ARG_BUNDLE_NAME}"
    MACOSX_BUNDLE_GUI_IDENTIFIER "${ARG_BUNDLE_IDENTIFIER}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${CSOLVE_VERSION_STRING}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${CSOLVE_VERSION_STRING}"
    MACOSX_BUNDLE_COPYRIGHT "© 2026 Шмирко Константин Александрович"
    MACOSX_BUNDLE_ICON_FILE "${_icon_name}")

  target_sources(${target} PRIVATE "${ARG_ICON_FILE}")
  set_source_files_properties("${ARG_ICON_FILE}" PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources")

  set(CSOLVE_MACOS_CODESIGN_IDENTITY "-" CACHE STRING
      "Codesign identity for the macOS application bundles ('-' = ad-hoc, empty = skip)")
  if(NOT CSOLVE_MACOS_CODESIGN_IDENTITY STREQUAL "")
    find_program(CSOLVE_CODESIGN_EXECUTABLE codesign)
    if(CSOLVE_CODESIGN_EXECUTABLE)
      # A separate target: bundle resources may be updated without relinking
      # the executable, which would otherwise leave a stale signature.
      add_custom_target(${target}-sign ALL
        COMMAND "${CSOLVE_CODESIGN_EXECUTABLE}" --force
                --sign "${CSOLVE_MACOS_CODESIGN_IDENTITY}"
                "$<TARGET_BUNDLE_DIR:${target}>"
        DEPENDS ${target}
        COMMENT "Signing $<TARGET_BUNDLE_DIR:${target}> (${CSOLVE_MACOS_CODESIGN_IDENTITY})"
        VERBATIM)
    endif()
  endif()
endfunction()

function(csolve_configure_windows_icon target icon_file)
  if(NOT WIN32)
    return()
  endif()
  if(NOT EXISTS "${icon_file}")
    message(FATAL_ERROR
      "csolve_configure_windows_icon(${target}): ${icon_file} not found")
  endif()
  set(_rc "${CMAKE_CURRENT_BINARY_DIR}/${target}-icon.rc")
  file(WRITE "${_rc}" "1 ICON \"${icon_file}\"\n")
  target_sources(${target} PRIVATE "${_rc}")
endfunction()

function(csolve_install_linux_icons desktop_id icon_base)
  if(NOT UNIX OR APPLE)
    return()
  endif()
  set(_desktop "${CSOLVE_ICONS_DIR}/linux/${desktop_id}.desktop")
  if(EXISTS "${_desktop}")
    install(FILES "${_desktop}" DESTINATION share/applications)
  endif()
  foreach(_size IN ITEMS 16 24 32 48 64 128 256 512)
    set(_png "${CSOLVE_ICONS_DIR}/linux/hicolor/${_size}x${_size}/apps/${icon_base}.png")
    if(EXISTS "${_png}")
      install(FILES "${_png}"
        DESTINATION "share/icons/hicolor/${_size}x${_size}/apps")
    endif()
  endforeach()
endfunction()
