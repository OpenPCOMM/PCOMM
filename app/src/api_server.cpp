// SPDX-License-Identifier: AGPL-3.0-only
#include "api_server.h"

#include <ranges>

#include "app.h"
#include "openpcomm/windows_channel.h"
#include "session_frame.h"
#include "text.h"

namespace openpcomm {

std::vector<ServiceSession*> ApiServer::sessions() {
  const auto& all = app().sessions();
  return {all.begin(), all.end()};
}

ApiResult ApiServer::start(const std::string& profile, char& letter, ApiShow show) {
  CString path = with_folder(utf8_to_window(profile), app().folder());
  if (path.Find(_T('.'), path.ReverseFind(kPathSeparator) + 1) < 0) {
    path += _T(".ws");
  }
  return app().start_for_program(path, letter, show);
}

ApiResult ApiServer::stop(ServiceSession& session, ApiSave save) {
  // Each session of the program is a window.
  return static_cast<SessionFrame&>(session).stop_for_program(save);
}

#ifndef _WIN32

ApiServer::~ApiServer() = default;
void ApiServer::start(bool) {}
void ApiServer::unregister() {}
bool ApiServer::is_used() { return false; }
void ApiServer::notify(const ApiNotice&, int) {}

#else

namespace {

constexpr UINT_PTR kTimer = 1;
constexpr UINT kSecond = 1000;
constexpr int kQuietTime = 60;  ///< In seconds.
/// The key with the path of the program. The DLLs read it.
constexpr const TCHAR* kProgramKey = _T("Software\\OpenPCOMM\\Program");

}  // namespace

ApiServer::~ApiServer() {
  for (const HANDLE process : std::views::values(processes_)) {
    if (process != nullptr) {
      CloseHandle(process);
    }
  }
}

void ApiServer::unregister() {
  remove_registration();
  RegDeleteKey(HKEY_CURRENT_USER, kProgramKey);
}

void ApiServer::start(bool quiet) {
  const CString name(WindowsChannel::kWindowClass);
  WNDCLASS type{};
  type.lpfnWndProc = ::DefWindowProc;
  type.hInstance = AfxGetInstanceHandle();
  type.lpszClassName = name;
  AfxRegisterClass(&type);
  // The window must be at the top level, because other programs look for it.
  if (!CreateEx(0, name, nullptr, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr)) {
    return;
  }
  quiet_time_ = quiet ? kQuietTime : 0;
  automation_.start();
  dde_.start();
  SetTimer(kTimer, kSecond, nullptr);
  // Tell the DLLs where the program is.
  TCHAR path[MAX_PATH] = _T("");
  GetModuleFileName(nullptr, path, MAX_PATH);
  RegSetValue(HKEY_CURRENT_USER, kProgramKey, REG_SZ, path, static_cast<DWORD>(_tcslen(path)));
}

bool ApiServer::is_used() {
  if (!automation_.is_used()) {
    return false;
  }
  quiet_time_ = kQuietTime;  // Look at it again later.
  return true;
}

/// Keep a handle of a process, thus the emulator learns when it ends.
void ApiServer::learn(DWORD process) {
  if (process != GetCurrentProcessId() && !processes_.contains(process)) {
    processes_[process] = OpenProcess(SYNCHRONIZE, FALSE, process);
  }
}

/// Forget the processes that ended.
void ApiServer::clean() {
  const auto ended = std::erase_if(processes_, [](const auto& item) {
    if (item.second == nullptr || WaitForSingleObject(item.second, 0) == WAIT_TIMEOUT) {
      return false;
    }
    CloseHandle(item.second);
    return true;
  });
  if (ended > 0) {
    service_.clean([this](std::uint32_t process) { return process == GetCurrentProcessId() || processes_.contains(process); });
  }
}

LRESULT ApiServer::WindowProc(UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WindowsChannel::message()) {
    const auto process = static_cast<DWORD>(wparam);
    return WindowsChannel::answer(process, static_cast<DWORD>(lparam), [&](ByteView data) {
      auto request = from_bytes<ApiRequest>(data);
      if (!request) {
        return to_bytes(ApiReply{ApiResult::BadParameter});
      }
      // A program cannot use the number of a different one.
      constexpr std::uint64_t kPart = 0xffffffff;
      request->client = static_cast<std::uint64_t>(process) << 32 | (request->client & kPart);
      learn(process);
      if (request->operation == ApiOperation::Open) {
        clean();
      }
      return to_bytes(service_.answer(*request));
    });
  }
  if (message == WM_TIMER) {
    clean();
    if (!app().sessions().empty() || app().manager().IsWindowVisible()) {
      quiet_time_ = 0;
    } else if (quiet_time_ > 0 && --quiet_time_ == 0) {
      app().sessions_changed();  // The program stops, because it has no window.
    }
    return 0;
  }
  return CWnd::WindowProc(message, wparam, lparam);
}

void ApiServer::notify(const ApiNotice& notice, int code) {
  if (notice.kind == ApiNotice::Kind::Message) {
    ::PostMessage(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(notice.window)), notice.message,
                  static_cast<WPARAM>(notice.parameter), MAKELPARAM(notice.function, code));
  } else if (notice.kind == ApiNotice::Kind::Event) {
    if (const HANDLE event = OpenEventA(EVENT_MODIFY_STATE, FALSE, notice.event.c_str())) {
      SetEvent(event);
      CloseHandle(event);
    }
  }
}

#endif

}  // namespace openpcomm
