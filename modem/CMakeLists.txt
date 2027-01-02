# SPDX-License-Identifier: AGPL-3.0-only
# modem: the protocols XMODEM, YMODEM, ZMODEM and Kermit for VT sessions. The
# code is that of D-Modem. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(modem STATIC ${sources})
target_include_directories(modem PUBLIC include)
target_link_libraries(modem PUBLIC core PRIVATE dmodem_xfer openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(modem_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp)
  target_link_libraries(modem_tests PRIVATE modem openpcomm_options)
  if(OPENPCOMM_SESSION_LIBRARY)
    target_link_libraries(modem_tests PRIVATE openpcomm_sessions)
    target_compile_definitions(modem_tests PRIVATE OPENPCOMM_SESSION_LIBRARY)
  endif()
  target_include_directories(modem_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  add_test(NAME modem_tests COMMAND modem_tests)
endif()
