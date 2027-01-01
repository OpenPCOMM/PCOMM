// SPDX-License-Identifier: AGPL-3.0-only
// A library that is not on each computer.
#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace openpcomm {

/// A shared library that the program loads when it runs. It stays in memory.
class Library {
 public:
  /// @param name  The name of the file.
#ifdef _WIN32
  explicit Library(const char* name) : module_(LoadLibraryA(name)) {}
#else
  explicit Library(const char* name) : module_(dlopen(name, RTLD_NOW | RTLD_LOCAL)) {}
#endif
  /// Return true if this computer has the library.
  bool loaded() const { return module_ != nullptr; }

  /// Get a function.
  /// @param function  The variable for the address. It is nullptr if the
  ///                  library does not have the function.
  /// @param name      The name of the function.
  /// @return True if the library has the function.
  template <typename Function>
  bool get(Function& function, const char* name) const {
#ifdef _WIN32
    void* const address = loaded() ? reinterpret_cast<void*>(GetProcAddress(module_, name)) : nullptr;
#else
    void* const address = loaded() ? dlsym(module_, name) : nullptr;
#endif
    function = reinterpret_cast<Function>(address);
    return function != nullptr;
  }

 private:
#ifdef _WIN32
  HMODULE module_;
#else
  void* module_;
#endif
};

}  // namespace openpcomm
