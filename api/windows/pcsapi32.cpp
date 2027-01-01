// SPDX-License-Identifier: AGPL-3.0-only
// PCSAPI32.DLL: functions to start, stop and query the sessions.
#include <algorithm>
#include <cstring>

#include "../sdk/pcsapi.h"
#include "windows_hllapi.h"

using namespace openpcomm;

namespace {

HINSTANCE this_module = nullptr;

/// Starts the emulator if it does not operate.
class StartingTransport : public OnWindows<ApiTransport> {
 public:
  bool start() { return start_emulator(this_module); }
};

/// One call of a program. The calls of a process follow each other.
class Control {
 public:
  Control() : hold_(lock()) {}
  ApiClient* operator->() { return &client(); }
  /// Start the emulator if it does not operate.
  static bool start() { return transport().start(); }

 private:
  // The objects stay until the process ends.
  static Lock& lock() {
    static auto& item = *new Lock;
    return item;
  }
  static StartingTransport& transport() {
    static auto& item = *new StartingTransport;
    return item;
  }
  static ApiClient& client() {
    static auto& item = *new ApiClient(transport(), client_number(kControlClient));
    return item;
  }

  const Hold hold_;
};

/// Copy a UTF-8 text in the code page of Windows.
/// @param size  The size of the buffer.
void copy_text(const std::string& text, char* out, int size) {
  wchar_t wide[MAX_PATH] = L"";
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide, MAX_PATH);
  if (WideCharToMultiByte(CP_ACP, 0, wide, -1, out, size, nullptr, nullptr) == 0) {
    out[size - 1] = '\0';
  }
}

/// Return a text of the code page of Windows as UTF-8.
std::string to_utf8(const char* text) {
  constexpr int kLongest = 3 * MAX_PATH;
  wchar_t wide[MAX_PATH] = L"";
  char out[kLongest] = "";
  MultiByteToWideChar(CP_ACP, 0, text, -1, wide, MAX_PATH);
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, kLongest, nullptr, nullptr);
  return out;
}

/// Return the state of a session as bits.
ULONG status_of(const ApiSession& session) {
  return PCS_SESSION_STARTED | (session.connected ? PCS_SESSION_ONLINE : 0) |
         (session.permitted ? PCS_SESSION_API_ENABLED : 0);
}

}  // namespace

BOOL WINAPI pcsConnectSession(char session) {
  return Control()->send(ApiOperation::Connect, session, 1).result == ApiResult::Ok;
}

BOOL WINAPI pcsDisconnectSession(char session) {
  return Control()->send(ApiOperation::Connect, session, 0).result == ApiResult::Ok;
}

BOOL WINAPI pcsQueryConnectionInfo(char session, CONNECTIONINFO* info) {
  const auto found = Control()->describe(session);
  if (!found || info == nullptr) {
    return FALSE;
  }
  std::memset(info, 0, sizeof *info);
  copy_text(found->host, info->hostName, sizeof info->hostName);
  copy_text(found->lu_name, info->luName, sizeof info->luName);
  info->portNumber = found->port;
  info->sslIndicator = found->secure;
  return TRUE;
}

ULONG WINAPI pcsQueryEmulatorStatus(char session) {
  const auto found = Control()->describe(session);
  return found ? status_of(*found) : 0;
}

ULONG WINAPI pcsQuerySessionList(ULONG count, SESSINFO* sessions) {
  const auto all = Control()->sessions();
  const std::size_t shown = sessions == nullptr ? 0 : std::min<std::size_t>(count, all.size());
  for (std::size_t i = 0; i < shown; ++i) {
    sessions[i].Name.Id = static_cast<unsigned char>(all[i].letter);
    sessions[i].Status = status_of(all[i]);
  }
  return static_cast<ULONG>(all.size());
}

BOOL WINAPI pcsQueryWorkstationProfile(char session, PSZ buffer) {
  const auto found = Control()->describe(session);
  if (!found || buffer == nullptr) {
    return FALSE;
  }
  copy_text(found->profile, buffer, MAX_PATH);
  return TRUE;
}

ULONG WINAPI pcsSetLinkTimeout(char session, USHORT minutes) {
  const ApiResult result = Control()->send(ApiOperation::LimitIdle, session, minutes).result;
  return result == ApiResult::Ok ? PCS_SUCCESSFUL : PCS_SYSTEM_ERROR;
}

ULONG WINAPI pcsStartSession(PSZ profile, char session, USHORT show) {
  constexpr ApiShow kShow[] = {ApiShow::Hidden, ApiShow::Normal, ApiShow::Minimized, ApiShow::Maximized};
  if (profile == nullptr || *profile == '\0' || show >= std::size(kShow)) {
    return PCS_INVALID_PROFILE;
  }
  // The emulator has a different current folder.
  char full[MAX_PATH];
  const bool has_folder = std::strpbrk(profile, "\\/:") != nullptr;
  const bool is_here = GetFileAttributesA(profile) != 0xffffffff;
  if ((has_folder || is_here) && GetFullPathNameA(profile, MAX_PATH, full, nullptr) != 0) {
    profile = full;
  }
  Control control;
  if (!Control::start()) {
    return PCS_SYSTEM_ERROR;
  }
  const char letter = session == ' ' ? '\0' : session;
  switch (control->send(ApiOperation::Start, letter, static_cast<int>(kShow[show]), 0, 0, to_utf8(profile)).result) {
    case ApiResult::Ok: return PCS_SUCCESSFUL;
    case ApiResult::BadParameter: return PCS_INVALID_ID;
    case ApiResult::InUse: return PCS_USED_ID;
    case ApiResult::NotFound: return PCS_INVALID_PROFILE;
    default: return PCS_SYSTEM_ERROR;
  }
}

BOOL WINAPI pcsStopSession(char session, USHORT save) {
  if (save > PCS_NOSAVE_ON_EXIT) {
    return FALSE;
  }
  Control control;
  if (control->send(ApiOperation::Stop, session, save).result != ApiResult::Ok) {
    return FALSE;
  }
  // The window closes after the answer.
  constexpr std::chrono::seconds kLongest{10};
  return control->wait(kLongest, [&] {
    ApiResult result = ApiResult::Ok;
    control->describe(session, &result);
    return result != ApiResult::Ok;
  });
}

/// Learn where this DLL is.
extern "C" BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) {
    this_module = module;
  }
  return TRUE;
}
