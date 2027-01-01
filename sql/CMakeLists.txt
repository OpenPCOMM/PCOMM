# SPDX-License-Identifier: AGPL-3.0-only
# sql: SQL statements for Db2 for i with the DRDA protocol, and the files with
# tables on this computer. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(sql STATIC ${sources})
target_include_directories(sql PUBLIC include)
target_link_libraries(sql PUBLIC core link PRIVATE openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(sql_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(sql_tests PRIVATE sql openpcomm_options)
  target_include_directories(sql_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME sql_tests COMMAND sql_tests)
endif()
