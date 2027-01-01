// SPDX-License-Identifier: AGPL-3.0-only
// The settings of the FTP window. The profile keeps them, but not the password.
#pragma once

#include <cstdint>
#include <string>

#include "openpcomm/ini_file.h"

namespace openpcomm {

/// When the connection to an FTP host becomes secure.
enum class FtpSecurity : std::uint8_t {
  None,      ///< Other computers can read the password and the files.
  Explicit,  ///< The command AUTH TLS starts TLS, usually on port 21.
  Implicit,  ///< TLS starts first, usually on port 990.
};

/// The last values of the FTP window of a session.
struct FtpSettings {
  static constexpr int kPort = 21;
  static constexpr int kImplicitPort = 990;

  std::string host;  ///< The host, or an empty text for the host of the session.
  int port = kPort;
  FtpSecurity security = FtpSecurity::Explicit;
  std::string user;
  /// The fingerprint of a certificate that the user always trusts.
  std::string trusted_certificate;
  std::string folder;  ///< The folder on this computer.

  bool operator==(const FtpSettings&) const = default;

  /// Return the usual port for a type of security.
  static int usual_port(FtpSecurity security) { return security == FtpSecurity::Implicit ? kImplicitPort : kPort; }
  /// Read the settings from a profile.
  static FtpSettings read(const IniFile& file);
  /// Write the settings that are different from the ones in the file.
  void write(IniFile& file) const;
};

}  // namespace openpcomm
