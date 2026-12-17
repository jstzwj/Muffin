# BuildMSI.cmake — Build a Windows MSI installer using WiX Toolset
#
# Required variables:
#   DIST_DIR       - Path to the dist directory (populated by the 'dist' target)
#   WIX_COMMAND    - Path to the wix executable
#   MUFFIN_VERSION - Version string (e.g. "0.1.0")
#   SOURCE_DIR     - Project source root

if(NOT DEFINED DIST_DIR OR DIST_DIR STREQUAL "")
  message(FATAL_ERROR "DIST_DIR is required")
endif()
if(NOT DEFINED WIX_COMMAND OR WIX_COMMAND STREQUAL "")
  message(FATAL_ERROR "WIX_COMMAND is required")
endif()
if(NOT DEFINED MUFFIN_VERSION OR MUFFIN_VERSION STREQUAL "")
  message(FATAL_ERROR "MUFFIN_VERSION is required")
endif()

# MSI_ARCH selects the WiX package architecture (x64, arm64, ...). It defaults
# to x64 to preserve the historical behaviour for callers that don't pass it.
if(NOT DEFINED MSI_ARCH OR MSI_ARCH STREQUAL "")
  set(MSI_ARCH "x64")
endif()

if(NOT EXISTS "${DIST_DIR}")
  message(FATAL_ERROR "Dist directory does not exist: ${DIST_DIR}. Run the 'dist' target first.")
endif()

# WiX requires a four-part version (x.x.x.x). Pad if needed.
set(_msi_version "${MUFFIN_VERSION}")
string(REPLACE "." ";" _version_parts "${_msi_version}")
list(LENGTH _version_parts _part_count)
while(_part_count LESS 4)
  string(APPEND _msi_version ".0")
  math(EXPR _part_count "${_part_count} + 1")
endwhile()

set(MSI_OUTPUT "${CMAKE_BINARY_DIR}/Muffin-${MUFFIN_VERSION}-windows-${MSI_ARCH}.msi")

message(STATUS "Building MSI installer...")
message(STATUS "  WiX:      ${WIX_COMMAND}")
message(STATUS "  DistDir:  ${DIST_DIR}")
message(STATUS "  Arch:     ${MSI_ARCH}")
message(STATUS "  Version:  ${_msi_version}")
message(STATUS "  Output:   ${MSI_OUTPUT}")

file(GLOB icu_data_files "${DIST_DIR}/resources/icu/icudt*.dat")
list(LENGTH icu_data_files icu_data_count)
if(NOT icu_data_count EQUAL 1)
  message(FATAL_ERROR "Expected one bundled ICU .dat file in ${DIST_DIR}/resources/icu")
endif()
list(GET icu_data_files 0 icu_data_file)
get_filename_component(icu_data_name "${icu_data_file}" NAME)

# The MSI and the portable distribution must carry the same target CRT.
if(MSVC_RUNTIME_DLLS)
  string(REPLACE "|" ";" crt_files "${MSVC_RUNTIME_DLLS}")
  set(crt_names)
  foreach(crt IN LISTS crt_files)
    get_filename_component(name "${crt}" NAME)
    list(APPEND crt_names "${name}")
  endforeach()
  # Keep WiX's semicolon-separated foreach list in one command argument.
  list(JOIN crt_names "\\;" crt_values)
  set(crt_define -d "MsvcRuntimeDlls=${crt_values}")
endif()

execute_process(
  COMMAND "${WIX_COMMAND}" build
    -arch ${MSI_ARCH}
    -ext WixToolset.UI.wixext
    -d MuffinVersion=${_msi_version}
    -d DistDir=${DIST_DIR}
    -d IcuDataName=${icu_data_name}
    ${crt_define}
    -out "${MSI_OUTPUT}"
    "${SOURCE_DIR}/cmake/Muffin.wxs"
  RESULT_VARIABLE wix_result
  OUTPUT_VARIABLE wix_output
  ERROR_VARIABLE wix_error
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
)

if(wix_result)
  message(FATAL_ERROR "WiX build failed:\n${wix_output}\n${wix_error}")
endif()

message(STATUS "MSI written to ${MSI_OUTPUT}")
