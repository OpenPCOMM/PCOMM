// SPDX-License-Identifier: AGPL-3.0-only
// Gives the automation objects to other programs, for example to Office. Only
// Windows has such programs.
#pragma once

#include <afxwin.h>

#include <atomic>
#include <cstdint>

namespace openpcomm {

/// Return a new number for ApiRequest::client of a part of this program.
std::uint64_t next_client();

/// Remove the classes of the objects from the registry.
void remove_registration();

/// The COM server. Its objects operate in their own threads, and they use the
/// same requests as the other programming interfaces.
class AutomationServer {
 public:
  ~AutomationServer() { stop(); }

  /// Write the names of the classes to the registry and start the server.
  /// Without DCOM, which Windows 95 can miss, the function does nothing.
  void start();
  /// Stop the server.
  void stop();
  /// Return true if a program uses an object.
  bool is_used() const;

 private:
  static UINT run(void* server);

  CWinThread* thread_ = nullptr;
  HANDLE stop_event_ = nullptr;
};

}  // namespace openpcomm
