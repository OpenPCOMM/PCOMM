# SPDX-License-Identifier: AGPL-3.0-only
# api: the programming interfaces for other programs. No MFC.

file(GLOB sources CONFIGURE_DEPENDS src/*.cpp)
add_library(api STATIC ${sources})
target_include_directories(api PUBLIC include)
target_link_libraries(api PUBLIC core PRIVATE openpcomm_options)

if(NOT CMAKE_CROSSCOMPILING)
  file(GLOB tests CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(api_tests ${tests} ${PROJECT_SOURCE_DIR}/core/tests/test_main.cpp
    ${PROJECT_SOURCE_DIR}/core/tests/host_script.cpp)
  target_link_libraries(api_tests PRIVATE api openpcomm_options)
  target_include_directories(api_tests PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  # The program for the events uses more than one class of events, which have
  # functions with the same name.
  set_source_files_properties(tests/ecl_test.cpp PROPERTIES COMPILE_OPTIONS -Wno-overloaded-virtual)
  add_test(NAME api_tests COMMAND api_tests)

  add_executable(api_bench tools/bench.cpp tests/api_host.cpp
    ${PROJECT_SOURCE_DIR}/core/tests/host_script.cpp)
  target_link_libraries(api_bench PRIVATE api openpcomm_options)
  target_include_directories(api_bench PRIVATE tests ${PROJECT_SOURCE_DIR}/core/tests ${PROJECT_SOURCE_DIR}/core/tools)
endif()

if(NOT WIN32)
  return()
endif()

# The code that the DLLs share.
add_library(api_windows STATIC windows/windows_hllapi.cpp)
target_link_libraries(api_windows PUBLIC api PRIVATE openpcomm_options)

# Add a DLL that other programs use. Each DLL has all the code that it needs.
#
# Parameters:
#   name  The name of the DLL, of its source file and of its .def file.
function(openpcomm_add_interface name)
  add_library(${name} SHARED windows/${name}.cpp sdk/${name}.def)
  set_target_properties(${name} PROPERTIES PREFIX "" IMPORT_PREFIX "" IMPORT_SUFFIX ".lib")
  target_link_libraries(${name} PRIVATE api_windows openpcomm_options user32 advapi32)
  target_link_options(${name} PRIVATE $<$<CONFIG:MinSizeRel,Release>:-s>)
endfunction()

foreach(name pcshll32 ehlapi32 whlapi32 pcsapi32 pcseclvc pcssrp32)
  openpcomm_add_interface(${name})
endforeach()

# The library for the enhanced interface also has PCSAPI and SRPI.
set(import_library ${CMAKE_CURRENT_BINARY_DIR}/pcscal32.lib)
get_filename_component(tools "${CMAKE_CXX_COMPILER}" DIRECTORY)
add_custom_command(OUTPUT ${import_library}
  COMMAND ${tools}/llvm-lib /nologo /out:${import_library} $<TARGET_LINKER_FILE:pcshll32> $<TARGET_LINKER_FILE:pcsapi32>
    $<TARGET_LINKER_FILE:pcssrp32>
  DEPENDS pcshll32 pcsapi32 pcssrp32
  VERBATIM)
add_custom_target(pcscal32 ALL DEPENDS ${import_library})

# The examples use only the files that other programmers get.
function(openpcomm_add_example name library)
  add_executable(${name} examples/${name}.c)
  add_dependencies(${name} pcscal32)
  target_include_directories(${name} PRIVATE sdk)
  target_link_libraries(${name} PRIVATE ${library})
endfunction()
openpcomm_add_example(hello ${import_library})

add_executable(interface_test tests/windows/interface_test.c)
add_dependencies(interface_test pcscal32)
target_include_directories(interface_test PRIVATE sdk)
target_link_libraries(interface_test PRIVATE ${import_library} whlapi32)

add_executable(dde_test tests/windows/dde_test.cpp)
add_dependencies(dde_test pcscal32)
target_include_directories(dde_test PRIVATE sdk)
target_link_libraries(dde_test PRIVATE ${import_library} user32)

# The program for the classes uses the oldest version of C++ that they permit.
add_executable(classes_test tests/windows/classes_test.cpp)
set_target_properties(classes_test PROPERTIES CXX_STANDARD 98)
target_include_directories(classes_test PRIVATE sdk)
target_link_libraries(classes_test PRIVATE pcseclvc user32)
