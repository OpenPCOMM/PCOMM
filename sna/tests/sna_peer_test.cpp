// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the sessions between programs (LU 6.2). The bytes have the form
// of the public manuals GA27-3136-20, chapters 5, 6, 11 and 12, and
// SC31-6808, chapter 6.1.
#include "peer_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::PeerTest;
using test::words;

namespace {

// The identifier of the procedure in a BIND of the host, and its name.
const std::string kProcedure = "60 11 01 02 03 04 05 06 07 08 08 D5 C5 E3 4B C8 D6 E2 E3";
const std::string kHostBind =
    "31 00 13 07 B0 B0 D0 B3  02 02 87 87 82 02  06 02 00 00 00 00 00 00 00 00 23 00 00 "
    "08 D5 C5 E3 4B C8 D6 E2 E3  14 00 08 02 D8 D9 D4 E3 E6 E2 C3 09 04 D5 C5 E3 4B C8 D6 E2 E3 "
    "00 06 D5 C5 E3 4B D7 C3 " + kProcedure;

/// A session that the host started.
struct PeerSessionTest : PeerTest {
  PeerSessionTest() {
    receive("2D 00 01 01 00 01 6B 80 00 " + kHostBind);
    link->output.clear();
  }
};

}  // namespace

TEST(peer_bind_has_the_bytes_of_the_manual) {
  PeerBind bind;
  bind.primary = "NET.PC";
  bind.secondary = "NET.HOST";
  bind.mode = "QRMTWSC";
  bind.class_of_service = "#CONNECT";
  bind.adaptive = false;
  bind.procedure = {{1, 2, 3, 4, 5, 6, 7, 8}, "NET.PC"};
  const Bytes unit = bind.encode();
  CHECK_EQ(words(unit),
           words(bytes("31 00 13 07 B0 B0 D0 B3  00 00 87 87 80 00  06 02 00 00 00 00 00 00 00 00 23 00 00 "
                       "06 D5 C5 E3 4B D7 C3  12 00 08 02 D8 D9 D4 E3 E6 E2 C3 07 04 D5 C5 E3 4B D7 C3 "
                       "00 08 D5 C5 E3 4B C8 D6 E2 E3 2C 0A 01 08 7B C3 D6 D5 D5 C5 C3 E3 "
                       "60 0F 01 02 03 04 05 06 07 08 06 D5 C5 E3 4B D7 C3")));
  const auto read = PeerBind::decode(unit);
  CHECK(read.has_value());
  CHECK_EQ(read->primary, "NET.PC");
  CHECK_EQ(read->secondary, "NET.HOST");
  CHECK_EQ(read->mode, "QRMTWSC");
  CHECK_EQ(read->class_of_service, "#CONNECT");
  CHECK(read->procedure == bind.procedure);
  CHECK_EQ(read->send_size, std::size_t{1024});
  CHECK(!PeerBind::decode(bytes("31 00 03 03 B1 90 30 80")));
}

TEST(peer_bind_size_is_mantissa_and_exponent) {
  CHECK_EQ(encode_size(1024), 0x87);
  CHECK_EQ(encode_size(1033 - 9), 0x87);
  CHECK_EQ(encode_size(256), 0x85);
  CHECK_EQ(encode_size(1484), 0xb7);
}

TEST(peer_session_sends_a_message_in_its_first_bracket) {
  PeerTest test;
  test.start("QRMTWSC", {bytes("30 F0 F6 F6"), make_record(0x12a0, bytes("01 02"))});
  // The session starts in a bracket, thus there is no begin bracket.
  test.expect("2E 00 01 01 00 01  0B 91 01  0E 05 02 FF 00 03 D0 00 00 04 30 F0 F6 F6  00 06 12 A0 01 02");
  // The second message starts a new bracket, and the window of two permits it.
  test.node->send("QRMTWSC", {bytes("06 F1"), make_record(0x12a0, bytes("03"))});
  test.expect("2E 00 01 01 00 02  0B 90 81  0C 05 02 FF 00 03 D0 00 00 02 06 F1  00 05 12 A0 03");
  // The third one waits for the pacing response.
  test.node->send("QRMTWSC", {bytes("06 F1"), make_record(0x12a0, bytes("04"))});
  test.expect("");
  test.receive("2E 00 01 01 00 01  83 01 00");
  test.expect("2E 00 01 01 00 03  0B 91 81  0C 05 02 FF 00 03 D0 00 00 02 06 F1  00 05 12 A0 04");
}

