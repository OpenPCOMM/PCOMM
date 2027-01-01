# SPDX-License-Identifier: AGPL-3.0-only
# ftp: a client for FTP hosts, with TLS. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(ftp STATIC ${sources})
target_include_directories(ftp PUBLIC include)
target_link_libraries(ftp PUBLIC core link tls PRIVATE openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(ftp_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(ftp_tests PRIVATE ftp openpcomm_options)
  target_include_directories(ftp_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME ftp_tests COMMAND ftp_tests)
endif()
