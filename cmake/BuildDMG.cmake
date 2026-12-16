# BuildDMG.cmake — Create a macOS DMG disk image from the .app bundle
#
# Required variables:
#   DIST_DIR        - Path to the dist directory containing Muffin.app
#   MUFFIN_VERSION  - Version string (e.g. "0.1.0")
#   SOURCE_DIR      - Project source root containing Quick Look signing files
#   MACDEPLOYQT     - Path to macdeployqt executable
#   MACOS_DEPLOYMENT_TARGET - Minimum supported macOS (or MACOSX_DEPLOYMENT_TARGET env)
#   PYTHON_COMMAND  - Python interpreter (autodetected for older release targets)

if(NOT DEFINED DIST_DIR OR DIST_DIR STREQUAL "")
  message(FATAL_ERROR "DIST_DIR is required")
endif()
if(NOT DEFINED MUFFIN_VERSION OR MUFFIN_VERSION STREQUAL "")
  message(FATAL_ERROR "MUFFIN_VERSION is required")
endif()
if(NOT DEFINED MACDEPLOYQT OR MACDEPLOYQT STREQUAL "")
  message(FATAL_ERROR "MACDEPLOYQT is required")
endif()

set(APP_BUNDLE "${DIST_DIR}/Muffin.app")
if(NOT EXISTS "${APP_BUNDLE}")
  message(FATAL_ERROR
    "App bundle not found at ${APP_BUNDLE}. "
    "Ensure the 'dist' target was built with MACOSX_BUNDLE enabled.")
endif()

message(STATUS "Using macdeployqt: ${MACDEPLOYQT}")

# Run macdeployqt to deploy Qt frameworks into the app bundle
execute_process(
  COMMAND "${MACDEPLOYQT}" "${APP_BUNDLE}" -verbose=1 -codesign=-
  RESULT_VARIABLE mdqt_result
  OUTPUT_VARIABLE mdqt_output
  ERROR_VARIABLE mdqt_error
)
if(mdqt_result)
  message(FATAL_ERROR
    "macdeployqt failed:\n${mdqt_output}\n${mdqt_error}")
endif()
message(STATUS "macdeployqt completed successfully")

# Inspect the deployed libraries and plugins too: changing Info.plist cannot
# lower the Mach-O deployment target of an already-built dependency.
# The standalone sparse-payload diagnostic has no source tree or executable.
if(EXISTS "${APP_BUNDLE}/Contents/MacOS/Muffin")
  if(NOT EXISTS "${SOURCE_DIR}/scripts/check_macos_deployment.py")
    message(FATAL_ERROR "Missing macOS deployment checker in SOURCE_DIR: ${SOURCE_DIR}")
  endif()
  if(NOT PYTHON_COMMAND)
    find_program(PYTHON_COMMAND NAMES python3 REQUIRED)
  endif()
  if(NOT MACOS_DEPLOYMENT_TARGET)
    set(MACOS_DEPLOYMENT_TARGET "$ENV{MACOSX_DEPLOYMENT_TARGET}")
  endif()
  if(NOT MACOS_DEPLOYMENT_TARGET)
    message(FATAL_ERROR "MACOS_DEPLOYMENT_TARGET is required for compatibility verification")
  endif()
  # Keep the build-tree copies beside the executable until macdeployqt
  # has deployed their dependencies. Only trim the staged distribution.
  execute_process(
    COMMAND "${PYTHON_COMMAND}" "${SOURCE_DIR}/scripts/check_macos_deployment.py"
      "${DIST_DIR}" --minimum-os "${MACOS_DEPLOYMENT_TARGET}" --deduplicate-muffin-libs
    COMMAND_ERROR_IS_FATAL ANY
  )
endif()

# Reapply the sandbox entitlement after deployment, then seal the host last.
if(EXISTS "${APP_BUNDLE}/Contents/PlugIns/MuffinQuickLook.appex")
  set(ENTITLEMENTS "${SOURCE_DIR}/cmake/QuickLook.entitlements")
  include("${SOURCE_DIR}/cmake/SignMacQuickLook.cmake")
elseif(EXISTS "${APP_BUNDLE}/Contents/MacOS/Muffin")
  # Historical release tags without Quick Look still need the final seal.
  execute_process(COMMAND codesign --force --sign - --timestamp=none "${APP_BUNDLE}"
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND codesign --verify --deep --strict "${APP_BUNDLE}"
    COMMAND_ERROR_IS_FATAL ANY)
endif()

# Create DMG staging area
set(DMG_STAGING "${CMAKE_BINARY_DIR}/dmg-staging")
file(REMOVE_RECURSE "${DMG_STAGING}")
file(MAKE_DIRECTORY "${DMG_STAGING}")

# Copy app bundle into staging
file(COPY "${APP_BUNDLE}" DESTINATION "${DMG_STAGING}")

# Create Applications symlink for drag-to-install UX
execute_process(
  COMMAND ${CMAKE_COMMAND} -E create_symlink
    /Applications "${DMG_STAGING}/Applications"
)

# hdiutil's automatic source-folder estimate can undersize the filesystem,
# especially for sparse or compressed files. Size the volume from logical
# file lengths, allowing a block per entry, 25% headroom and 64 MiB for HFS+
# metadata. Do not follow framework aliases or the Applications symlink.
cmake_policy(SET CMP0009 NEW)
file(GLOB_RECURSE DMG_ENTRIES LIST_DIRECTORIES true "${DMG_STAGING}/*")
set(DMG_CONTENT_BYTES 0)
foreach(DMG_ENTRY IN LISTS DMG_ENTRIES)
  if(NOT IS_DIRECTORY "${DMG_ENTRY}" AND NOT IS_SYMLINK "${DMG_ENTRY}")
    file(SIZE "${DMG_ENTRY}" DMG_FILE_BYTES)
    math(EXPR DMG_CONTENT_BYTES "${DMG_CONTENT_BYTES} + ${DMG_FILE_BYTES}")
  endif()
endforeach()
list(LENGTH DMG_ENTRIES DMG_ENTRY_COUNT)
math(EXPR DMG_SIZE_KIB
  "(${DMG_CONTENT_BYTES} + ${DMG_ENTRY_COUNT} * 4096) * 5 / 4 / 1024 + 65536")
message(STATUS "DMG volume capacity: ${DMG_SIZE_KIB} KiB (${DMG_CONTENT_BYTES} content bytes)")

# Create the DMG
set(DMG_OUTPUT "${CMAKE_BINARY_DIR}/Muffin-${MUFFIN_VERSION}-macos-arm64.dmg")
execute_process(
  COMMAND hdiutil create
    -volname "Muffin"
    -srcfolder "${DMG_STAGING}"
    -fs HFS+
    -size "${DMG_SIZE_KIB}k"
    -ov
    -format UDZO
    "${DMG_OUTPUT}"
  RESULT_VARIABLE hdiutil_result
  OUTPUT_VARIABLE hdiutil_output
  ERROR_VARIABLE hdiutil_error
)
if(hdiutil_result)
  message(FATAL_ERROR
    "hdiutil failed:\n${hdiutil_output}\n${hdiutil_error}")
endif()

# Clean up staging
file(REMOVE_RECURSE "${DMG_STAGING}")

message(STATUS "DMG written to ${DMG_OUTPUT}")
