# SPDX-License-Identifier: AGPL-3.0-only
# app: the Windows program. It uses MFC from clang-retro.

if(NOT EXISTS "${OPENPCOMM_MFC_DIR}/include/afxwin.h")
  message(FATAL_ERROR "MFC is not in OPENPCOMM_MFC_DIR (${OPENPCOMM_MFC_DIR}). "
    "Run tools/setup-windows.sh. Refer to docs/building.md.")
endif()

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_executable(openpcomm WIN32 ${sources} res/openpcomm.rc)
target_link_libraries(openpcomm PRIVATE core link tls script openpcomm_options ole32 oleaut32 uuid winspool)
target_include_directories(openpcomm PRIVATE src)
# SYSTEM hides the warnings of the MFC headers.
target_include_directories(openpcomm SYSTEM PRIVATE "${OPENPCOMM_MFC_DIR}/include")
# The resource compiler does not read the configuration file of the target,
# so it needs the directory of windows.h. That directory also has a small
# afxres.h. CMake puts these flags after the directory of MFC.
string(APPEND CMAKE_RC_FLAGS " -I${CLANG_RETRO_SYSROOT}/include")
target_link_directories(openpcomm PRIVATE "${OPENPCOMM_MFC_DIR}/lib")
target_compile_options(openpcomm PRIVATE
  # MFC calls functions such as GetSafeHwnd on null pointers.
  "$<$<COMPILE_LANGUAGE:CXX>:-fno-delete-null-pointer-checks;-Wno-unused-parameter>")
target_link_options(openpcomm PRIVATE $<$<CONFIG:MinSizeRel,Release>:-s>)

# The 64-bit program uses Unicode. The 32-bit program uses ANSI functions,
# because Windows 95 does not have most of the Unicode functions.
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_compile_definitions(openpcomm PRIVATE UNICODE _UNICODE)
endif()
