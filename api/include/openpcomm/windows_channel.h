// SPDX-License-Identifier: AGPL-3.0-only
// Moves requests between a program and the emulator on Windows. Only Windows
// has this file.
//
// The emulator has a hidden window. A program writes a request into shared
// memory and sends a message to this window. When the message returns, the
// answer is in the same memory. This operates on each version of Windows,
// and also between 32-bit and 64-bit programs.
#pragma once

#ifdef _WIN32

#include <windows.h>

#include <chrono>
#include <functional>
#include <optional>
#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The shared memory of one thread of a program.
class WindowsChannel {
 public:
  WindowsChannel() = default;
  ~WindowsChannel() { close(); }
  WindowsChannel(const WindowsChannel&) = delete;
  WindowsChannel& operator=(const WindowsChannel&) = delete;

  /// Send a request to the emulator and wait for the answer.
  /// @return No value if the emulator does not operate or does not answer.
  std::optional<Bytes> call(ByteView request);

  /// The class of the hidden window of the emulator.
  static constexpr char kWindowClass[] = "OpenPCOMM.Api";
  /// Return the message to the window. Its first parameter is the number of
  /// the process, and the second one is the number of the memory.
  static UINT message();
  /// Answer a message in the emulator.
  /// @param process  The first parameter of the message.
  /// @param number   The second parameter.
  /// @param answer   Makes the answer to a request.
  /// @return 1, or 0 if there is no such memory.
  static LRESULT answer(DWORD process, DWORD number, const std::function<Bytes(ByteView)>& answer);

 private:
  bool open();
  void close();

  HANDLE mapping_ = nullptr;
  std::uint8_t* memory_ = nullptr;
  DWORD number_ = 0;
};

/// Wait, but permit other programs to send messages to the windows of this
/// thread.
void wait_quietly(std::chrono::milliseconds time);

/// An event object that the emulator can set.
HANDLE make_shared_event(std::string& name);

/// Start the emulator. Its program is in the folder of this module, or in the
/// folder that the emulator wrote to the registry.
/// @param module  The DLL or the program that has this code.
/// @return True if the emulator operates.
bool start_emulator(HMODULE module);
/// Return true if the emulator operates.
inline bool is_emulator_active() { return FindWindowA(WindowsChannel::kWindowClass, nullptr) != nullptr; }

/// Adds the functions of Windows to a transport.
template <typename Base>
class OnWindows : public Base {
 public:
  std::optional<Bytes> call(const Bytes& request) override { return channel_.call(request); }
  void sleep(std::chrono::milliseconds time) override { wait_quietly(time); }
  typename Base::Clock::time_point now() override { return Base::Clock::now(); }

 private:
  WindowsChannel channel_;
};

}  // namespace openpcomm

#endif
