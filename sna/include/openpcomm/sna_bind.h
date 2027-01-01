// SPDX-License-Identifier: AGPL-3.0-only
// The names of an SNA network, its control vectors, and the BIND of a
// session between two programs (LU 6.2).
// Refer to the public manual GA27-3136-20, "SNA Formats", chapters 6, 8 and 9.
#pragma once

#include <array>
#include <optional>
#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm::sna {

/// Return a name in EBCDIC.
/// @param name  A name with letters, digits and periods.
Bytes to_ebcdic(const std::string& name);
/// Return a name from EBCDIC, without the spaces at its end.
std::string from_ebcdic(ByteView name);
/// Return true if a text is a complete name, for example NETID.NAME. Each
/// of its two parts has one to eight characters.
bool is_network_name(const std::string& name);

/// The codes of the control vectors that the program uses.
namespace vector {
inline constexpr std::uint8_t kNetworkName = 0x0e, kProductSet = 0x10, kRoute = 0x2b, kClassOfService = 0x2c,
                              kSenseData = 0x35, kGroupDescriptor = 0x46, kRequesterCapabilities = 0x51,
                              kProcedure = 0x60, kHprCapabilities = 0x61, kSessionAddress = 0x62;
}  // namespace vector

/// The order of the first two bytes of a control vector.
enum class VectorForm : std::uint8_t {
  KeyFirst,     ///< The key, and then the length of the data.
  LengthFirst,  ///< The length with these two bytes, and then the key.
};

/// Add a control vector to a message.
/// @param out   The message.
/// @param form  The order of the first two bytes.
/// @param key   The key.
/// @param data  The data of the vector.
void append_vector(Bytes& out, VectorForm form, std::uint8_t key, ByteView data);
/// Find a control vector.
/// @param vectors  The vectors, one after the other.
/// @return The data of the first vector with the key, or no value.
std::optional<ByteView> find_vector(ByteView vectors, VectorForm form, std::uint8_t key);

/// The identifier of a procedure. It is different for each procedure in the
/// complete network.
struct ProcedureId {
  std::array<std::uint8_t, 8> number{};
  std::string control_point;  ///< The name of the node that made the number.
  bool operator==(const ProcedureId&) const = default;

  /// Make a new identifier.
  /// @param control_point  The name of this node.
  static ProcedureId make(const std::string& control_point);
  /// Return the data of the control vector X'60'.
  Bytes encode() const;
  /// Read the data of the control vector X'60'.
  static std::optional<ProcedureId> decode(ByteView data);
};

/// A BIND for a session between two programs, or its response.
struct PeerBind {
  std::string primary;            ///< The unit that sends the BIND.
  std::string secondary;
  std::string mode;               ///< The name of the session properties.
  std::string class_of_service;   ///< The name for the selection of the route, or empty.
  bool network_priority = false;  ///< The session goes before all others.
  ProcedureId procedure;
  bool adaptive = true;           ///< The size of the pacing window can change.
  int secondary_window = 0;       ///< The fixed window of the data to the primary unit.
  int primary_window = 0;         ///< The fixed window of the data to the secondary unit.
  std::size_t send_size = 1024;   ///< The longest request unit of the secondary unit.
  std::size_t receive_size = 1024;  ///< The longest request unit of the primary unit.
  bool parallel = true;           ///< The two units can have more than one session.
  Bytes route;                    ///< The data of the control vector X'2B', or empty.

  /// Return the request unit of a BIND.
  Bytes encode() const;
  /// Return the request unit of the positive response to a BIND.
  /// @param request  The BIND.
  Bytes encode_response(ByteView request) const;
  /// Read a BIND or its response.
  /// @param unit  The request unit, from its code X'31'.
  /// @return No value if the session is not of the type LU 6.2, or not correct.
  static std::optional<PeerBind> decode(ByteView unit);

  /// Return the name of the secondary unit in a BIND of each type, or an
  /// empty text.
  static std::string secondary_name(ByteView unit);
  /// Return the identifier in a BIND of each type, or no value.
  static std::optional<ProcedureId> procedure_of(ByteView unit);
};

/// Add the session address of High-Performance Routing to a response.
/// @param request   The BIND.
/// @param response  The positive response. It can have only its first byte.
/// @param address   The address that the primary unit must use.
Bytes add_session_address(ByteView request, ByteView response, std::uint64_t address);
/// Return the session address in the response to a BIND, or no value.
std::optional<std::uint64_t> session_address_of(ByteView response);

/// Return the request unit that ends a session, or refuses an extended BIND.
/// @param procedure  The identifier from the BIND.
/// @param cause      The sense data of an error, or kNoSense.
Bytes make_unbind(const ProcedureId& procedure, std::uint32_t cause);

/// Return the data of the vector X'2B' for a route with one connection.
/// @param group    The number of the connection.
/// @param partner  The complete name of the node at its other end.
Bytes make_route(int group, const std::string& partner);

/// Return the notation "mantissa and exponent" for a length. The result is
/// the largest one that is not longer than the length.
std::uint8_t encode_size(std::size_t size);

}  // namespace openpcomm::sna
