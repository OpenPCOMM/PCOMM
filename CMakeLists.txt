# SPDX-License-Identifier: AGPL-3.0-only
#
# OpenPCOMM: the top-level build file. Refer to docs/building.md.

cmake_minimum_required(VERSION 3.24)
project(OpenPCOMM VERSION 1.0.0 LANGUAGES C CXX)

option(OPENPCOMM_WERROR "Stop the build when the compiler gives a warning" OFF)
set(OPENPCOMM_MFC_DIR "" CACHE PATH
  "Directory that tools/setup-toolchain.sh made for this target (include and lib)")
set(OPENPCOMM_SESSION_LIBRARY "" CACHE PATH
  "Directory with a CMake project that has the library openpcomm_sessions. Empty for the sessions of core")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Options that every OpenPCOMM library and program uses.
add_library(openpcomm_options INTERFACE)
target_compile_options(openpcomm_options INTERFACE
  $<$<COMPILE_LANGUAGE:CXX>:-Wall>
  $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
  $<$<COMPILE_LANGUAGE:CXX>:-ffunction-sections>
  $<$<COMPILE_LANGUAGE:CXX>:-fdata-sections>
  $<$<AND:$<BOOL:${OPENPCOMM_WERROR}>,$<COMPILE_LANGUAGE:CXX>>:-Werror>)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSROOT)
  # std::stable_sort in the C++ library of Debian 12 uses a function that is
  # deprecated, and clang gives the warning for our code.
  target_compile_options(openpcomm_options INTERFACE -Wno-deprecated-declarations)
endif()
# Remove the functions that the program does not use.
target_link_options(openpcomm_options INTERFACE
  $<IF:$<BOOL:${APPLE}>,-Wl$<COMMA>-dead_strip,-Wl$<COMMA>--gc-sections>)

# CMake has no name for DOS, thus the target tells it.
string(COMPARE EQUAL "${CLANG_RETRO_TARGET}" dos32 OPENPCOMM_DOS)

enable_testing()
add_subdirectory(third_party/dmodem-vt)
add_subdirectory(core)
if(OPENPCOMM_SESSION_LIBRARY)
  add_subdirectory("${OPENPCOMM_SESSION_LIBRARY}" "${PROJECT_BINARY_DIR}/sessions")
endif()
add_subdirectory(link)
# The DOS program and the web page do not have TLS of their own, and they do
# not have scripts and threads.
if(NOT OPENPCOMM_DOS AND NOT EMSCRIPTEN)
  add_subdirectory(third_party/mbedtls)
  add_subdirectory(tls)
  add_subdirectory(third_party/lua)
  add_subdirectory(script)
  add_subdirectory(modem)
  add_subdirectory(sql)
  add_subdirectory(ftp)
  add_subdirectory(api)
  add_subdirectory(sna)
endif()
if(WIN32)
  enable_language(RC)
  add_subdirectory(app)
elseif(EMSCRIPTEN)
  add_subdirectory(web)
elseif(OPENPCOMM_MFC_DIR)
  # MFC has a portable layer for Linux and the Mac.
  add_subdirectory(app)
else()
  add_subdirectory(dos)
endif()
