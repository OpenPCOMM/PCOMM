// SPDX-License-Identifier: AGPL-3.0-only
// Kerberos tickets from Windows.
#ifdef _WIN32

#include <winsock2.h>

#include <algorithm>
#include <cstdio>

#include "openpcomm/kerberos.h"
#include "windows_api.h"

namespace openpcomm {

namespace {

/// Return the full name of a host in lower case. The network has the service
/// of the host with this name.
std::string full_name(std::string host) {
  if (host.find('.') == std::string::npos) {
    WSADATA data;
    if (WSAStartup(MAKEWORD(1, 1), &data) == 0) {
      const hostent* found = gethostbyname(host.c_str());
      if (found != nullptr && found->h_name != nullptr) {
        host = found->h_name;
      }
      WSACleanup();
    }
  }
  std::ranges::transform(host, host.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return host;
}

/// Return a sentence for an error of SSPI.
std::string error_text(SECURITY_STATUS status, const std::string& target) {
  switch (status) {
    case SEC_E_TARGET_UNKNOWN: return "The network does not know the Kerberos service " + target + ".";
    case SEC_E_NO_CREDENTIALS:
    case SEC_E_NO_AUTHENTICATING_AUTHORITY:
      return "Windows has no Kerberos account. Sign on to Windows with your network account.";
    default:
      char code[16];
      std::snprintf(code, sizeof code, "0x%08lx", static_cast<unsigned long>(status));
      return "Windows did not give a Kerberos ticket for " + target + " (error " + code + ").";
  }
}

}  // namespace

KerberosTicket kerberos_ticket(const std::string& service, const std::string& host) {
  const SecurityFunctionTableW* api = security_functions();
  if (api == nullptr) {
    return {{}, "This version of Windows does not have Kerberos."};
  }
  const std::string target = service + "/" + full_name(host);
  wchar_t package[] = L"Kerberos";
  CredHandle credentials;
  TimeStamp expires;
  SECURITY_STATUS status = api->AcquireCredentialsHandleW(nullptr, package, SECPKG_CRED_OUTBOUND, nullptr, nullptr,
                                                          nullptr, nullptr, &credentials, &expires);
  if (status != SEC_E_OK) {
    return {{}, error_text(status, target)};
  }
  KerberosTicket out;
  SecBuffer buffer = {0, SECBUFFER_TOKEN, nullptr};
  SecBufferDesc list = {SECBUFFER_VERSION, 1, &buffer};
  ULONG attributes = 0;
  CtxtHandle context;
  // The host needs only the first message of the client.
  constexpr ULONG kRequest = ISC_REQ_CONNECTION | ISC_REQ_ALLOCATE_MEMORY;
  status = api->InitializeSecurityContextW(&credentials, nullptr, widen(target).data(), kRequest, 0,
                                           SECURITY_NATIVE_DREP, nullptr, 0, &context, &list, &attributes, &expires);
  if (status == SEC_E_OK || status == SEC_I_CONTINUE_NEEDED) {
    out.data.assign(static_cast<const char*>(buffer.pvBuffer), buffer.cbBuffer);
    api->DeleteSecurityContext(&context);
  } else {
    out.error = error_text(status, target);
  }
  if (buffer.pvBuffer != nullptr) {
    api->FreeContextBuffer(buffer.pvBuffer);
  }
  api->FreeCredentialsHandle(&credentials);
  return out;
}

}  // namespace openpcomm

#endif
