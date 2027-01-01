// SPDX-License-Identifier: AGPL-3.0-only
// The base class of the COM objects. Only Windows has this file.
#pragma once

#ifdef _WIN32

#include <windows.h>

#include <oleauto.h>

#include <atomic>

namespace openpcomm {

/// Counts the references to a COM object and finds its interfaces.
/// @tparam Interfaces  The interfaces of the object.
template <typename... Interfaces>
class ComObject : public Interfaces... {
 public:
  ComObject() = default;
  virtual ~ComObject() = default;
  ComObject(const ComObject&) = delete;
  ComObject& operator=(const ComObject&) = delete;

  STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG left = --references_;
    if (left == 0) {
      delete this;
    }
    return left;
  }
  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    *out = nullptr;
    const auto look = [&]<typename Interface>(Interface* self) {
      if (*out == nullptr && (id == __uuidof(Interface) || id == IID_IUnknown)) {
        *out = self;
      }
    };
    (look(static_cast<Interfaces*>(this)), ...);
    if (*out == nullptr) {
      return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
  }

 private:
  std::atomic<ULONG> references_ = 1;
};

/// Return a function of the COM library that some versions of Windows do not
/// have, or a null pointer.
/// @tparam Function  The type of the function.
template <typename Function>
Function* com_function(const char* name) {
  return reinterpret_cast<Function*>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("ole32.dll"), name)));
}

/// Start COM in a thread that gets calls from each other thread.
/// @return False if this version of Windows cannot do it.
inline bool start_free_threads() {
  const auto function = com_function<HRESULT WINAPI(void*, DWORD)>("CoInitializeEx");
  constexpr DWORD kMultithreaded = 0;
  return function != nullptr && SUCCEEDED(function(nullptr, kMultithreaded));
}

}  // namespace openpcomm

#endif
