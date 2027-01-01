// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the dependent LU requester. The bytes have the form of the
// public manual GA27-3136-20: the variables X'12C1' and X'1500', and the
// control vectors X'0E', X'46', X'51' and X'60'.
#include "openpcomm/session3270.h"
#include "openpcomm/sna_dlur.h"
#include "peer_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::words;

namespace {

/// Return the BIND of the server for its session with this node.
/// @param mode  The name of the session properties.
std::string server_bind(const std::string& mode) {
  PeerBind bind;
  bind.primary = "NET.HOST";
  bind.secondary = "NET.PC";
  bind.mode = mode;
  bind.adaptive = false;
  bind.procedure = {{1, 2, 3, 4, 5, 6, 7, 8}, "NET.HOST"};
  return words(bind.encode());
}

const std::string kAttach = "0E 05 02 FF 00 03 D0 00 00 04 22 F0 F0 F6 ";

/// A host with a server (DLUS), and a display on the unit 2.
struct RequesterTest : test::SessionTest {
  explicit RequesterTest(bool control_sessions = false) {
    DlurLink::Options options{"NET.PC", "NET.HOST", {}, control_sessions};
    options.identity.number = 0x12345;
    connect(std::make_unique<DlurLink>(make_carrier(), options), NodeType::Type2, 2,
            std::make_unique<Session3270>(Session3270::Options{}));
  }
  /// Send a message in a record of the server.
  /// @param part     The message with its header.
  /// @param vectors  The vectors after it.
  void tell(const std::string& part, const std::string& vectors = "") {
    Bytes data;
    append16(data, static_cast<int>(bytes(part).size() + 2));
    append(data, bytes(part));
    append(data, bytes("13 60 09 08 07 06 05 04 03 02 08 D5 C5 E3 4B C8 D6 E2 E3"));
    append(data, bytes(vectors));
    receive("2C 00 01 01 00 01 0B 90 81 " + kAttach + words(make_record(0x1500, data)));
  }
  /// Return the next message that goes to the server, and its vectors.
  std::pair<Bytes, Bytes> next_record() {
    const Bytes all = next();
    const std::size_t start = 3 + 14 + 4;
    if (all.size() < start + 2) {
      return {};
    }
    const ByteView data = ByteView(all).subspan(start);
    const auto length = static_cast<std::size_t>(read16(data, 0));
    return {Bytes(data.begin() + 2, data.begin() + static_cast<std::ptrdiff_t>(length)),
            Bytes(data.begin() + static_cast<std::ptrdiff_t>(length), data.end())};
  }
  /// Do the activation of the node and of the unit NET.LU2.
  void activate() {
    accept("01 01");
    // The server permits more than one message.
    receive("2F 00 01 01 00 00 83 01 00 00 00 10");
    receive("2D 00 01 01 00 01 6B 80 00 " + server_bind("CPSVRMGR"));
    receive("2C 00 01 01 00 01 4B 90 01 04 00 06 00 00");
    link->output.clear();
    tell("2D 00 00 00 00 01 6B 80 00 11 02 05 00 00 00 00 01");
    tell("2D 00 02 00 00 01 6B 80 00 0D 82 01 0E 08 F3 D5 C5 E3 4B D3 E4 F2");
  }
};

// A BIND for a display of 24 by 80 from NET.APPL to NET.LU2, with the
// identifier of the procedure.
const std::string kDisplayBind =
    "31 01 03 03 B1 90 30 82 00 00 85 87 00 00 02 00 00 00 00 00 18 50 18 50 7E 00 00 "
    "08 D5 C5 E3 4B C1 D7 D7 D3 00 00 07 D5 C5 E3 4B D3 E4 F2 60 11 01 02 03 04 05 06 07 08 08 D5 C5 E3 4B C8 D6 E2 E3";

}  // namespace

