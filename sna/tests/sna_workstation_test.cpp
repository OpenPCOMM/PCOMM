// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the 5250 devices in LU 6.2 sessions. The bytes have the form of
// the public manuals SC30-3533, chapters 8 and 13, and GA27-3136.
#include "openpcomm/session5250.h"
#include "openpcomm/sna_workstation.h"
#include "peer_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::words;

namespace {

const std::string kDeviceBind =
    "31 00 13 07 B0 B0 D0 B3  02 02 87 87 82 02  06 02 00 00 00 00 00 00 00 00 23 00 00 "
    "08 D5 C5 E3 4B C8 D6 E2 E3  14 00 08 02 D8 D9 D4 E3 E6 E2 C3 09 04 D5 C5 E3 4B C8 D6 E2 E3 "
    "00 06 D5 C5 E3 4B D7 C3 60 11 01 02 03 04 05 06 07 08 08 D5 C5 E3 4B C8 D6 E2 E3";
const std::string kAttach = "0E 05 02 FF 00 03 D0 00 00 04 30 F0 F6 F6 ";

/// An IBM i host of the tests with one display that has the address 1.
struct ControllerTest {
  ControllerTest() {
    auto memory = std::make_unique<test::MemoryLink>();
    link = memory.get();
    link->longest = 1033;
    node = std::make_shared<Node>(std::make_unique<WorkstationLink>(std::make_unique<FrameCarrier>(std::move(memory)),
                                                                    WorkstationLink::Options{"NET.PC", "NET.HOST"}),
                                  NodeType::Type1);
    connection = std::make_unique<Connection>(
        std::make_unique<SnaLink>(node, static_cast<std::uint8_t>(PathControl3::kFirstUnit + 1)),
        std::make_unique<Session5250>(Session5250::Options{}), false);
    connection->connect();
    run();
  }
  void run() {
    for (int i = 0; i < 6; ++i) {
      connection->run(Connection::Clock::now());
    }
  }
  void receive(const std::string& text) {
    link->input.push_back(bytes(text));
    run();
  }
  /// Return the next message, without the transmission header.
  Bytes next() {
    if (link->output.empty()) {
      return {};
    }
    Bytes out = std::move(link->output.front());
    link->output.pop_front();
    return Bytes(out.begin() + 6, out.end());
  }
  void expect(const std::string& text) { CHECK_EQ(words(next()), words(bytes(text))); }
  /// Accept the BIND of the node, and discard it.
  /// @param address  The address of the session.
  void accept(const std::string& address) {
    const Bytes request = next();
    Unit unit;
    unit.decode(request);
    receive("2F 00 " + address + " 00 01 EB 80 00 " + words(PeerBind::decode(unit.data)->encode_response(unit.data)));
  }
  /// Agree on the number of sessions, and accept the session of the controller.
  void start() {
    accept("01 01");
    expect("0B 90 20  0C 05 02 FF 00 03 D0 00 00 02 06 F1  "
           "00 18 12 10 02 00 00 00 00 00 39 00 01 00 38 00 07 D8 D9 D4 E3 E6 E2 C3");
    receive("2E 00 01 01 00 01 03 90 01  00 18 12 10 0A 00 00 00 00 00 39 00 01 00 38 00 07 D8 D9 D4 E3 E6 E2 C3");
    accept("02 01");
  }

  test::MemoryLink* link;
  std::shared_ptr<Node> node;
  std::unique_ptr<Connection> connection;
};

// The description of a display with the address 1.
const std::string kDisplay =
    "0A 04 01 00 00 00 00 00 00 01  19 10 00 16 11 01 13 00 12 F3 F1 F7 F9 F0 F0 F2 F0 F0 F0 F0 F0 F0 F0 F0 F0 "
    "0B 82 03 10 F1 03 20 01 03 30 01 ";

/// Return true if the display has a session.
bool node_is_bound(const Node& node) { return node.status().units.at(0).bound; }

}  // namespace

TEST(workstation_identifies_itself_as_a_node_of_type_2_1) {
  NodeIdentity identity;
  identity.block = 0x073;
  identity.number = 0x40;
  identity.control_point = "NET.PC";
  const std::string rest = " 00 01 0B 00 00 04 09 00 00 00 00 07 00  "
                           "10 0F 00 0E 11 0C 0B 06 D6 D7 C5 D5 D7 C3 D6 D4 D4  0E 07 F4 D5 C5 E3 4B D7 C3";
  // The first answer starts the exchange, and the next one continues it.
  CHECK_EQ(words(identity.exchange_id(1033)), words(bytes("32 37 07 30 00 40 00 00 B0 88 00 00 00 00 00 00" + rest)));
  Bytes host = identity.exchange_id(1033);
  host[16] = 21;
  const Bytes second = identity.exchange_id(1033, host);
  CHECK_EQ(second[9], 0x84);
  CHECK_EQ(second[16], 21);
  host[9] = 0x8c;
  CHECK_EQ(identity.exchange_id(1033, host)[9], 0x8c);
  identity.end_node = true;
  CHECK_EQ(identity.exchange_id(1033)[9], 0xba);
}

TEST(workstation_tells_the_host_that_a_display_is_on) {
  ControllerTest test;
  test.start();
  test.expect("0B 90 01 " + kAttach + "00 43 12 A0 3C 00 0B 80 00 41 03 8D 00 00 00 00 10 00 32 00 90 " + kDisplay);
}

TEST(workstation_answers_the_question_for_its_products) {
  ControllerTest test;
  test.start();
  test.link->output.clear();
  // The host uses a different identifier, and this side then uses it too.
  test.receive("2E 00 02 01 00 01 0B 90 81 " + kAttach +
               "00 17 12 A1 3C 00 0B 80 00 41 03 8D 00 00 01 23 00 00 06 80 90 02 83");
  test.expect("0B 90 81 " + kAttach + "00 0C 12 A1 3C 00 8B 80 00 41 03 8D");
  test.expect("0B 90 81 " + kAttach + "00 26 12 A1 3C 00 0B 80 00 41 03 8D 00 00 01 23 C0 00 15 00 90 "
              "11 10 00 0E 11 0C 0B 06 D6 D7 C5 D5 D7 C3 D6 D4 D4");
}

TEST(workstation_has_a_5250_session_in_an_lu_6_2_session) {
  ControllerTest test;
  test.start();
  test.link->output.clear();
  test.receive("2D 00 02 03 00 01 6B 80 00 " + kDeviceBind);
  test.next();
  // The activation of the unit, and the BIND of the display session.
  test.receive("2C 00 02 03 00 01 0B 90 01 " + kAttach + "00 0C 12 A0 3D 41 6B 80 00 0D 01 01");
  test.expect("0B 83 81 " + kAttach + "00 11 12 A0 3D 41 EB 80 00 0D 01 01 00 84 80 00 00");
  test.receive("2C 00 02 03 00 02 83 80 00");
  test.receive("2C 00 02 03 00 02 0B 90 81 " + kAttach +
               "00 23 12 A0 3D C1 6B 80 00 31 00 07 07 B0 B0 10 81 00 00 85 85 00 00 07 00 00 00 00 00 00 00 00 00 02 00");
  CHECK(node_is_bound(*test.node));
  test.link->output.clear();
  // The end of the LU 6.2 session also ends the display session.
  test.receive("2D 00 02 03 00 03 6B 80 00 32 01");
  CHECK(!node_is_bound(*test.node));
}
