// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the personal certificates in the Windows store.
#ifdef _WIN32

#include <algorithm>

#include "issuer_store.h"
#include "openpcomm/tls_link.h"
#include "test.h"
#include "test_host.h"
#include "tls_engine.h"
#include "windows_api.h"

using namespace openpcomm;
using namespace openpcomm::test_host;

namespace {

constexpr const wchar_t* kContainer = L"OpenPCOMM Test";

/// A personal certificate in the store of the user. Windows has its
/// private key, as it has the one of a smart card.
class UserCertificate {
 public:
  UserCertificate() {
    HCRYPTPROV provider = 0;
    remove_key();
    CHECK(CryptAcquireContextW(&provider, kContainer, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET));
    HCRYPTKEY key = 0;
    CHECK(CryptGenKey(provider, AT_KEYEXCHANGE, 2048 << 16 | CRYPT_EXPORTABLE, &key));
    CryptDestroyKey(key);
    CryptReleaseContext(provider, 0);

    BYTE name[256];
    DWORD size = sizeof name;
    CHECK(CertStrToNameA(X509_ASN_ENCODING, "CN=Smart Card User", CERT_X500_NAME_STR, nullptr, name, &size, nullptr));
    CERT_NAME_BLOB subject = {size, name};
    CRYPT_KEY_PROV_INFO info{};
    info.pwszContainerName = const_cast<wchar_t*>(kContainer);
    info.pwszProvName = const_cast<wchar_t*>(MS_ENH_RSA_AES_PROV_W);
    info.dwProvType = PROV_RSA_AES;
    info.dwKeySpec = AT_KEYEXCHANGE;
    char method[] = szOID_RSA_SHA256RSA;
    CRYPT_ALGORITHM_IDENTIFIER algorithm = {method, {0, nullptr}};
    certificate_ = CertCreateSelfSignCertificate(0, &subject, 0, &info, &algorithm, nullptr, nullptr, nullptr);
    CHECK(certificate_ != nullptr);
    store_ = CertOpenSystemStoreA(0, "MY");
    CHECK(CertAddCertificateContextToStore(store_, certificate_, CERT_STORE_ADD_REPLACE_EXISTING, &stored_));
    CertControlStore(store_, 0, CERT_STORE_CTRL_COMMIT, nullptr);
  }
  ~UserCertificate() {
    CertDeleteCertificateFromStore(stored_);
    CertFreeCertificateContext(certificate_);
    CertCloseStore(store_, 0);
    remove_key();
  }
  UserCertificate(const UserCertificate&) = delete;
  UserCertificate& operator=(const UserCertificate&) = delete;

  ByteView der() const { return {certificate_->pbCertEncoded, certificate_->cbCertEncoded}; }

 private:
  /// Delete the private key.
  static void remove_key() {
    HCRYPTPROV provider = 0;
    CryptAcquireContextW(&provider, kContainer, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
  }

  PCCERT_CONTEXT certificate_ = nullptr;
  PCCERT_CONTEXT stored_ = nullptr;
  HCERTSTORE store_ = nullptr;
};

}  // namespace

TEST(tls_uses_certificate_in_windows_store) {
  const UserCertificate user;
  const std::string fingerprint = read_certificate(user.der()).fingerprint;
  const auto list = client_certificates();
  const auto found = std::ranges::find(list, fingerprint, &ClientCertificate::id);
  CHECK(found != list.end());
  if (found != list.end()) {
    CHECK_EQ(found->name, "CN=Smart Card User");
  }

  Identity identity({.name = "host.example", .issuer = &TrustedAuthority::get().identity});
  mbedtls_x509_crt trusted;
  mbedtls_x509_crt_init(&trusted);
  CHECK_EQ(mbedtls_x509_crt_parse_der(&trusted, user.der().data(), user.der().size()), 0);
  auto* below = new HostLink({.identity = &identity, .client_issuer = &trusted});
  TlsLink link(std::unique_ptr<Link>(below), {.start = TlsStart::Immediate, .client_certificate = fingerprint},
               "host.example", make_windows_engine);
  link.open();
  for (int i = 0; i < 12; ++i) {
    link.poll();
  }
  CHECK_EQ(link.error(), "");
  CHECK(link.state() == LinkState::Open);
  CHECK_EQ(below->host().client_name(), "CN=Smart Card User");
  link.close();
  mbedtls_x509_crt_free(&trusted);
}

TEST(tls_needs_certificate_in_windows_store) {
  const auto engine = make_windows_engine({.start = TlsStart::Immediate, .client_certificate = std::string(64, 'a')},
                                          "host.example");
  engine->start();
  CHECK_EQ(static_cast<int>(engine->problem()), static_cast<int>(TlsProblem::Settings));
}

#endif
