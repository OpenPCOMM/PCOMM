// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the nodes that the sessions of the program share.
#include "openpcomm/sna_nodes.h"

#include "test.h"

using namespace openpcomm;
using namespace openpcomm::sna;

namespace {

/// Return the settings of a session.
Profile profile_of(SessionType type, int unit) {
  Profile out;
  out.type = type;
  out.host = "localhost";
  out.port = 37520;
  out.sna.link = SnaLinkType::Sdlc;
  out.sna.unit = unit;
  return out;
}

}  // namespace

TEST(sna_sessions_with_the_same_settings_share_a_node) {
  NodeTable table;
  const auto first = table.make_link(profile_of(SessionType::Display3270, 2));
  {
    const auto second = table.make_link(profile_of(SessionType::Printer3270, 3));
    CHECK_EQ(table.nodes().size(), std::size_t{1});
    CHECK_EQ(table.nodes()[0].node->status().units.size(), std::size_t{2});
    // A 5250 session needs a node of a different type.
    const auto other = table.make_link(profile_of(SessionType::Display5250, 0));
    CHECK_EQ(table.nodes().size(), std::size_t{2});
    CHECK(table.nodes()[1].node->type() == NodeType::Type1);
    CHECK_EQ(host_address(NodeType::Type1, table.nodes()[1].node->status().units[0].address), 0);
  }
  CHECK_EQ(table.nodes().size(), std::size_t{1});
  CHECK_EQ(table.nodes()[0].host, "localhost");
}
