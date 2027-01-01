// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each link that carries SNA messages.
#pragma once

#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/link.h"

namespace openpcomm::sna {

/// The types of a node (PU) that a host controls.
enum class NodeType : std::uint8_t {
  Type1 = 1,  ///< A controller for 5250 displays and printers.
  Type2 = 2,  ///< A controller for 3270 displays and printers (PU 2.0).
};

/// The number that tells the host which node calls.
struct NodeIdentity {
  NodeType type = NodeType::Type2;
  /// The block number (12 bits) tells the type of the product. X'05D' is the
  /// usual value for a program on a personal computer, and X'045' is a
  /// controller for 5250 devices.
  std::uint16_t block = 0x05d;
  std::uint32_t number = 0;  ///< The identification number (20 bits). The operator of the host gives it.

  /// Return the four bytes of the two numbers.
  std::uint32_t value() const { return static_cast<std::uint32_t>(block & 0xfff) << 20 | (number & 0xfffff); }
  /// Return the data that identifies the node on a link (XID).
  /// @param maximum  The longest part of a message that the node accepts.
  Bytes exchange_id(std::size_t maximum) const;
};

/// A connection of a data link control, for example SDLC. It carries
/// complete parts of messages, in their order and without loss.
class DataLink : public LinkStatus {
 public:
  /// Start the connection.
  virtual void open() = 0;
  /// End the connection.
  virtual void close() = 0;
  /// Do the work that is possible now.
  /// @return The parts of messages that arrived.
  virtual std::vector<Bytes> poll() = 0;
  /// Put a part of a message in the send queue.
  virtual void send(Bytes part) = 0;
  /// Return the longest part that the link can send.
  virtual std::size_t maximum() const = 0;
};

}  // namespace openpcomm::sna
