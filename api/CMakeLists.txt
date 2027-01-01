# SPDX-License-Identifier: AGPL-3.0-only
# api: the programming interfaces for other programs. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(api STATIC ${sources})
target_include_directories(api PUBLIC include)
target_link_libraries(api PUBLIC core PRIVATE openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(api_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp
    ${PROJECT_SOURCE_DIR}/core/tests/host_script.cpp)
  target_link_libraries(api_tests PRIVATE api openpcomm_options)
  target_include_directories(api_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME api_tests COMMAND api_tests)
endif()
