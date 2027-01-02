// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the node, its units and the sessions of the program on them. The
// requests have the form of the public manual GA27-3136, chapters 4 and 5.
#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::SnaHost;
using test::words;

namespace {

// A BIND for a display of 24 by 80: FM and TS profile 3, brackets, the two
// sides take turns, this side is the first speaker. The name is TSO.
const std::string kBind = "31 01 03 03 B1 90 30 80 00 00 85 87 00 00 02 00 00 00 00 00 18 50 18 50 7E 00 00 03 \"TSO\" 00";

/// Return a BIND for a printer.
/// @param type  The type of the unit, as hexadecimal digits.
std::string printer_bind(const std::string& type) {
  return "31 01 03 03 B1 90 30 80 00 00 85 87 00 00 " + type + " 00 00 00 00 00 00 00 00 00 00 00 00 00";
}

/// A session of the program on the unit 2.
struct Terminal : test::SnaTerminal {
  Terminal(SnaHost& host, std::unique_ptr<Session> session) : SnaTerminal(host, 2, std::move(session)) {}
  /// Start a session with an application, and start the data traffic.
  void bind(const std::string& request = kBind) {
    receive("2D 00 02 01 00 01  6B 80 00 " + request);
    receive("2D 00 02 01 00 02  6B 80 00 A0");
  }
};

/// A host and a display that is on.
struct DisplayTest {
  DisplayTest() : terminal(host, std::make_unique<Session3270>(Session3270::Options{})) {
    host.activate();
    terminal.run();
    host.link->output.clear();
  }
  /// Check the next message from the node.
  void expect(const std::string& text) { CHECK_EQ(host.next(), words(bytes(text))); }

  SnaHost host;
  Terminal terminal;
};

}  // namespace

TEST(sna_node_answers_the_activation) {
  SnaHost host;
  host.node->open();
  host.send("2D 00 00 00 00 01  6B 80 00  11 02 05 00 00 00 00 01");
  CHECK_EQ(host.next(), words(bytes("2D 00 00 00 00 01 EB 80 00 11 02 40 40 40 40 40 40 40 40")));
  CHECK(host.node->active());
  // The unit 2 has no user, thus its capability is "disabled" (X'01').
  host.send("2D 00 02 00 00 01  6B 80 00  0D 01 01");
  CHECK_EQ(host.next(), words(bytes("2D 00 00 02 00 01 EB 80 00 0D 01 01 00 85 80 00 00 0C 06 01 00 01 00 00 00")));
  CHECK(host.node->status().units.size() == 1 && host.node->status().units[0].active);
  // The host deactivates the unit and the node.
  host.send("2D 00 02 00 00 02  6B 80 00  0E");
  CHECK_EQ(host.next(), words(bytes("2D 00 00 02 00 02 EB 80 00 0E")));
  host.send("2D 00 00 00 00 03  6B 80 00  12 01");
  CHECK_EQ(host.next(), words(bytes("2D 00 00 00 00 03 EB 80 00 12")));
  CHECK(!host.node->active());
}

TEST(sna_node_refuses_messages_without_a_session) {
  SnaHost host;
  host.node->open();
  host.send("2D 00 02 00 00 01  6B 80 00  0D 01 01");
  CHECK_EQ(host.next(), words(bytes("2D 00 00 02 00 01 EF 90 00 80 08 00 00 0D")));
  host.activate();
  // The unit 2 has no user.
  host.send("2D 00 02 01 00 01  6B 80 00 " + kBind);
  CHECK_EQ(host.next(), words(bytes("2D 00 01 02 00 01 EF 90 00 08 45 00 00 31")));
  // There is no session with the address 1, and no unit 9.
  host.send("2C 00 02 01 00 01  03 80 00 F5 C3");
  CHECK_EQ(host.next(), words(bytes("2C 00 01 02 00 01 87 90 00 80 05 00 00")));
  host.send("2D 00 09 01 00 01  6B 80 00 " + kBind);
  CHECK_EQ(host.next(), words(bytes("2D 00 01 09 00 01 EF 90 00 80 04 00 00 31")));
  // The node does not have the service REQMS.
  host.send("2C 00 00 00 00 07  0B 80 00 41 03 04 00 00 00 00 81");
  CHECK_EQ(host.next(), words(bytes("2C 00 00 00 00 07 8F 90 00 10 03 00 00 41 03 04")));
}

