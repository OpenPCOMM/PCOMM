# SPDX-License-Identifier: AGPL-3.0-only
# script: the objects for scripts, and the Lua language. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(script STATIC ${sources})
target_include_directories(script PUBLIC include)
target_link_libraries(script PUBLIC api PRIVATE lua_library openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(script_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp
    ${PROJECT_SOURCE_DIR}/core/tests/host_script.cpp ${PROJECT_SOURCE_DIR}/api/tests/api_host.cpp)
  target_link_libraries(script_tests PRIVATE script openpcomm_options)
  target_include_directories(script_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests
    ${PROJECT_SOURCE_DIR}/api/tests)
  # The tests compare the objects with the file for the type library.
  target_compile_definitions(script_tests PRIVATE
    OPENPCOMM_IDL="${PROJECT_SOURCE_DIR}/app/res/automation.idl")
  add_test(NAME script_tests COMMAND script_tests)

  add_executable(script-idl tools/script_idl.cpp)
  target_link_libraries(script-idl PRIVATE script openpcomm_options)
endif()
