// SPDX-License-Identifier: AGPL-3.0-only
// Dynamic data exchange (DDE) for programs that know the interface of the
// public manual. Only Windows has it.
//
// These conversations use the messages of Windows directly, because the
// library DDEML cannot return the codes of the errors.
#pragma once

#include <afxwin.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "openpcomm/session_service.h"

namespace openpcomm {

#ifdef _WIN32

class DdeConversation;
class DdeServerSystem;

/// A hidden window for the messages. It has the 8-bit character set, thus the
/// text of the commands also has it.
class DdeWindow {
 public:
  DdeWindow() = default;
  virtual ~DdeWindow();
  DdeWindow(const DdeWindow&) = delete;
  DdeWindow& operator=(const DdeWindow&) = delete;

  HWND handle() const { return window_; }

 protected:
  /// Make the window.
  /// @return False if there is an error.
  bool create();
  /// Do a message.
  virtual LRESULT on_message(UINT message, WPARAM wparam, LPARAM lparam) = 0;

 private:
  static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

  HWND window_ = nullptr;
};

/// Answers the programs that look for a conversation.
class DdeServer : private DdeWindow {
 public:
  /// @param service  The sessions. The service must live longer.
  explicit DdeServer(SessionService& service);
  ~DdeServer() override;

  /// Accept conversations from now.
  void start() { create(); }

 private:
  LRESULT on_message(UINT message, WPARAM wparam, LPARAM lparam) override;
  void initiate(HWND client, ATOM application, ATOM topic);
  void open(HWND client, const std::string& application, const std::string& topic);
  void poll();

  std::unique_ptr<DdeServerSystem> system_;
  std::vector<std::unique_ptr<DdeConversation>> conversations_;
};

#else

/// The server of a system without DDE.
class DdeServer {
 public:
  explicit DdeServer(SessionService&) {}
  void start() {}
};

#endif

}  // namespace openpcomm