TEST(peer_session_without_work_ends_its_first_bracket) {
  struct User : PeerSessionUser {
    void transmit(Unit unit) override { CHECK_EQ(words(unit.encode()), words(bytes("4B 90 01 04 00 06 00 00"))); }
    Program* on_attach(PeerSession&, ByteView) override { return nullptr; }
  } user;
  PeerSession session({1, 1, true}, PeerBind{}, true, user);
  session.begin();
  CHECK(session.idle());
}

TEST(peer_session_waits_if_the_host_starts_at_the_same_time) {
  struct User : PeerSessionUser {
    void transmit(Unit unit) override { sent.push_back(words(unit.encode())); }
    Program* on_attach(PeerSession&, ByteView) override { return &log; }
    std::deque<std::string> sent;
    test::PeerLog log;
  } user;
  PeerBind bind;
  bind.adaptive = false;
  PeerSession session({1, 1, false}, bind, false, user);
  const auto receive = [&](int sequence, const std::string& text) {
    Unit unit;
    unit.decode(bytes(text));
    unit.sequence = static_cast<std::uint16_t>(sequence);
    session.receive(unit);
  };
  const std::string bid = words(bytes("0B 82 81  0B 05 02 FF 00 03 D0 00 00 01 AA  00 05 12 A0 01"));
  receive(1, "4B 90 01 04 00 06 00 00");
  session.send({bytes("AA"), make_record(0x12a0, bytes("01"))});
  CHECK_EQ(user.sent.back(), bid);
  // The host wins, and its conversation goes first.
  receive(2, "0B 90 81  0B 05 02 FF 00 03 D0 00 00 01 BB  00 05 12 A0 02");
  CHECK_EQ(user.log.next(), "record 4768 02");
  CHECK_EQ(user.log.next(), "end 0");
  CHECK_EQ(user.sent.size(), std::size_t{1});
  receive(1, "87 90 00 08 13 00 00");
  CHECK_EQ(user.sent.size(), std::size_t{2});
  CHECK_EQ(user.sent.back(), bid);
  CHECK(!session.idle());
  receive(2, "83 80 00");
  CHECK(session.idle());
}

TEST(peer_session_answers_a_bind_of_the_host) {
  PeerTest test;
  test.receive("2D 00 01 01 00 01 6B 80 00 " + kHostBind);
  test.expect("2D 00 01 01 00 01 EB 80 00  31 00 13 07 B0 B0 D0 B3  02 02 87 87 82 02  "
              "06 02 00 00 00 00 00 00 00 00 23 00 00 00  "
              "12 00 08 02 D8 D9 D4 E3 E6 E2 C3 07 05 D5 C5 E3 4B D7 C3  00 00 " + kProcedure);
  // A conversation of the host in the first bracket, which ends at once.
  test.receive("2C 00 01 01 00 01  0B 91 01  0A 05 02 FF 00 03 D0 00 00 00  00 06 12 A0 C1 C2");
  test.expect("2C 00 01 01 00 01  83 01 00");
  CHECK_EQ(test.log.next(), "attach ");
  CHECK_EQ(test.log.next(), "record 4768 c1 c2");
  CHECK_EQ(test.log.next(), "end 0");
}

TEST(peer_session_refuses_the_name_of_an_other_unit) {
  PeerTest test;
  std::string bind = kHostBind;
  bind.replace(bind.find("D5 C5 E3 4B D7 C3"), 17, "D5 C5 E3 4B D7 C4");
  test.receive("2D 00 01 01 00 01 6B 80 00 " + bind);
  test.expect("2D 00 01 01 00 00 6B 80 00  32 FE 08 06 00 00  35 04 08 06 00 00 " + kProcedure);
}

TEST(peer_session_gives_the_turn) {
  PeerSessionTest test;
  test.receive("2C 00 01 01 00 01  0B 90 20  0C 05 02 FF 00 03 D0 00 00 02 AA BB  00 05 12 A0 01");
  CHECK_EQ(test.log.next(), "attach aa bb");
  CHECK_EQ(test.log.next(), "record 4768 01");
  CHECK_EQ(test.log.next(), "turn");
  // A signal of the host asks for the turn. The answer is the status.
  test.receive("2D 00 01 01 80 00  4B 80 00  C9 00 01 00 01");
  test.expect("2D 00 01 01 80 00  CB 80 00  C9");
  test.expect("2C 00 01 01 00 01  4B 90 20  04 00 06 00 00");
}

