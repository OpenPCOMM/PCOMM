// SPDX-License-Identifier: AGPL-3.0-only
// The message units of SNA: the transmission headers of a peripheral node
// (FID2 and FID3), the request and response header, and the segments.
// Refer to the public manual GA27-3136, "SNA Formats", chapters 3 and 4.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm::sna {

/// The four categories of request and response units.
enum class Category : std::uint8_t {
  Data = 0,         ///< Data of a user, or a service of the network.
  Network = 1,      ///< Network control.
  DataFlow = 2,     ///< Data flow control.
  Session = 3,      ///< Session control.
};

/// The codes for the cause of an error. The high 16 bits are the sense code.
enum Sense : std::uint32_t {
  kNoSense = 0,
  kInterventionRequired = 0x08020000,
  kUnavailableResource = 0x08010000,
  kSessionLimit = 0x08050000,
  kBracketBidReject = 0x08130000,
  kFunctionActive = 0x08150000,
  kReceiverInTransmitMode = 0x081b0000,
  kInvalidSessionParameters = 0x08210000,
  kPresentationSpaceLost = 0x082b0000,
  kLuBusy = 0x082d0000,
  kUnknownLu = 0x08060000,
  kComponentDisconnected = 0x08310000,
  kInvalidParameterAt = 0x08350000,
  kDisconnectedWillNotify = 0x08450000,
  kLengthError = 0x10020000,
  kNotSupported = 0x10030000,
  kInvalidParameter = 0x10050000,
  kSequenceError = 0x20010000,
  kChainingError = 0x20020000,
  kBracketError = 0x20030000,
  kDirectionError = 0x20040000,
  kTrafficReset = 0x20050000,
  kNotReset = 0x20070000,
  kPathFailure = 0x80020000,
  kUnknownDestination = 0x80040000,
  kNoSession = 0x80050000,
  kInvalidFormatId = 0x80060000,
  kSegmentError = 0x80070000,
  kUnitNotActive = 0x80080000,
  kLuNotActive = 0x80090000,
};

/// The addresses of a session at one node. Each session has one pair.
struct SessionAddress {
  std::uint8_t local = 0;     ///< The address of the unit in this node.
  std::uint8_t partner = 0;   ///< The address that the partner uses. Zero is the control point.
  bool assigned_by_other = false;  ///< ODAI: which node of the two selected the addresses.
  auto operator<=>(const SessionAddress&) const = default;
};

/// One message: a request or a response, with its two headers.
struct Unit {
  SessionAddress address;
  std::uint16_t sequence = 0;  ///< The number of a request, or an identifier.
  bool expedited = false;      ///< The message goes before the normal ones.

  bool response = false;
  Category category = Category::Data;
  bool formatted = false;      ///< FI: the data starts with a header, or is not text.
  bool first = true;           ///< BCI: the first element of a chain.
  bool last = true;            ///< ECI: the last element of a chain.
  bool definite1 = false;      ///< DR1I.
  bool definite2 = false;      ///< DR2I.
  /// A request: answer only an error (ERI). A response: it tells an error (RTI).
  bool exception = false;
  bool larger_window = false;  ///< RLWI.
  bool queued = false;         ///< QRI.
  bool pacing = false;         ///< PI.
  bool begin_bracket = false;
  bool end_bracket = false;
  bool change_direction = false;
  bool alternate_code = false;
  bool conditional_end = false;  ///< CEBI, only for LU 6.2.
  std::optional<std::uint32_t> sense;
  Bytes data;                  ///< The request or response unit, without the sense data.

  /// Return true if the partner must always answer this request.
  bool wants_response() const { return (definite1 || definite2) && !exception; }
  /// Return true if the partner can answer an error of this request.
  bool permits_response() const { return definite1 || definite2; }

  /// Make the response to this request.
  /// @param cause  The sense data of an error, or kNoSense.
  /// @return A response with the same number and the same form. Its data is
  ///         the code of the request, as the architecture tells.
  Unit make_response(std::uint32_t cause = kNoSense) const;

  /// Write the response header, the sense data and the data.
  Bytes encode() const;
  /// Read the message from the bytes after the transmission header.
  /// @return False if it is too short.
  bool decode(ByteView bytes);
};

/// Make a request.
/// @param address   The session.
/// @param category  The category.
/// @param data      The request unit.
Unit make_request(SessionAddress address, Category category, Bytes data);

/// Path control: change the messages to the parts that go on a link, and
/// join the parts that arrive. A derived class has the form of the
/// transmission header.
class PathControl {
 public:
  virtual ~PathControl() = default;

  /// Write a message with its transmission header.
  /// @param unit     The message.
  /// @param maximum  The longest part that the link accepts.
  /// @return One or more parts, in their order.
  std::vector<Bytes> split(const Unit& unit, std::size_t maximum) const;

  /// The result of a part.
  struct Received {
    std::optional<Unit> unit;           ///< The message, if it is complete.
    std::uint32_t error = kNoSense;     ///< The cause, if the part is not correct.
  };
  /// Use a part from the link.
  /// @param part  The transmission header and its data.
  Received join(ByteView part);
  /// Forget the incomplete messages.
  void reset() { waiting_.clear(); }

 protected:
  /// @param format  The number of the format (FID), in the high four bits.
  /// @param size    The length of the header.
  PathControl(std::uint8_t format, std::size_t size) : format_(format), size_(size) {}

  /// Write the part of the header after byte 0.
  virtual void write_address(const Unit& unit, Bytes& out) const = 0;
  /// Read the address and the sequence number of a header.
  /// @param header  The complete header.
  /// @param unit    Gets the values.
  virtual void read_address(ByteView header, Unit& unit) const = 0;

 private:
  /// The flow of a message. The expedited messages can arrive between the
  /// parts of a normal one.
  using Flow = std::pair<SessionAddress, bool>;
  struct Waiting {
    std::uint16_t sequence = 0;
    Bytes data;
  };
  std::uint8_t format_;
  std::size_t size_;
  std::map<Flow, Waiting> waiting_;
};

/// The header of a node of type 2: one byte for each address, and a
/// sequence number.
class PathControl2 : public PathControl {
 public:
  PathControl2() : PathControl(0x20, 6) {}

 protected:
  void write_address(const Unit& unit, Bytes& out) const override;
  void read_address(ByteView header, Unit& unit) const override;
};

/// The header of a node of type 1: one byte for the session, and no number.
/// Each unit can have one session with an application.
class PathControl3 : public PathControl {
 public:
  /// The addresses of the units start here, and the node has the address 0.
  static constexpr std::uint8_t kFirstUnit = 0x40;

  PathControl3() : PathControl(0x30, 2) {}

 protected:
  void write_address(const Unit& unit, Bytes& out) const override;
  void read_address(ByteView header, Unit& unit) const override;
};

}  // namespace openpcomm::sna