TEST(sna_unit_tells_the_host_when_a_user_connects) {
  SnaHost host;
  host.node->open();
  host.activate();
  {
    Terminal terminal(host, std::make_unique<Session3270>(Session3270::Options{}));
    CHECK_EQ(host.next(), words(bytes("2C 00 00 02 00 01 0B 80 00 81 06 20 0C 06 03 00 01 00 00 00")));
    CHECK_EQ(terminal.connection.session().info().lu_name, "LU002");
    terminal.bind();
    host.link->output.clear();
  }
  // The user disconnects, and the application has a session.
  CHECK_EQ(host.next(), words(bytes("2C 00 00 02 00 02 0B 80 00 81 06 20 0C 06 01 00 01 00 01 00")));
  CHECK_EQ(host.next(), words(bytes("2C 00 00 02 00 03 0B 80 00 01 06 83 44 F3 00")));
}

TEST(sna_display_talks_to_the_control_point) {
  DisplayTest t;
  t.terminal.receive("2C 00 02 00 00 01  03 80 00 \"READY\" 15");
  t.expect("2C 00 00 02 00 01 83 80 00");
  CHECK_EQ(t.terminal.row(1, 5), "READY");
  t.terminal.connection.session().type(U'L');
  t.terminal.connection.session().key(Key::Enter);
  t.terminal.run();
  t.expect("2C 00 00 02 00 01 03 80 00 \"L\"");
}

TEST(sna_display_can_log_on_without_a_message_of_the_host) {
  DisplayTest t;
  t.terminal.connection.session().type(U'L');
  t.terminal.connection.session().key(Key::Enter);
  t.terminal.run();
  t.expect("2C 00 00 02 00 01 03 80 00 \"L\"");
  // The same after an application.
  t.terminal.bind();
  t.terminal.receive("2D 00 02 01 00 03  6B 80 00  32 01");
  t.host.link->output.clear();
  t.terminal.connection.session().key(Key::Clear);
  t.terminal.connection.session().type(U'M');
  t.terminal.connection.session().key(Key::Enter);
  t.terminal.run();
  t.expect("2C 00 00 02 00 02 03 80 00 \"M\"");
}

TEST(sna_display_shows_an_application_and_answers) {
  DisplayTest t;
  t.terminal.receive("2D 00 02 01 00 01  6B 80 00 " + kBind);
  t.expect("2D 00 01 02 00 01 EB 80 00 31");
  // Data before the start of the traffic is an error.
  t.terminal.receive("2C 00 02 01 00 01  03 80 80 F5 C3");
  t.expect("2C 00 01 02 00 01 87 90 00 20 05 00 00");
  t.terminal.receive("2D 00 02 01 00 02  6B 80 00 A0");
  t.expect("2D 00 01 02 00 02 EB 80 00 A0");
  CHECK(t.host.node->status().units[0].bound);
  CHECK_EQ(words(t.host.node->status().units[0].application), words(bytes("\"TSO\"")));

  // A chain of two elements starts a bracket and gives the direction.
  t.terminal.receive("2C 00 02 01 00 01  02 90 80 F5 C3 11 40 40");
  CHECK_EQ(t.host.next(), "");
  t.terminal.receive("2C 00 02 01 00 02  01 80 20 \"LOGON\" 1D 40 13");
  t.expect("2C 00 01 02 00 02 83 80 00");
  CHECK_EQ(t.terminal.row(1, 5), "LOGON");
  CHECK(t.terminal.connection.session().info().inhibit == Inhibit::None);

  // The user answers in the bracket, and gives the direction back.
  t.terminal.connection.session().type(U'A');
  t.terminal.connection.session().key(Key::Enter);
  t.terminal.run();
  t.expect("2C 00 01 02 00 01 03 90 20 7D 40 C7 11 40 C6 C1 \"LOGON\"");

  // The application ends the bracket. Then the user starts a new one.
  t.terminal.receive("2C 00 02 01 00 03  03 90 40 F1 C2");
  CHECK_EQ(t.host.next(), "");
  t.terminal.connection.session().key(Key::Pf3);
  t.terminal.run();
  t.expect("2C 00 01 02 00 02 03 90 A0 F3 40 C7 11 40 C6 C1 \"LOGON\"");

  // The end of the session.
  t.terminal.receive("2D 00 02 01 00 03  6B 80 00 32 01");
  t.expect("2D 00 01 02 00 03 EB 80 00 32");
  CHECK(!t.host.node->status().units[0].bound);
}

