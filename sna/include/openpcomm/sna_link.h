// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each link that carries SNA messages.
#pragma once

#include <string>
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
  /// The complete name of the node, for example NET.NAME. A node with a name
  /// is of type 2.1, and its units can have sessions with each other node.
  std::string control_point{};
  /// True for an end node of an APPN network. It has sessions with the
  /// control point of its network node.
  bool end_node = false;
  bool balanced = false;  ///< The link is not SDLC: the two sides can always send.
  /// The node tells when its part of the exchange is complete. This is
  /// necessary on a network that can lose the last message.
  bool tells_end = false;
  Bytes start_vectors{};    ///< More vectors for the first message of the exchange.
  Bytes proceed_vectors{};  ///< More vectors for the other messages.

  /// Return true if the node is of type 2.1.
  bool is_peer() const { return !control_point.empty(); }
  /// Return the data that identifies the node on a link (XID).
  /// @param maximum   The longest part of a message that the node accepts.
  /// @param received  The identification of the host, or nothing. A node of
  ///                  type 2.1 does one more step for each one.
  Bytes exchange_id(std::size_t maximum, ByteView received = {}) const;
  /// Return the number of the connection from the identification of the host,
  /// or zero.
  static int group_of(ByteView received);
  /// Return true if the identification of the host tells that the host
  /// selected the roles of the two nodes and the number of the connection.
  static bool is_complete(ByteView received);

 private:
  Bytes exchange_peer_id(std::size_t maximum, ByteView received) const;
};

/// Return the vector that tells the name of this program.
Bytes product_identifier();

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
  /// Return the number of the connection (transmission group) that the host
  /// selected, or zero.
  virtual int group() const { return 0; }
  /// Return true if the host activates the node with a message. If not, the
  /// node is active when the link is open.
  virtual bool activates_node() const { return true; }
  /// Learn that a unit has a user now, or has none.
  /// @param address  The local address of the unit.
  virtual void on_unit(std::uint8_t address, bool on, bool printer) {
    static_cast<void>(address);
    static_cast<void>(on);
    static_cast<void>(printer);
  }
};

}  // namespace openpcomm::sna
