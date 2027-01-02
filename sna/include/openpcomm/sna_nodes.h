// SPDX-License-Identifier: AGPL-3.0-only
// The nodes of the program. Sessions with the same node share its
// connection to the host.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "openpcomm/profile.h"
#include "openpcomm/sna_carrier.h"
#include "openpcomm/sna_gateway.h"

namespace openpcomm::sna {

/// Finds and makes the nodes for the sessions.
class NodeTable {
 public:
  /// One node for the status display.
  struct Entry {
    std::shared_ptr<Node> node;
    SnaSettings settings;  ///< The settings of the first session.
    std::string host;      ///< The address of the host.
  };

  /// Make the connection of a session.
  /// @param profile  The settings. The SNA part must be active.
  std::unique_ptr<Link> make_link(const Profile& profile);
  /// Return the nodes that a session has.
  std::vector<Entry> nodes() const;

 private:
  /// The settings that are different for each node.
  struct Key {
    NodeType type = NodeType::Type2;
    SnaSettings settings;  ///< Without the address of the unit.
    std::string host;
    int port = 0;
    bool operator==(const Key&) const = default;
  };
  struct Item {
    Key key;
    std::weak_ptr<Node> node;
  };
  static Key key_of(const Profile& profile);
  /// Make the link of a node, with LU 6.2 if the settings have it.
  static std::unique_ptr<DataLink> make_data_link(const Key& key);
  /// Make the link for Ethernet or SDLC.
  static std::unique_ptr<DataLink> make_frame_link(const Key& key);
  /// Make the path for the LU 6.2 sessions.
  static std::unique_ptr<Carrier> make_carrier(const Key& key);

  std::vector<Item> items_;
};

/// Return the address of a unit for the user: the one in the definition of
/// the host.
/// @param type     The type of the node.
/// @param address  The address in the node.
int host_address(NodeType type, std::uint8_t address);

}  // namespace openpcomm::sna
