// SPDX-License-Identifier: AGPL-3.0-only
// The settings of a secure connection. A profile keeps them.
#pragma once

#include <cstdint>
#include <string>

namespace openpcomm {

/// When a connection becomes secure.
enum class TlsStart : std::uint8_t {
  Never,      ///< The connection is not secure.
  Immediate,  ///< TLS starts first, usually on a special port such as 992.
  Telnet,     ///< Telnet starts TLS, usually on port 23 (START_TLS).
};

/// The settings of a secure connection.
struct TlsSettings {
  TlsStart start = TlsStart::Never;
  /// The fingerprint of a certificate that the user trusts, although it has
  /// a problem. It is 64 hexadecimal digits or an empty text.
  std::string trusted_certificate = {};
  /// A PEM file with more certificates of issuers, or an empty text.
  std::string issuer_file = {};
  /// The certificate of the user: an empty text for none, `auto`, the
  /// identification of a certificate in the Windows store, or `file:` and
  /// the path of a PEM file with the certificate and its private key.
  std::string client_certificate = {};
  /// True to permit TLS 1.0 and 1.1 for an old host.
  bool old_versions = false;

  bool operator==(const TlsSettings&) const = default;

  /// Return true if the settings ask for a secure connection.
  bool secure() const { return start != TlsStart::Never; }
  /// Return the path of the file with the certificate of the user, or an
  /// empty text if it is not in a file.
  std::string client_file() const {
    constexpr const char* kFile = "file:";
    return client_certificate.starts_with(kFile) ? client_certificate.substr(5) : std::string();
  }
};

}  // namespace openpcomm
