// SPDX-License-Identifier: AGPL-3.0-only
// The security functions of Windows. The program loads them when it runs,
// because old versions of Windows do not have all of them.
#pragma once

#ifdef _WIN32

// The newest declarations. The code examines if each function is there.
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#undef WINVER
#define WINVER 0x0A00
#undef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000007
#include <windows.h>
#include <wincrypt.h>
#include <subauth.h>
#define SECURITY_WIN32
#include <sspi.h>
#define SCHANNEL_USE_BLACKLISTS
#include <schannel.h>

#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// A DLL that the program loads when it runs. It stays in memory.
class Library {
 public:
  /// @param name  The name of the file.
  explicit Library(const char* name) : module_(LoadLibraryA(name)) {}
  /// Get a function.
  /// @param function  The variable for the address. It is nullptr if the
  ///                  DLL does not have the function.
  /// @param name      The name of the function.
  /// @return True if the DLL has the function.
  template <typename Function>
  bool get(Function& function, const char* name) const {
    const FARPROC address = module_ != nullptr ? GetProcAddress(module_, name) : nullptr;
    function = reinterpret_cast<Function>(reinterpret_cast<void*>(address));
    return function != nullptr;
  }

 private:
  HMODULE module_;
};

/// The functions for certificates in crypt32.dll.
struct CertificateApi {
  decltype(&::CertOpenStore) open_store;
  decltype(&::CertCloseStore) close_store;
  decltype(&::CertEnumCertificatesInStore) enumerate;
  decltype(&::CertFreeCertificateContext) free_certificate;
  decltype(&::CertDuplicateCertificateContext) duplicate;
  decltype(&::CertGetCertificateContextProperty) get_property;
  decltype(&::CertGetCertificateChain) get_chain;
  decltype(&::CertFreeCertificateChain) free_chain;
  decltype(&::CertVerifyCertificateChainPolicy) verify_policy;
  bool has_stores = false;  ///< The functions for stores are there.
  bool has_chains = false;  ///< The functions to verify are there too.

  /// Return the functions of this computer.
  static const CertificateApi& get();
};

/// Return the functions of SSPI, or nullptr if this Windows does not have them.
const SecurityFunctionTableW* security_functions();

/// Change text to the wide characters of Windows.
/// @param text  ASCII text.
std::wstring widen(const std::string& text);

/// A store of certificates.
class CertificateStore {
 public:
  /// @param name  The name of the store of the user, for example MY or ROOT.
  ///              It includes the certificates of the computer.
  explicit CertificateStore(const wchar_t* name);
  ~CertificateStore();
  CertificateStore(const CertificateStore&) = delete;
  CertificateStore& operator=(const CertificateStore&) = delete;

  /// Call a function for each certificate, until it returns true.
  /// @param function  Gets a PCCERT_CONTEXT.
  template <typename Function>
  void find(Function function) const {
    PCCERT_CONTEXT item = nullptr;
    while (handle_ != nullptr && (item = CertificateApi::get().enumerate(handle_, item)) != nullptr) {
      if (function(item)) {
        CertificateApi::get().free_certificate(item);
        return;
      }
    }
  }

 private:
  HCERTSTORE handle_ = nullptr;
};

/// Return a certificate in the DER format.
inline ByteView der_of(PCCERT_CONTEXT certificate) { return {certificate->pbCertEncoded, certificate->cbCertEncoded}; }

}  // namespace openpcomm

#endif
