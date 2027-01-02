# SPDX-License-Identifier: AGPL-3.0-only
# web: the page and the emulator as WebAssembly. Refer to docs/web.md.

add_executable(web src/bindings.cpp src/web_link.cpp src/web_session.cpp)
target_link_libraries(web PRIVATE link openpcomm_options)
set_target_properties(web PROPERTIES
  OUTPUT_NAME openpcomm
  SUFFIX .js
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/page)
target_link_options(web PRIVATE
  -lembind
  -sMODULARIZE
  -sEXPORT_ES6
  # Node.js is for the tests.
  -sENVIRONMENT=web,node
  # The security policy of the page does not permit code from text.
  -sDYNAMIC_EXECUTION=0
  -sALLOW_MEMORY_GROWTH
  -sFILESYSTEM=0)

# Put the files of the page next to the program.
file(GLOB_RECURSE page_files CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/page page/*)
foreach(file ${page_files})
  configure_file(page/${file} ${CMAKE_BINARY_DIR}/page/${file} COPYONLY)
endforeach()
file(STRINGS VERSION OPENPCOMM_WEB_VERSION)
configure_file(page/version.js ${CMAKE_BINARY_DIR}/page/version.js @ONLY)
configure_file(${PROJECT_SOURCE_DIR}/LICENSE ${CMAKE_BINARY_DIR}/page/LICENSE.txt COPYONLY)
configure_file(${PROJECT_SOURCE_DIR}/THIRD-PARTY.md ${CMAKE_BINARY_DIR}/page/THIRD-PARTY.txt COPYONLY)
foreach(text dmodem-vt/syncterm-fonts-LGPL-2.0.txt licenses/x3270-license.txt licenses/ICU-license.txt)
  cmake_path(GET text FILENAME name)
  configure_file(${PROJECT_SOURCE_DIR}/third_party/${text} ${CMAKE_BINARY_DIR}/page/licenses/${name} COPYONLY)
endforeach()
# The licenses of the runtime libraries ask for their texts with the program.
set(runtime ${EMSCRIPTEN_ROOT_PATH})
configure_file(${runtime}/LICENSE ${CMAKE_BINARY_DIR}/page/licenses/emscripten.txt COPYONLY)
configure_file(${runtime}/system/lib/libc/musl/COPYRIGHT ${CMAKE_BINARY_DIR}/page/licenses/musl.txt COPYONLY)
configure_file(${runtime}/system/lib/libcxx/LICENSE.TXT ${CMAKE_BINARY_DIR}/page/licenses/llvm.txt COPYONLY)
