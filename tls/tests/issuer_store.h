// SPDX-License-Identifier: AGPL-3.0-only
// Makes this computer trust a test authority while the tests run.
#pragma once

#include <filesystem>
#include <fstream>

#ifdef _WIN32
#include "windows_api.h"
#endif

#include "openpcomm/bytes.h"
#include "openpcomm/tls_settings.h"
#include "test_host.h"

namespace openpcomm {

#ifdef _WIN32

/// Puts the certificate into the store of the user. Use it only in Wine or
/// on a test computer, because Windows asks the user about each change.
class IssuerStore {
 public:
  /// @param der  The certificate of the authority.
  explicit IssuerStore(const Bytes& der) : der_(der) {
    change(remove_all);
    change([this](HCERTSTORE store) {
      CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, der_.data(), static_cast<DWORD>(der_.size()),
                                       CERT_STORE_ADD_REPLACE_EXISTING, nullptr);
    });
  }
  ~IssuerStore() {
    change(remove_all);
  }
  IssuerStore(const IssuerStore&) = delete;
  IssuerStore& operator=(const IssuerStore&) = delete;
  /// Return the settings to use with this store.
  TlsSettings use(TlsSettings settings) const { return settings; }

 private:
  /// Remove the certificates of the tests, also the ones of a test that
  /// stopped.
  static void remove_all(HCERTSTORE store) {
    while (const PCCERT_CONTEXT found = CertFindCertificateInStore(store, X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_STR_A,
                                                                   "OpenPCOMM Test", nullptr)) {
      if (!CertDeleteCertificateFromStore(found)) {
        break;
      }
    }
  }
  /// Open the store, change it, and close it. Other handles see the change
  /// only after that.
  template <typename Function>
  static void change(Function function) {
    const HCERTSTORE store = CertOpenSystemStoreA(0, "ROOT");
    function(store);
    CertCloseStore(store, 0);
  }

  Bytes der_;
};

#else

/// Writes the certificate to a file for TlsSettings::issuer_file.
class IssuerStore {
 public:
  /// @param der  The certificate of the authority.
  explicit IssuerStore(const Bytes& der)
      : path_(std::filesystem::temp_directory_path() / "openpcomm-tls-issuer.der") {
    std::ofstream(path_, std::ios::binary).write(reinterpret_cast<const char*>(der.data()),
                                                 static_cast<std::streamsize>(der.size()));
  }
  ~IssuerStore() { std::filesystem::remove(path_); }
  IssuerStore(const IssuerStore&) = delete;
  IssuerStore& operator=(const IssuerStore&) = delete;
  /// Return the settings to use with this store.
  TlsSettings use(TlsSettings settings) const {
    settings.issuer_file = path_.string();
    return settings;
  }

 private:
  std::filesystem::path path_;
};

#endif

/// An authority that this computer trusts until the program ends.
struct TrustedAuthority {
  test_host::Identity identity{{.name = "Test Authority", .authority = true}};
  IssuerStore store{identity.der()};

  /// Return the only object. A store that changes again and again is slow,
  /// and Wine does not always see the last change.
  static TrustedAuthority& get() {
    static TrustedAuthority object;
    return object;
  }
};

}  // namespace openpcomm
