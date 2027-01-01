// SPDX-License-Identifier: AGPL-3.0-only
// EHLAPI32.DLL: the standard interface of EHLLAPI. Each thread of a program
// has its own connection.
#include "windows_hllapi.h"

using namespace openpcomm;

/// Return the objects of the threads. They stay until the process ends.
static PerThread<ThreadHllapi<WindowsHllapi>>& threads() {
  static auto& all = *new PerThread<ThreadHllapi<WindowsHllapi>>;
  return all;
}

/// Do a function of EHLLAPI.
/// @param function  The number of the function.
/// @param data      The data string.
/// @param length    The length of the data string.
/// @param position  The position on the screen. Gets the return code.
/// @return The return code.
extern "C" long WINAPI hllapi(WORD* function, char* data, WORD* length, WORD* position) {
  return threads().get().call(function, data, length, position);
}

/// End the connection of a thread that ends.
extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
  if (reason == DLL_THREAD_DETACH) {
    if (const auto thread = threads().take()) {
      thread->leave();
    }
  }
  return TRUE;
}
