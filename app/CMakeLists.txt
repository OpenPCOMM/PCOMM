# SPDX-License-Identifier: AGPL-3.0-only
# app: the program with windows. It uses MFC from clang-retro.

include(${PROJECT_SOURCE_DIR}/cmake/mfc.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/translations.cmake)

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_executable(openpcomm WIN32 ${sources})
openpcomm_add_resources(openpcomm res/openpcomm.rc
  ${CMAKE_CURRENT_SOURCE_DIR}/res/resource.h ${CMAKE_CURRENT_SOURCE_DIR}/res/openpcomm.ico
  ${CMAKE_CURRENT_SOURCE_DIR}/res/toolbar.bmp)
openpcomm_add_translations(openpcomm)
openpcomm_add_help(openpcomm)
target_link_libraries(openpcomm PRIVATE core api link tls sna script modem sql ftp mfc openpcomm_options)
target_include_directories(openpcomm PRIVATE src res)
if(OPENPCOMM_SESSION_LIBRARY)
  target_link_libraries(openpcomm PRIVATE openpcomm_sessions)
  target_compile_definitions(openpcomm PRIVATE OPENPCOMM_SESSION_LIBRARY)
endif()
if(WIN32)
  # The resource compiler does not read the configuration file of the target,
  # so it needs the directory of windows.h. That directory also has a small
  # afxres.h. CMake puts these flags after the directory of MFC.
  string(APPEND CMAKE_RC_FLAGS " -I${CLANG_RETRO_SYSROOT}/include")

  # The type library of the automation objects.
  get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(OPENPCOMM_WIDL widl HINTS "${compiler_dir}" REQUIRED NO_CMAKE_FIND_ROOT_PATH)
  set(types "${CMAKE_CURRENT_BINARY_DIR}/automation.tlb")
  math(EXPR bits "${CMAKE_SIZEOF_VOID_P} * 8")
  add_custom_command(OUTPUT "${types}"
    COMMAND "${OPENPCOMM_WIDL}" --win${bits} -t -I "${CLANG_RETRO_SYSROOT}/include"
      -L "${CLANG_RETRO_SYSROOT}/lib" -o "${types}"
      "${CMAKE_CURRENT_SOURCE_DIR}/res/automation.idl"
    DEPENDS res/automation.idl VERBATIM)
  target_sources(openpcomm PRIVATE res/automation.rc "${types}")
  set_source_files_properties(res/automation.rc PROPERTIES OBJECT_DEPENDS "${types}")
  string(APPEND CMAKE_RC_FLAGS " -I${CMAKE_CURRENT_BINARY_DIR}")

  add_executable(automation_test tests/automation_test.cpp)
  target_link_libraries(automation_test PRIVATE openpcomm_options ole32 oleaut32 uuid)
  add_executable(accessibility_test tests/accessibility_test.cpp)
  target_link_libraries(accessibility_test PRIVATE openpcomm_options oleacc ole32 oleaut32 uuid)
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
