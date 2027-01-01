# SPDX-License-Identifier: AGPL-3.0-only
# mbedTLS, from its release file. Refer to docs/security.md. The target
# `mbedtls_library` gives the library and its settings.

include(${PROJECT_SOURCE_DIR}/cmake/download.cmake)
set(version 4.1.2)
openpcomm_download(
  https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-${version}/mbedtls-${version}.tar.bz2
  392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126 archive)
set(source "${CMAKE_CURRENT_BINARY_DIR}/mbedtls-${version}")
if(NOT EXISTS "${source}/CMakeLists.txt")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
endif()

set(ENABLE_PROGRAMS OFF)
set(ENABLE_TESTING OFF)
set(GEN_FILES OFF)
set(MBEDTLS_FATAL_WARNINGS OFF)
set(TF_PSA_CRYPTO_FATAL_WARNINGS OFF)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON)
set(MBEDTLS_USER_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/openpcomm_tls_config.h")
set(TF_PSA_CRYPTO_USER_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/openpcomm_crypto_config.h")
# Use the values above, not the defaults of options and of cache variables.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
add_subdirectory("${source}" "${CMAKE_CURRENT_BINARY_DIR}/build" EXCLUDE_FROM_ALL SYSTEM)

add_library(mbedtls_library INTERFACE)
target_link_libraries(mbedtls_library INTERFACE mbedtls mbedx509 tfpsacrypto)
