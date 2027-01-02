# SPDX-License-Identifier: AGPL-3.0-only
# sna: the node of an SNA network, and the links that it uses. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(sna STATIC ${sources})
target_include_directories(sna PUBLIC include)
target_link_libraries(sna PUBLIC link PRIVATE openpcomm_options ${CMAKE_DL_LIBS})

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(sna_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/host_script.cpp
    ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(sna_tests PRIVATE sna openpcomm_options)
  target_include_directories(sna_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME sna_tests COMMAND sna_tests)
endif()
