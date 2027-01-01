# SPDX-License-Identifier: AGPL-3.0-only
# mfc.cmake: the targets and functions for a program that uses MFC.
#
# OPENPCOMM_MFC_DIR is the directory that tools/setup-toolchain.sh made. On
# Windows, the program uses the Windows functions of the system. On other
# systems, it uses the portable layer of clang-retro/mfc (libwinport.a).

# The portable MFC has a directory of its own below include.
set(mfc_include "${OPENPCOMM_MFC_DIR}/include")
if(NOT WIN32)
  string(APPEND mfc_include /libmfc)
endif()
if(NOT EXISTS "${mfc_include}/afxwin.h")
  message(FATAL_ERROR "MFC is not in OPENPCOMM_MFC_DIR (${OPENPCOMM_MFC_DIR}). "
    "Run tools/setup-toolchain.sh. Refer to docs/building.md.")
endif()

# 64-bit Windows and the portable layer use Unicode. 32-bit Windows uses
# ANSI functions, because Windows 95 does not have most of the Unicode ones.
add_library(mfc INTERFACE)
if(NOT WIN32 OR CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_compile_definitions(mfc INTERFACE UNICODE _UNICODE)
endif()
# MFC calls functions such as GetSafeHwnd on null pointers.
target_compile_options(mfc INTERFACE
  $<$<COMPILE_LANGUAGE:CXX>:-fno-delete-null-pointer-checks>)

if(WIN32)
  # The MFC headers name most of the libraries to link.
  target_include_directories(mfc SYSTEM INTERFACE "${mfc_include}")
  target_link_directories(mfc INTERFACE "${OPENPCOMM_MFC_DIR}/lib")
  target_link_libraries(mfc INTERFACE ole32 oleaut32 uuid winspool)
else()
  target_include_directories(mfc SYSTEM INTERFACE "${mfc_include}/winport" "${mfc_include}")
  find_package(Threads REQUIRED)
  target_link_libraries(mfc INTERFACE "${OPENPCOMM_MFC_DIR}/lib/libmfcu.a"
    "${OPENPCOMM_MFC_DIR}/lib/libwinport.a" ${CMAKE_DL_LIBS} Threads::Threads)
  if(APPLE)
    target_link_libraries(mfc INTERFACE "-framework Cocoa" "-framework OpenGL")
  endif()
endif()

# Add a resource file to a program.
#
# Parameters:
#   target  The program.
#   file    The .rc file.
#   ...     The files that the .rc file uses.
function(openpcomm_add_resources target file)
  get_filename_component(path "${file}" ABSOLUTE)
  if(WIN32)
    target_sources(${target} PRIVATE "${path}")
    return()
  endif()
  # A program of a different system has no resources. A script changes them
  # to C++.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(OPENPCOMM_RC NAMES llvm-rc llvm-rc-18 HINTS "${compiler_dir}" REQUIRED NO_CMAKE_FIND_ROOT_PATH)
  get_filename_component(name "${file}" NAME_WE)
  set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}-resources.cpp")
  set(script "${OPENPCOMM_MFC_DIR}/share/libmfc/res2cpp.py")
  add_custom_command(OUTPUT "${output}"
    COMMAND "${CMAKE_COMMAND}" -E env "CXX=${CMAKE_CXX_COMPILER}" "RC=${OPENPCOMM_RC}"
      "${Python3_EXECUTABLE}" "${script}" "${path}" -o "${output}"
    DEPENDS "${path}" "${script}" ${ARGN}
    COMMENT "Changing ${name}.rc to C++"
    VERBATIM)
  target_sources(${target} PRIVATE "${output}")
endfunction()
