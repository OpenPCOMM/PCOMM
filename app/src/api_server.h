// SPDX-License-Identifier: AGPL-3.0-only
// The part of the program that answers other programs, which use EHLLAPI and
// the other programming interfaces.
#pragma once

#include <afxwin.h>

#include <map>
#include <string>
#include <vector>

#include "automation_server.h"
#include "dde_server.h"
#include "openpcomm/session_service.h"

namespace openpcomm {

/// Gives the sessions of the program to the service, and receives the
/// requests. Other systems than Windows have the service, but no requests.
class ApiServer : public CWnd, private ServiceHost {
 public:
  ~ApiServer() override;

  /// Make the hidden window for the requests.
  /// @param quiet  True if a program started the emulator. Then the emulator
  ///               stops if it gets no session.
  void start(bool quiet);
  /// Remove all that start() writes to the registry. The setup program uses
  /// this before it removes the files.
  static void unregister();
  SessionService& service() { return service_; }
  /// Stop the part for the automation objects.
  void stop() { automation_.stop(); }
  /// Return true if a program uses an object. Then the program must not stop.
  bool is_used();

  // The functions of ServiceHost. Scripts also use the first two.
  std::vector<ServiceSession*> sessions() override;
  ApiResult start(const std::string& profile, char& letter, ApiShow show) override;

 private:
  ApiResult stop(ServiceSession& session, ApiSave save) override;
  void notify(const ApiNotice& notice, int code) override;

#ifdef _WIN32
 protected:
  LRESULT WindowProc(UINT message, WPARAM wparam, LPARAM lparam) override;

 private:
  void learn(DWORD process);
  void clean();

  std::map<DWORD, HANDLE> processes_;  ///< The programs that sent requests. The handle can be null.
  int quiet_time_ = 0;  ///< The seconds until the emulator stops, or 0.
#endif
  SessionService service_{*this};
  AutomationServer automation_;
  DdeServer dde_{service_};
};

}  // namespace openpcomm
