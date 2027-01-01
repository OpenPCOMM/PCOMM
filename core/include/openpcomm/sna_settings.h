// SPDX-License-Identifier: AGPL-3.0-only
// The settings of a session that uses SNA and not Telnet.
#pragma once

#include <cstdint>
#include <string>

#include "openpcomm/ini_file.h"

namespace openpcomm {

/// The connections that carry SNA.
enum class SnaLinkType : std::uint8_t {
  None,      ///< The session uses Telnet.
  Ethernet,  ///< IEEE 802.2 on the local network.
  Sdlc,      ///< A line of an emulated IBM 3705, which is a TCP connection.
};

/// The node of this computer, its connection and the logical unit (LU) of
/// the session. Sessions with the same node share its connection.
struct SnaSettings {
  SnaLinkType link = SnaLinkType::None;
  /// The local address of the unit, from the definition of the host (LOCADDR).
  int unit = 2;
  /// The identification of the node: IDBLK and IDNUM of the host. Zero is the
  /// usual block number for the type of host.
  int block = 0;
  int number = 0;
  /// The longest part of a message on the connection (MAXDATA). Zero is the
  /// usual length for the type of connection.
  int maximum = 0;
  // Ethernet.
  std::string adapter;       ///< The name of the network adapter.
  std::string host_address;  ///< The address of the host adapter (MAC).
  std::string own_address;   ///< An empty text uses the address of the adapter.
  int host_service = 4;      ///< The service access point (SAP) of the host.
  // SDLC.
  int station = 0xc1;  ///< The address of this station on the line.

  /// Return true if the session uses SNA.
  bool active() const { return link != SnaLinkType::None; }
  bool operator==(const SnaSettings&) const = default;

  /// Return the name of the connection type for the key Link of a profile.
  const char* link_name() const;
  /// Read the settings.
  /// @param file     The profile.
  /// @param section  The section with the other keys.
  /// @param link     The value of the key Link.
  static SnaSettings read(const IniFile& file, const std::string& section, const std::string& link);
  /// Write the settings that changed.
  /// @param old  The settings that the file has.
  void write(IniFile& file, const std::string& section, const SnaSettings& old) const;
};

}  // namespace openpcomm
