// SPDX-License-Identifier: AGPL-3.0-only
#include "x11_errors.h"

#ifdef __linux__
#include <dlfcn.h>
#endif

namespace openpcomm {

void ignore_x11_errors() {
#ifdef __linux__
  using Handler = int (*)(void* display, void* event);
  // MFC also loads the library when the program runs, so this is the same copy.
  // It stays loaded, because it keeps the address of the handler.
  void* const library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
  if (library == nullptr) {
    return;
  }
  if (const auto set_handler = reinterpret_cast<Handler (*)(Handler)>(dlsym(library, "XSetErrorHandler"))) {
    // MFC gives the keyboard focus to a window before the window manager shows
    // it, and the server sends an error. The window manager sets the focus.
    set_handler([](void*, void*) { return 0; });
  }
#endif
}

}  // namespace openpcomm
