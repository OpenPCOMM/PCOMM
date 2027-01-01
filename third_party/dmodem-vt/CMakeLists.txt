# SPDX-License-Identifier: AGPL-3.0-only
# dmodem_vt and dmodem_xfer: the VT code and the file transfer code of
# D-Modem/gui. Refer to README.md.

add_library(dmodem_vt STATIC
  util.c vt.c vt_charsets.c vt_data.c vt_dec.c vt_edit.c vt_fonts.c
  vt_gfx.c vt_keys.c vt_machine.c vt_profiles.c vt_regis.c vt_rip.c vt_vt52.c)
set_target_properties(dmodem_vt PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(dmodem_vt SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(dmodem_vt PRIVATE -ffunction-sections -fdata-sections)
if(UNIX)
  target_link_libraries(dmodem_vt PUBLIC m)
endif()

if(NOT OPENPCOMM_DOS AND NOT EMSCRIPTEN)
  add_library(dmodem_xfer STATIC xfer.c xfer_hex.c xfer_kermit.c xfer_xy.c xfer_z.c zstd_codec.c)
  set_target_properties(dmodem_xfer PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_compile_options(dmodem_xfer PRIVATE -ffunction-sections -fdata-sections)
  target_link_libraries(dmodem_xfer PUBLIC dmodem_vt)
  if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(dmodem_xfer PUBLIC Threads::Threads)
  endif()
endif()
