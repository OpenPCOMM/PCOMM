// SPDX-License-Identifier: AGPL-3.0-only
// The settings and the results of a secure connection (TLS).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/tls_settings.h"

namespace openpcomm {

/// The cause of a secure connection that did not start.
enum class TlsProblem : std::uint8_t {
  None,
  Protocol,     ///< The two sides did not agree, or the host does not use TLS.
  Settings,     ///< The settings are not correct, for example a file is not there.
  NotYetValid,  ///< The certificate is for a later time.
  Expired,      ///< The certificate is too old.
  WrongName,    ///< The certificate is for a different host.
  Untrusted,    ///< This computer does not trust the issuer.
  Weak,         ///< The certificate uses a method that is not safe now.
  Revoked,      ///< The issuer canceled the certificate.
  Invalid,      ///< A different problem of the certificate.
};

/// Return true if the certificate of the host is the cause. Then the user
/// can decide to trust that certificate.
bool is_certificate_problem(TlsProblem problem);

/// Return a sentence that explains a problem with a certificate.
/// @param problem  The problem.
/// @param host     The name of the host that the user wants.
std::string problem_text(TlsProblem problem, const std::string& host);

/// The important data of a certificate.
struct CertificateInfo {
  std::string subject;
  std::string issuer;
  std::string names;        ///< The names of the hosts, with commas between them.
  std::string valid_from;   ///< A date, for example 2026-12-31.
  std::string valid_to;
  std::string fingerprint;  ///< The SHA-256 of the certificate, as 64 hexadecimal digits.
};

/// Read a certificate.
/// @param der  The certificate in the DER format.
/// @return An empty result if the data is not a certificate.
CertificateInfo read_certificate(ByteView der);

/// The properties of a secure connection.
struct TlsInfo {
  std::string protocol;  ///< For example TLSv1.3.
  std::string cipher;
  std::string library;   ///< The code that does TLS: Windows or mbedTLS.
  CertificateInfo certificate;  ///< The certificate of the host.
  /// True if the certificate has a problem, but the user trusts it.
  bool trusted_by_user = false;
};

/// The data to continue a TLS session in a new connection to the same host.
/// Each engine has its own type.
class TlsSession {
 public:
  virtual ~TlsSession() = default;
};

/// A personal certificate that the user can select.
struct ClientCertificate {
  std::string name;
  std::string issuer;
  std::string valid_to;
  std::string id;  ///< The value for TlsSettings::client_certificate.
};

/// Return the personal certificates of the user that have a private key. On
/// Windows, smart cards are in this list. It is empty on other systems.
std::vector<ClientCertificate> client_certificates();

/// Return true if the private key in a PEM file needs a password.
/// @param path  The path of the file.
bool key_file_needs_password(const std::string& path);

}  // namespace openpcomm