TEST(sna_display_refuses_bad_data) {
  DisplayTest t;
  t.terminal.bind();
  t.host.link->output.clear();
  // X'00' is not a 3270 command.
  t.terminal.receive("2C 00 02 01 00 01  03 90 80 00 C3");
  t.expect("2C 00 01 02 00 01 87 90 00 10 03 00 00");
  // The number of the message is not correct.
  t.terminal.receive("2C 00 02 01 00 07  03 80 00 F5 C3");
  t.expect("2C 00 01 02 00 07 87 90 00 20 01 00 00");
  // A bracket starts in a bracket.
  t.terminal.receive("2C 00 02 01 00 02  03 80 80 F5 C3");
  t.expect("2C 00 01 02 00 02 87 90 00 20 03 00 00");
}

TEST(sna_display_answers_a_read_with_data) {
  DisplayTest t;
  t.terminal.bind();
  t.host.link->output.clear();
  // Read Buffer. Its data comes after the response.
  t.terminal.receive("2C 00 02 01 00 01  03 80 A0 F2");
  t.expect("2C 00 01 02 00 01 83 80 00");
  const std::string data = t.host.next();
  CHECK_EQ(data.substr(0, 26), words(bytes("2C 00 01 02 00 01 02 90 00")));
}

TEST(sna_display_resolves_the_start_of_two_brackets) {
  DisplayTest t;
  t.terminal.bind();
  t.host.link->output.clear();
  // The host asks to start. The session agrees, and the key waits.
  t.terminal.receive("2C 00 02 01 00 01  4B 80 00 C8");
  t.expect("2C 00 01 02 00 01 CB 80 00 C8");
  t.terminal.connection.session().key(Key::Pf1);
  t.terminal.run();
  CHECK_EQ(t.host.next(), "");
  t.terminal.receive("2C 00 02 01 00 02  03 90 C0 F1 C2");
  // The key goes out and starts a bracket. The unit is the first speaker,
  // thus it then refuses the host.
  t.expect("2C 00 01 02 00 01 03 90 A0 F1 40 40");
  t.terminal.receive("2C 00 02 01 00 03  03 90 80 F1 C2");
  t.expect("2C 00 01 02 00 03 87 90 00 08 13 00 01");
  t.terminal.receive("2C 00 02 01 00 04  4B 80 00 C8");
  t.expect("2C 00 01 02 00 04 CF 90 00 08 13 00 01 C8");
}

TEST(sna_display_sends_the_attention_and_system_request_keys) {
  DisplayTest t;
  t.terminal.bind();
  t.terminal.receive("2C 00 02 01 00 01  03 90 A0 F5 C3 \"A\"");
  t.host.link->output.clear();
  t.terminal.connection.session().key(Key::Attention);
  t.terminal.run();
  t.expect("2D 00 01 02 00 01 4B 80 00 C9 00 01 00 00");
  // The control point gets the text, and the application waits.
  t.terminal.connection.session().key(Key::SysReq);
  t.terminal.connection.session().type(U'X');
  t.terminal.connection.session().key(Key::Enter);
  t.terminal.run();
  t.expect("2C 00 00 02 00 01 03 80 00 \"X\"");
  t.terminal.connection.session().key(Key::SysReq);
  t.terminal.run();
  CHECK_EQ(t.host.next(), "");
}

TEST(sna_session_sends_long_data_in_a_chain_with_pacing) {
  SnaHost host;
  host.node->open();
  host.activate();
  Terminal terminal(host, std::make_unique<Session3270>(Session3270::Options{}));
  // The send window is 2, and the longest element has 256 bytes.
  terminal.bind("31 01 03 03 B1 90 30 80 02 01 85 87 00 00 02 00 00 00 00 00 18 50 18 50 7E 00 00 00 00");
  host.link->output.clear();
  host.link->longest = 1000;
  // The pacing indicator of the host gets a response at once.
  terminal.receive("2C 00 02 01 00 01  03 81 A0 F2");
  CHECK_EQ(host.next(), words(bytes("2C 00 01 02 00 01 83 01 00")));
  CHECK_EQ(host.next(), words(bytes("2C 00 01 02 00 01 83 80 00")));
  // Read Buffer gives 1923 bytes, thus 8 elements. Two go out.
  CHECK_EQ(host.next().substr(0, 26), words(bytes("2C 00 01 02 00 01 02 91 00")));
  CHECK_EQ(host.next().substr(0, 26), words(bytes("2C 00 01 02 00 02 00 90 00")));
  CHECK_EQ(host.next(), "");
  for (int i = 0; i < 3; ++i) {
    terminal.receive("2C 00 02 01 00 00  83 01 00");
  }
  CHECK_EQ(host.link->output.size(), std::size_t{6});
  CHECK_EQ(words(host.link->output.back()).substr(0, 26), words(bytes("2C 00 01 02 00 08 01 90 20")));
}

