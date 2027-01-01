# SPDX-License-Identifier: AGPL-3.0-only
# dos: the full-screen program for DOS. The library dos_ui has no DOS
# functions, thus its tests run on the host.

file(GLOB ui_sources CONFIGURE_DEPENDS ui/*.cpp)
add_library(dos_ui STATIC ${ui_sources})
target_include_directories(dos_ui PUBLIC ui)
target_link_libraries(dos_ui PUBLIC link core PRIVATE openpcomm_options)

if(OPENPCOMM_DOS)
  file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
  add_executable(openpcom ${sources})
  target_link_libraries(openpcom PRIVATE dos_ui openpcomm_options)
elseif(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(dos_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(dos_tests PRIVATE dos_ui openpcomm_options)
  target_include_directories(dos_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME dos_tests COMMAND dos_tests)
endif()
