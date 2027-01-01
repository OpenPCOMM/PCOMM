// SPDX-License-Identifier: AGPL-3.0-only
// The parts that all DLLs for EHLLAPI use.
#pragma once

#include <windows.h>

#include <map>
#include <memory>

#include "openpcomm/hllapi.h"
#include "openpcomm/windows_channel.h"

namespace openpcomm {

/// Return the code page for the text of this program.
const PcCodePage& program_code_page();

/// The functions of Windows for EHLLAPI.
class WindowsHllapi : public OnWindows<HllapiSystem> {
 public:
  const PcCodePage& code_page() const override { return program_code_page(); }
  std::uint32_t message() override { return RegisterWindowMessageA("PCSHLL"); }
  Event make_event() override;
  void signal_event(std::uint32_t handle) override { SetEvent(handle_of(handle)); }
  void reset_event(std::uint32_t handle) override { ResetEvent(handle_of(handle)); }
  void close_event(std::uint32_t handle) override { CloseHandle(handle_of(handle)); }
  void post(std::uint64_t window, std::uint32_t message, std::uint64_t wparam, std::uint32_t lparam) override;
  std::uint32_t allocate(std::size_t size) override;
  void release(std::uint32_t address) override { VirtualFree(memory(address), 0, MEM_RELEASE); }
  std::uint8_t* memory(std::uint32_t address) override { return reinterpret_cast<std::uint8_t*>(static_cast<ULONG_PTR>(address)); }

 private:
  static HANDLE handle_of(std::uint32_t value) { return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(value)); }
};

/// A lock for the threads of a program. It operates on each version of
/// Windows.
class Lock {
 public:
  Lock() { InitializeCriticalSection(&section_); }
  ~Lock() { DeleteCriticalSection(&section_); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;
  void lock() { EnterCriticalSection(&section_); }
  void unlock() { LeaveCriticalSection(&section_); }

 private:
  CRITICAL_SECTION section_;
};

/// Holds a lock until the end of a block.
class Hold {
 public:
  explicit Hold(Lock& lock) : lock_(lock) { lock_.lock(); }
  ~Hold() { lock_.unlock(); }
  Hold(const Hold&) = delete;
  Hold& operator=(const Hold&) = delete;

 private:
  Lock& lock_;
};

/// The client numbers of the DLLs. The number of a thread is larger.
enum : std::uint32_t { kEnhancedClient = 1, kControlClient = 2 };

/// Return the client number for a part of this process.
inline std::uint64_t client_number(std::uint32_t part) {
  return static_cast<std::uint64_t>(GetCurrentProcessId()) << 32 | part;
}

/// An object for each thread. Windows 95 does not have thread variables in a
/// DLL that a program loads later.
/// @tparam T  A type with a constructor without parameters.
template <typename T>
class PerThread {
 public:
  /// Return the object of this thread.
  T& get() {
    const Hold hold(lock_);
    auto& item = items_[GetCurrentThreadId()];
    if (item == nullptr) {
      item = std::make_unique<T>();
    }
    return *item;
  }
  /// Remove the object of this thread.
  /// @return The object, or a null pointer.
  std::unique_ptr<T> take() {
    const Hold hold(lock_);
    const auto found = items_.find(GetCurrentThreadId());
    if (found == items_.end()) {
      return nullptr;
    }
    auto out = std::move(found->second);
    items_.erase(found);
    return out;
  }

 private:
  Lock lock_;
  std::map<DWORD, std::unique_ptr<T>> items_;
};

/// EHLLAPI for one thread, with the standard data.
/// @tparam System  WindowsHllapi or a class that adds functions to it.
template <typename System>
struct ThreadHllapi {
  System system;
  Hllapi hllapi{system, client_number(GetCurrentThreadId()), Hllapi::Layout::Standard};

  /// Do a function with the 16-bit numbers of the standard interface.
  /// @return The return code.
  long call(const WORD* function, char* data, WORD* length, WORD* position) {
    int long_length = *length, long_position = *position;
    hllapi.call(*function, data, long_length, long_position);
    *length = static_cast<WORD>(long_length);
    *position = static_cast<WORD>(long_position);
    return long_position;
  }
  /// End the use of the sessions.
  void leave() {
    WORD function = 21, length = 0, position = 0;
    char none = 0;
    call(&function, &none, &length, &position);
  }
};

}  // namespace openpcomm
