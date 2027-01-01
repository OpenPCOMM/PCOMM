// SPDX-License-Identifier: AGPL-3.0-only
// PCSHLL32.DLL: the enhanced interface of EHLLAPI. All threads of a program
// use one connection.
#include "windows_hllapi.h"

using namespace openpcomm;

/// Do a function of EHLLAPI.
/// @param function  The number of the function.
/// @param data      The data string.
/// @param length    The length of the data string.
/// @param position  The position on the screen. Gets the return code.
/// @return The return code.
extern "C" long WINAPI hllapi(int* function, char* data, int* length, int* position) {
  static WindowsHllapi system;
  static Lock lock;
  // The object must not send data when Windows unloads the DLL.
  static auto& program = *new Hllapi(system, client_number(kEnhancedClient), Hllapi::Layout::Enhanced);
  const Hold hold(lock);
  program.call(*function, data, *length, *position);
  return *position;
}