TEST(peer_session_tells_an_unknown_program) {
  PeerSessionTest test;
  test.log.refuse = true;
  test.receive("2C 00 01 01 00 01  0B 90 20  0C 05 02 FF 00 03 D0 00 00 02 AA BB  00 05 12 A0 01");
  test.expect("2C 00 01 01 80 00  8F 90 00  08 46 00 00");
  test.expect("2C 00 01 01 00 01  0B 81 01  07 07 10 08 60 21 00");
  // The response ends the bracket.
  test.receive("2C 00 01 01 80 00  83 80 00");
  test.log.refuse = false;
  test.receive("2C 00 01 01 00 02  0B 90 81  0C 05 02 FF 00 03 D0 00 00 02 AA BB  00 05 12 A0 02");
  test.log.next();
  CHECK_EQ(test.log.next(), "attach aa bb");
  CHECK_EQ(test.log.next(), "record 4768 02");
}

TEST(peer_session_joins_records_from_parts) {
  PeerSessionTest test;
  // The first record has two segments, and the chain has two elements.
  test.receive("2C 00 01 01 00 01  0A 90 00  0A 05 02 FF 00 03 D0 00 00 00  80 05 12 A0 01 00");
  test.receive("2C 00 01 01 00 02  01 80 01  04 02 03");
  test.expect("2C 00 01 01 80 00  83 80 00");
  test.log.next();
  CHECK_EQ(test.log.next(), "record 4768 01 02 03");
  CHECK_EQ(test.log.next(), "end 0");
}

TEST(peer_session_limits_go_to_the_host_and_come_back) {
  PeerTest test;
  test.node->set_limits("QRMTWSC", 8, 1);
  const Bytes request = test.link->output.front();
  CHECK_EQ(PeerBind::decode(ByteView(request).subspan(9))->mode, "SNASVCMG");
  test.link->output.clear();
  std::string bind = words(Bytes(request.begin() + 9, request.end()));
  test.receive("2F 00 01 01 00 01 EB 80 00 " + bind);
  test.expect("2E 00 01 01 00 01  0B 90 20  0C 05 02 FF 00 03 D0 00 00 02 06 F1  "
              "00 18 12 10 02 00 00 00 00 00 08 00 01 00 07 00 07 D8 D9 D4 E3 E6 E2 C3");
  test.receive("2E 00 01 01 00 01  03 90 01  00 18 12 10 0A 04 00 00 00 00 06 00 01 00 05 00 07 D8 D9 D4 E3 E6 E2 C3");
  CHECK_EQ(test.log.next(), "limits 6");
  test.expect("");
}

TEST(peer_session_has_adaptive_pacing) {
  PeerTest test(true);
  test.start("#INTER", {bytes("AA"), make_record(0x12a0, bytes("01"))});
  test.expect("2E 00 01 01 00 01  0B 91 01  0B 05 02 FF 00 03 D0 00 00 01 AA  00 05 12 A0 01");
  for (const char* number : {"02", "03", "04"}) {
    test.node->send("#INTER", {bytes("AA"), make_record(0x12a0, bytes(number))});
  }
  // The first window has one request. This message permits two more.
  test.expect("");
  test.receive("2F 00 01 01 00 00  83 01 00 00 00 02");
  test.expect("2E 00 01 01 00 02  0B 91 81  0B 05 02 FF 00 03 D0 00 00 01 AA  00 05 12 A0 02");
  test.expect("2E 00 01 01 00 03  0B 90 81  0B 05 02 FF 00 03 D0 00 00 01 AA  00 05 12 A0 03");
  test.expect("");
  // The host takes the window back. This side confirms on the normal flow.
  test.receive("2F 00 01 01 00 00  83 01 00 60 00 00");
  test.expect("2E 00 01 01 00 00  83 01 00 80 00 00");
}

TEST(peer_session_unbind_ends_the_conversation) {
  PeerSessionTest test;
  test.receive("2C 00 01 01 00 01  0B 90 20  0C 05 02 FF 00 03 D0 00 00 02 AA BB  00 05 12 A0 01");
  test.log.news.clear();
  test.receive("2D 00 01 01 00 02  6B 80 00  32 FE 08 57 00 00");
  test.expect("2D 00 01 01 00 02  EB 80 00  32");
  CHECK_EQ(test.log.next(), "end 139919360");
  CHECK_EQ(test.log.next(), "session QRMTWSC 139919360");
  CHECK_EQ(test.node->sessions(), std::size_t{0});
}
