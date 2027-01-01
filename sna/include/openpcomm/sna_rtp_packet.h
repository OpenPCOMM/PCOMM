// SPDX-License-Identifier: AGPL-3.0-only
// The packets of the Rapid Transport Protocol (RTP) of High-Performance
// Routing (HPR).
// Refer to the public manual GA27-3136-20, "SNA Formats", chapter 2.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm::sna::rtp {

/// One end of a transport connection.
struct Endpoint {
  std::string control_point;   ///< The complete name of its node, for example NET.NAME.
  Bytes identifier;            ///< The label of the part of the node (NCE).
  std::uint32_t instance = 0;  ///< A number that is new after each start of the node.
  bool operator==(const Endpoint&) const = default;
};

/// The types of the optional segments of a packet.
enum class SegmentType : std::uint8_t {
  Setup = 0x0d,
  Status = 0x0e,
  Signal = 0x0f,      ///< A signal between the users of the connection.
  Identifier = 0x10,  ///< The identifier that the partner must use.
  Fault = 0x12,
  Switching = 0x14,   ///< The path to this side.
  Rate = 0x22,        ///< The control of the speed (ARB).
};

/// An optional segment. Each segment has a multiple of four bytes.
struct Segment {
  SegmentType type{};
  Bytes data;  ///< The complete segment, with its length and its type.

  /// Make a segment.
  /// @param type  The type.
  /// @param body  The data after the first two bytes.
  static Segment make(SegmentType type, ByteView body);
  /// Return the data after the first two bytes.
  ByteView body() const { return ByteView(data).subspan(2); }
};

/// The signals between the users of a connection.
enum class Signal : std::uint16_t { AsksEnd = 0x0001, Accepts = 0x8000, Refuses = 0x8004 };

/// The state of the receiver (STATUS).
struct Status {
  bool gap = false;            ///< A part of the data is missing.
  std::uint16_t number = 0;    ///< The number of this status.
  std::uint16_t answers = 0;   ///< The number of the last status of the other side.
  std::uint32_t received = 0;  ///< The receiver has each byte before this one.
  /// The parts after the first gap that the receiver has. The second number
  /// is the one of the first byte after the part.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> spans;

  Segment encode() const;
  static std::optional<Status> decode(const Segment& segment);
};

/// A message of the control of the speed (ARB).
struct Rate {
  enum class Type : std::uint8_t { Setup = 0, Reply = 1, Request = 2, RequestAndReply = 3 };
  /// What the sender must do with its speed.
  enum class Action : std::uint8_t { Normal = 0, Restraint = 1, Slowdown1 = 2, Slowdown2 = 3, Critical = 4 };
  Type type = Type::Request;
  Action action = Action::Normal;
  /// A setup has the two limits of the delay in microseconds, the speed of
  /// the path in Kbps, and the time for 1200 bits in microseconds. The
  /// others have the interval of the sender, and the speed of the receiver.
  std::array<std::uint32_t, 4> fields{};

  bool asks() const { return type == Type::Request || type == Type::RequestAndReply; }
  bool replies() const { return type == Type::Reply || type == Type::RequestAndReply; }
  Segment encode() const;
  static std::optional<Rate> decode(const Segment& segment);
};

/// Return the segment that starts a connection.
/// @param topic   The data of the vector X'28', which tells the use.
/// @param target  The part of the other node.
Segment make_setup(ByteView topic, const Endpoint& target);
/// Return the topic in a setup segment.
Bytes topic_of(const Segment& setup);

/// A packet, without the header of the network layer.
struct Packet {
  /// This bit of the identifier is set if the sender selected it.
  static constexpr std::uint64_t kSenderSelected = std::uint64_t{1} << 63;
  /// The length of the header without segments.
  static constexpr std::size_t kHeader = 20;

  std::uint64_t connection = 0;  ///< The identifier of the connection (TCID).
  bool first = false;            ///< The data is the start of a message.
  bool last = false;             ///< The data is the end of a message.
  bool asks_status = false;
  bool at_once = false;          ///< The sender must get the status at once.
  bool ends = false;             ///< This is the last message of the connection.
  std::optional<Endpoint> source;
  std::vector<Segment> segments;
  std::uint32_t sequence = 0;    ///< The number of the first byte of the data.
  Bytes data;

  /// Return the first segment of a type, or nullptr.
  const Segment* find(SegmentType type) const;
  Bytes encode() const;
  static std::optional<Packet> decode(ByteView bytes);
};

/// Add bytes of zero until the length is a multiple of four.
void align(Bytes& out);
/// Find a vector in a list where each vector starts at a multiple of four.
/// @param data   The bytes. The start is at a multiple of four.
/// @param start  The position of the first vector.
std::optional<ByteView> find_aligned(ByteView data, std::size_t start, std::uint8_t key);

}  // namespace openpcomm::sna::rtp