TEST(dlur_asks_the_server_for_the_activation) {
  RequesterTest test;
  const PeerBind bind = test.accept("01 01");
  CHECK_EQ(bind.mode, "CPSVRMGR");
  CHECK_EQ(bind.class_of_service, "SNASVCMG");
  const auto [part, vectors] = test.next_record();
  CHECK_EQ(words(part), words(bytes("2C 00 00 00 00 01 0B 80 00 41 02 3E 00 00 10")));
  const auto find = [&](std::uint8_t key) {
    const auto found = find_vector(vectors, VectorForm::LengthFirst, key);
    return found ? words(Bytes(found->begin(), found->end())) : "";
  };
  CHECK_EQ(find(0x60).substr(24), words(bytes("06 D5 C5 E3 4B D7 C3")));
  CHECK_EQ(find(0x51), words(bytes("01 01 00 00 00 00 00 18 00 00 00 00")));
  CHECK_EQ(find(0x46), words(bytes("07 91 C9 D5 E3 D7 E4 06 92 05 D1 23 45 08 93 D5 C5 E3 4B D7 C3")));
}

TEST(dlur_starts_the_control_point_sessions_first) {
  RequesterTest test(true);
  const PeerBind bind = test.accept("01 01");
  CHECK_EQ(bind.mode, "CPSVCMG");
  CHECK(bind.network_priority);
  test.expect("0B 91 20 0E 05 02 FF 00 03 D0 00 00 04 22 F0 F0 F1 00 0C 12 C1 00 00 00 00 80 80 00 00");
  // The network node starts its own session, and gets the functions also.
  test.receive("2D 00 01 01 00 01 6B 80 00 " + server_bind("CPSVCMG"));
  test.next();
  test.receive("2C 00 01 01 00 01 0B 90 20 0E 05 02 FF 00 03 D0 00 00 04 22 F0 F0 F1 "
               "00 0C 12 C1 00 00 00 00 FC 84 00 00");
  test.expect("03 90 01 00 0C 12 C1 00 00 00 00 80 80 00 00");
  CHECK_EQ(test.next().size(), std::size_t{0});
  // The answer on the session of this side starts the requester.
  test.receive("2E 00 01 01 00 01 03 90 01 00 0C 12 C1 00 00 00 00 FC 84 00 00");
  CHECK_EQ(test.accept("02 01").mode, "CPSVRMGR");
}

TEST(dlur_bind_has_the_route) {
  CHECK_EQ(words(make_route(21, "NET.HOST")),
           words(bytes("01 01 0F 46 0D 80 15 08 D5 C5 E3 4B C8 D6 E2 E3 00")));
}

TEST(dlur_answers_the_control_point_in_records) {
  RequesterTest test;
  test.activate();
  auto [part, vectors] = test.next_record();
  CHECK_EQ(words(part), words(bytes("2D 00 00 00 00 01 EB 80 00 11 02 40 40 40 40 40 40 40 40")));
  // The identifier is the one of the server.
  CHECK_EQ(words(vectors), words(bytes("13 60 09 08 07 06 05 04 03 02 08 D5 C5 E3 4B C8 D6 E2 E3")));
  std::tie(part, vectors) = test.next_record();
  CHECK_EQ(words(part), words(bytes("2D 00 00 02 00 01 EB 80 00 0D 02 01 00 85 80 00 00 0C 06 03 00 01 00 00 00")));
}

TEST(dlur_has_the_sessions_of_applications_on_the_path) {
  RequesterTest test;
  test.activate();
  test.link->output.clear();
  test.receive("2D 00 05 07 00 01 6B 80 00 " + kDisplayBind);
  const Bytes answer = test.next();
  CHECK_EQ(words(Bytes(answer.begin(), answer.begin() + 4)), "eb 80 00 31");
  test.receive("2D 00 05 07 00 02 6B 80 00 A0");
  test.expect("EB 80 00 A0");
  // The application writes a text on the display.
  test.receive("2C 00 05 07 00 01 03 80 C0 F5 C2 C8 C9");
  test.run();
  CHECK_EQ(test::screen_text(test.connection->session().screen(), 1, 1, 2), "HI");
  test.receive("2D 00 05 07 00 03 6B 80 00 32 01");
  test.link->output.pop_back();
  CHECK(!test.node->status().units.at(0).bound);
  // The unit is not in this node, thus the answer is an UNBIND.
  test.link->output.clear();
  std::string other = kDisplayBind;
  other.replace(other.find("D3 E4 F2"), 8, "D3 E4 F3");
  test.receive("2D 00 05 08 00 01 6B 80 00 " + other);
  CHECK_EQ(words(test.next()).substr(0, 29), "6b 80 00 32 fe 08 06 00 00 35");
}
