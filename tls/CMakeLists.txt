# SPDX-License-Identifier: AGPL-3.0-only
# tls: secure connections. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(tls STATIC ${sources})
target_include_directories(tls PUBLIC include PRIVATE src)
target_link_libraries(tls PUBLIC link PRIVATE mbedtls_library openpcomm_options)

# Wine can run the tests and the measurement of a Windows build.
file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
add_executable(tls_tests EXCLUDE_FROM_ALL ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
target_link_libraries(tls_tests PRIVATE tls mbedtls_library openpcomm_options)
target_include_directories(tls_tests PRIVATE src ${PROJECT_SOURCE_DIR}/core/tests)
add_executable(tls_bench EXCLUDE_FROM_ALL tools/bench.cpp tests/test_host.cpp)
target_link_libraries(tls_bench PRIVATE tls mbedtls_library openpcomm_options)
target_include_directories(tls_bench PRIVATE src)
if(WIN32)
  target_link_libraries(tls_tests PRIVATE crypt32)
  target_link_libraries(tls_bench PRIVATE crypt32)
endif()
if(NOT CMAKE_CROSSCOMPILING)
  set_target_properties(tls_tests PROPERTIES EXCLUDE_FROM_ALL OFF)
  add_test(NAME tls_tests COMMAND tls_tests)
endif()
