// SPDX-License-Identifier: AGPL-3.0-only
// A library that is not on each computer.
#pragma once

#ifdef _WIN32
#include <windows.h>
#elif __has_include(<dlfcn.h>)
#include <dlfcn.h>
#define OPENPCOMM_HAS_LIBRARIES
#endif

namespace openpcomm {

/// A shared library that the program loads when it runs. It stays in memory.
class Library {
 public:
  /// @param name  The name of the file.
#ifdef _WIN32
  explicit Library(const char* name) : module_(LoadLibraryA(name)) {}
#elif defined(OPENPCOMM_HAS_LIBRARIES)
  explicit Library(const char* name) : module_(dlopen(name, RTLD_NOW | RTLD_LOCAL)) {}
#else
  explicit Library(const char*) {}  // This system has no shared libraries.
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
#elif defined(OPENPCOMM_HAS_LIBRARIES)
    void* const address = loaded() ? dlsym(module_, name) : nullptr;
#else
    static_cast<void>(name);
    void* const address = nullptr;
#endif
    function = reinterpret_cast<Function>(address);
    return function != nullptr;
  }

 private:
#ifdef _WIN32
  HMODULE module_ = nullptr;
#else
  void* module_ = nullptr;
#endif
};

}  // namespace openpcomm
