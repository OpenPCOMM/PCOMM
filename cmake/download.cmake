# SPDX-License-Identifier: AGPL-3.0-only
# Gets the source of a library from its release file.

# Summary: get a file and examine its checksum. Use the copy in
# OPENPCOMM_DOWNLOADS (a CMake or an environment variable) if it is there. CI
# keeps that directory. Try again after an error, because a server can have a
# short problem.
# url     The address of the file.
# sha256  The checksum.
# output  The name of the variable for the path of the file.
function(openpcomm_download url sha256 output)
  set(directory "${CMAKE_BINARY_DIR}/downloads")
  if(OPENPCOMM_DOWNLOADS)
    set(directory "${OPENPCOMM_DOWNLOADS}")
  elseif(DEFINED ENV{OPENPCOMM_DOWNLOADS})
    file(TO_CMAKE_PATH "$ENV{OPENPCOMM_DOWNLOADS}" directory)
  endif()
  get_filename_component(name "${url}" NAME)
  set(path "${directory}/${name}")
  foreach(wait 0 5 10 20 40)
    if(EXISTS "${path}")
      file(SHA256 "${path}" found)
      if(found STREQUAL sha256)
        set(${output} "${path}" PARENT_SCOPE)
        return()
      endif()
      file(REMOVE "${path}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${wait})
    message(STATUS "Downloading ${url}")
    file(DOWNLOAD "${url}" "${path}" STATUS status TLS_VERIFY ON)
  endforeach()
  # Examine the result of the last try.
  if(EXISTS "${path}")
    file(SHA256 "${path}" found)
    if(found STREQUAL sha256)
      set(${output} "${path}" PARENT_SCOPE)
      return()
    endif()
  endif()
  message(FATAL_ERROR "The program cannot get ${url}: ${status}")
endfunction()
