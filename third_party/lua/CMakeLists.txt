# SPDX-License-Identifier: AGPL-3.0-only
# Lua, from its release file. The target `lua_library` gives the library.

include(${PROJECT_SOURCE_DIR}/cmake/download.cmake)
set(version 5.4.8)
openpcomm_download(
  https://www.lua.org/ftp/lua-${version}.tar.gz
  4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae archive)
set(source "${CMAKE_CURRENT_BINARY_DIR}/lua-${version}")
if(NOT EXISTS "${source}/src/lua.h")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
endif()

# Scripts do not get the libraries for files, programs and modules.
file(GLOB sources "${source}/src/*.c")
list(FILTER sources EXCLUDE REGEX "/(lua|luac|linit|liolib|loslib|loadlib|ldblib)\\.c$")
# As C++, Lua uses exceptions for its errors. Thus, the destructors of our
# objects operate after an error.
set_source_files_properties(${sources} PROPERTIES LANGUAGE CXX)
add_library(lua_library STATIC EXCLUDE_FROM_ALL ${sources})
target_include_directories(lua_library SYSTEM PUBLIC "${source}/src")
target_compile_options(lua_library PRIVATE -ffunction-sections -fdata-sections -w)
# The sort function does not need the clock, and the small C library has none.
target_compile_options(lua_library PRIVATE "-Dl_randomizePivot()=0u")
