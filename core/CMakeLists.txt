# SPDX-License-Identifier: AGPL-3.0-only
# core: screens, data streams, code pages and Telnet. No Windows functions.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp src/*.c)
add_library(core STATIC ${sources})
target_include_directories(core PUBLIC include)
target_link_libraries(core PRIVATE openpcomm_options dmodem_vt)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(core_tests ${tests})
  target_link_libraries(core_tests PRIVATE core openpcomm_options)
  target_include_directories(core_tests PRIVATE tests)
  target_compile_definitions(core_tests PRIVATE
    OPENPCOMM_CMAKE_VERSION="${PROJECT_VERSION}"
    OPENPCOMM_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
    OPENPCOMM_POLICIES="${PROJECT_SOURCE_DIR}/policies"
    OPENPCOMM_PRINTERS="${PROJECT_SOURCE_DIR}/printers"
    OPENPCOMM_TRANSLATIONS="${PROJECT_SOURCE_DIR}/translations")
  add_test(NAME core_tests COMMAND core_tests)

  foreach(tool replay bench vectors5250)
    add_executable(${tool} tools/${tool}.cpp)
    target_link_libraries(${tool} PRIVATE core openpcomm_options)
  endforeach()
  target_compile_definitions(bench PRIVATE OPENPCOMM_TRANSLATIONS="${PROJECT_SOURCE_DIR}/translations")
endif()
