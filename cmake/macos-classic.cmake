# SPDX-License-Identifier: AGPL-3.0-only
# macos-classic.cmake: the rules of CMake for the classic Mac OS. CMake has no
# rules for this system. The presets give this file to CMake in
# CMAKE_USER_MAKE_RULES_OVERRIDE, and CMake reads it for each language.

# The linker knows an object file from its name.
set(CMAKE_C_OUTPUT_EXTENSION .o)
set(CMAKE_CXX_OUTPUT_EXTENSION .o)

# The C library has the threads and dlopen.
set(CMAKE_HAVE_LIBC_PTHREAD ON)
set(CMAKE_DL_LIBS "")

# A script of the SDK links the program and makes a MacBinary file. The size
# is the memory in KB that the Finder gives to the program.
string(REPLACE macos-classic- "" _cpu "${CLANG_RETRO_TARGET}")
set(_sdk "${CLANG_RETRO_ROOT}/sysroots/macos-classic")
string(REPLACE 68k m68k _lib "${_sdk}/lib/${_cpu}")
set(CMAKE_CXX_LINK_EXECUTABLE
  "${CMAKE_COMMAND} -E env CLANG=<CMAKE_CXX_COMPILER> python3 ${_sdk}/tools/macapp.py --cpu ${_cpu} --name OpenPCOMM --creator OPCM --size 12288 -o <TARGET> <OBJECTS> <LINK_LIBRARIES> ${_lib}/libc++.a ${_lib}/libc++abi.a ${_lib}/libunwind.a")
