# SPDX-License-Identifier: AGPL-3.0-only
# app: the program with windows. It uses MFC from clang-retro.

include(${PROJECT_SOURCE_DIR}/cmake/mfc.cmake)

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_executable(openpcomm WIN32 ${sources})
openpcomm_add_resources(openpcomm res/openpcomm.rc
  ${CMAKE_CURRENT_SOURCE_DIR}/res/resource.h ${CMAKE_CURRENT_SOURCE_DIR}/res/openpcomm.ico
  ${CMAKE_CURRENT_SOURCE_DIR}/res/toolbar.bmp)
target_link_libraries(openpcomm PRIVATE core api link tls script modem sql ftp mfc openpcomm_options)
target_include_directories(openpcomm PRIVATE src)
if(WIN32)
  # The resource compiler does not read the configuration file of the target,
  # so it needs the directory of windows.h. That directory also has a small
  # afxres.h. CMake puts these flags after the directory of MFC.
  string(APPEND CMAKE_RC_FLAGS " -I${CLANG_RETRO_SYSROOT}/include")
endif()
target_compile_options(openpcomm PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-parameter>)
if(CLANG_RETRO_TARGET MATCHES "^macos-classic")
  return()  # cmake/macos-classic.cmake has the rules of the linker.
endif()
target_link_options(openpcomm PRIVATE $<$<CONFIG:MinSizeRel,Release>:$<IF:$<BOOL:${APPLE}>,-Wl$<COMMA>-S$<COMMA>-x,-s>>)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # The program must start on a system that has older libraries.
  target_link_options(openpcomm PRIVATE -static-libstdc++ -static-libgcc)
endif()
