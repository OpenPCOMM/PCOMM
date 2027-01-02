# SPDX-License-Identifier: AGPL-3.0-only
# Puts the translations and the help of the program in source files.

# Add the files translations/*.po to a program.
# target: the name of the program.
function(openpcomm_add_translations target)
  file(GLOB files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/translations/*.po")
  set(items "")
  foreach(file IN LISTS files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    get_filename_component(code "${file}" NAME_WE)
    file(READ "${file}" text)
    string(APPEND items "      {\"${code}\", R\"=po=(${text})=po=\"},\n")
  endforeach()
  set(source "${CMAKE_CURRENT_BINARY_DIR}/program_languages.cpp")
  file(CONFIGURE OUTPUT "${source}" @ONLY CONTENT "// Made by cmake/translations.cmake from the files in translations.
#include \"language.h\"

namespace openpcomm {

const std::vector<ProgramLanguage>& program_languages() {
  static const std::vector<ProgramLanguage> out{
@items@  };
  return out;
}

}  // namespace openpcomm
")
  target_sources(${target} PRIVATE "${source}")
endfunction()

# Add the pages of the directory help to a program.
# target: the name of the program.
function(openpcomm_add_help target)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  file(GLOB files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/help/*.md" "${PROJECT_SOURCE_DIR}/help/index.txt")
  set(source "${CMAKE_CURRENT_BINARY_DIR}/help_pages.cpp")
  set(tool "${PROJECT_SOURCE_DIR}/tools/help.py")
  add_custom_command(OUTPUT "${source}" COMMAND Python3::Interpreter "${tool}" build "${source}"
    DEPENDS ${files} "${tool}" VERBATIM)
  target_sources(${target} PRIVATE "${source}")
endfunction()