TEST(sna_printer_makes_jobs_from_brackets) {
  for (const bool text : {true, false}) {
    SnaHost host;
    host.node->open();
    host.activate();
    Terminal terminal(host, std::make_unique<PrinterSession3270>(PrinterSession3270::Options{}));
    terminal.bind(printer_bind(text ? "01" : "03"));
    host.link->output.clear();
    terminal.receive(std::string("2C 00 02 01 00 01  03 80 C0 ") + (text ? "\"JOB\" 15" : "F5 C8 \"JOB\" 19"));
    CHECK_EQ(host.next(), words(bytes("2C 00 01 02 00 01 83 80 00")));
    CHECK(terminal.connection.session().take_job(Session::Clock::now() + std::chrono::hours(1)).has_value());
  }
}

TEST(sna_unit_refuses_a_bind_for_a_different_type) {
  DisplayTest t;
  t.terminal.receive("2D 00 02 01 00 01  6B 80 00 " + printer_bind("01"));
  t.expect("2D 00 01 02 00 01 EF 90 00 08 21 00 00 31");
}

TEST(sna_session_does_the_other_control_requests) {
  DisplayTest t;
  t.terminal.bind();
  t.host.link->output.clear();
  // The host cancels a chain.
  t.terminal.receive("2C 00 02 01 00 01  02 90 80 F5 C3");
  t.terminal.receive("2C 00 02 01 00 02  4B 80 20 83");
  t.expect("2C 00 01 02 00 02 CB 80 00 83");
  // The host asks for the direction, and for all responses.
  t.terminal.receive("2D 00 02 01 00 03  4B 80 00 C9 00 01 00 00");
  t.expect("2D 00 01 02 00 03 CB 80 00 C9");
  t.expect("2C 00 01 02 00 01 4B 80 20 04 00 06 00 00");
  t.terminal.receive("2C 00 02 01 00 03  4B 80 00 84");
  t.expect("2C 00 01 02 00 03 CB 80 00 84");
  // The host stops the session in order.
  t.terminal.receive("2D 00 02 01 00 04  4B 80 00 C0");
  t.expect("2D 00 01 02 00 04 CB 80 00 C0");
  t.expect("2D 00 01 02 00 01 4B 80 00 C1");
  t.terminal.receive("2D 00 02 01 00 05  6B 80 00 A1");
  t.expect("2D 00 01 02 00 05 EB 80 00 A1");
  // The session knows no QEC.
  t.terminal.receive("2D 00 02 01 00 06  6B 80 00 A0");
  t.host.next();
  t.terminal.receive("2D 00 02 01 00 07  4B 80 00 80");
  t.expect("2D 00 01 02 00 07 CF 90 00 10 03 00 00 80");
}

TEST(sna_loss_of_the_link_ends_the_sessions) {
  DisplayTest t;
  t.terminal.bind();
  t.host.link->fail = true;
  t.terminal.run();
  CHECK(t.terminal.connection.state() == LinkState::Failed);
  CHECK_EQ(t.terminal.connection.error(), "The test stopped the link.");
  CHECK(!t.host.node->active());
}

TEST(sna_node_closes_its_link_when_the_host_ends_the_activation) {
  DisplayTest t;
  // The link stays, but the host must connect again.
  t.host.link->wait = true;
  t.terminal.run();
  CHECK(t.terminal.connection.state() == LinkState::Failed);
  CHECK(t.host.link->state() == LinkState::Closed);
}

TEST(sna_unit_has_one_user) {
  DisplayTest t;
  SnaLink second(t.host.node, 2);
  second.open();
  CHECK(second.state() == LinkState::Failed);
}
