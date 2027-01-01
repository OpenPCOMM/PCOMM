// SPDX-License-Identifier: AGPL-3.0-only
// What the functions in ecl_calls.h need from the system.
#pragma once

#include <functional>
#include <memory>

#include "openpcomm/api_client.h"
#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// A function that the system calls again and again. The object stops it and
/// waits for its end. If the function itself deletes the object, there is no
/// wait.
class EclTask {
 public:
  virtual ~EclTask() = default;
};

/// The system. It lives until the program ends.
class EclSystem {
 public:
  virtual ~EclSystem() = default;

  /// Return a transport that each thread can use.
  virtual ApiTransport& transport() = 0;
  /// Return a new client number.
  virtual std::uint64_t new_client() = 0;
  /// Return the code page for the text of the program. It is not UTF-8.
  virtual const PcCodePage& code_page() = 0;
  /// Start the emulator if it does not operate.
  virtual void start_emulator() {}
  /// Call a function in a different thread, with a pause after each call.
  /// @param step  The function. It returns false after the last call.
  virtual std::unique_ptr<EclTask> repeat(std::function<bool()> step) = 0;

  /// Return the system of this program. The DLL and the tests have this
  /// function.
  static EclSystem& get();
};

}  // namespace openpcomm
