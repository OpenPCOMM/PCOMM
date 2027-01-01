// SPDX-License-Identifier: AGPL-3.0-only
// The messages of Multiprotocol Transport Networking (MPTN, or AnyNet) that
// carry SNA sessions on TCP/IP. Refer to the public specifications C521 and
// C522 of X/Open, "XMPTN: Access Node", chapter 10, and "XMPTN: Data
// Formats", chapters 3, 4, 5 and 8.
#pragma once

#include <map>
#include <optional>
#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm::sna::mptn {

/// The port for TCP and for UDP.
inline constexpr int kPort = 397;

/// The first byte of each message on a connection.
enum class Header : std::uint8_t {
  Record = 0x00,        ///< A complete message, or its last segment.
  Expedited = 0x01,
  ExpeditedAnswer = 0x03,
  End = 0x10,           ///< The end of the session, with the UNBIND.
  Segment = 0x20,       ///< A segment that is not the last one.
};

/// The commands.
enum class CommandType : std::uint8_t {
  Connect = 0x80,    ///< Starts a connection.
  Expedited = 0x83,  ///< Carries expedited data in a datagram.
  Alive = 0x84,      ///< Asks if the other node operates.
};

/// The optional fields of the commands.
namespace field {
inline constexpr std::uint8_t kServiceMode = 0x05, kData = 0x0a, kCharacteristics = 0x18, kCompensations = 0x19,
                              kOptionalCompensations = 0x1a, kNodeStart = 0x1c, kDiagnostics = 0xf0;
}  // namespace field

/// Return an address.
/// @param family  The qualifier: X'0B' for SNA, X'02' for IP.
/// @param node    The address of the node.
/// @param local   The address in the node, for example the port.
Bytes make_address(std::uint8_t family, ByteView node, ByteView local = {});
/// Return the address for the name of a unit (NET.NAME).
Bytes unit_address(const std::string& name);
/// Return the name of a unit in an address, or an empty text.
std::string unit_name(ByteView address);

/// The part that is the same for the commands and their responses.
struct Command {
  CommandType type = CommandType::Connect;
  bool response = false;
  bool negative = false;

  // Only MPTN_Connect.
  Bytes destination;  ///< The address of the unit that accepts the connection.
  std::uint32_t maximum_record = 0;
  std::map<std::uint8_t, Bytes> fields;  ///< The optional fields.

  // Only MPTN_DG_OOB_Data.
  std::uint16_t number = 0;         ///< The number of the expedited message.
  Header header = Header::Expedited;
  Bytes data;                       ///< The message.

  // MPTN_Connect and MPTN_DG_OOB_Data.
  Bytes source;  ///< The address of the unit that started the connection.
  Bytes suffix;  ///< Makes the connection unique for the source.

  // Only MPTN_DG_KEEPALIVE_Hdr: the two addresses.
  Bytes nodes;

  /// Write the command with the length of the record before it.
  Bytes encode() const;
  /// Read a command.
  /// @param record  The bytes with the length of the record.
  /// @return Nothing if the command is not correct.
  static std::optional<Command> decode(ByteView record);
};

/// Write a message for a connection, with its length and its header.
Bytes make_record(Header header, ByteView data);
/// Take the next record from the bytes of a connection.
/// @param input   The bytes. This function removes the record.
/// @param record  Gets the record with its length.
/// @return False if the length is not permitted.
bool take_record(Bytes& input, std::optional<Bytes>& record);

}  // namespace openpcomm::sna::mptn
