# SPDX-License-Identifier: AGPL-3.0-only
# link: the connections that carry bytes to a host. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(link STATIC ${sources})
target_include_directories(link PUBLIC include)
target_link_libraries(link PUBLIC core PRIVATE openpcomm_options)
if(WIN32)
  # wsock32 is on each Windows version. ws2_32 is not on a new Windows 95.
  target_link_libraries(link PUBLIC wsock32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(link PUBLIC Threads::Threads)
endif()
if(OPENPCOMM_DOS)
  target_link_libraries(link PUBLIC socket)
endif()

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(link_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(link_tests PRIVATE link openpcomm_options)
  target_include_directories(link_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME link_tests COMMAND link_tests)
endif()
