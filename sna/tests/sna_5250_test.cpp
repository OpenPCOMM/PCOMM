// SPDX-License-Identifier: AGPL-3.0-only
// Tests for a node of type 1 with 5250 displays and printers. The requests
// have the form of the public manuals SA21-9247, section 2, and SC30-3533,
// chapter 13.
#include "openpcomm/printer_session.h"
#include "openpcomm/session5250.h"
#include "sna_host.h"

using namespace openpcomm;
using namespace openpcomm::sna;
using test::bytes;
using test::SnaHost;
using test::words;

namespace {

// The BIND for a display and for a printer.
const std::string kDisplayBind =
    "31 00 07 07 B0 B0 10 81 00 00 85 85 00 00 07 00 00 00 00 00 00 00 00 00 02 00";
const std::string kPrinterBind =
    "31 00 07 07 F0 B0 10 81 00 00 85 85 00 00 04 C0 00 00 00 00 00 00 00 80 00 00";

/// A host and one 5250 device with the local address 2.
struct DeviceTest {
  explicit DeviceTest(std::unique_ptr<Session> session)
      : host(NodeType::Type1), terminal(host, PathControl3::kFirstUnit + 2, std::move(session)) {
    terminal.receive("3D 00  6B 80 00  11 01 01");
    host.link->output.clear();
  }
  /// Activate the unit.
  void activate() {
    terminal.receive("3D 42  6B 80 00  0D 01 01");
    host.link->output.clear();
  }
  /// Start a session with an application.
  void bind(const std::string& request) {
    activate();
    terminal.receive("3D C2  6B 80 00 " + request);
    host.link->output.clear();
  }
  /// Check the next message from the node.
  void expect(const std::string& text) { CHECK_EQ(host.next(), words(bytes(text))); }
  /// Check that the node sent no other message.
  void expect_nothing() { CHECK_EQ(host.next(), ""); }
  Session& session() { return terminal.connection.session(); }

  SnaHost host;
  test::SnaTerminal terminal;
};

struct DisplayTest : DeviceTest {
  DisplayTest() : DeviceTest(std::make_unique<Session5250>(Session5250::Options{})) {}
  void bind() { DeviceTest::bind(kDisplayBind); }
  /// Show a screen with an input field of five characters in row 2, and read it.
  void show_field() {
    terminal.receive("3C C2  03 80 20  04 40 04 11 00 08 11 01 01 \"HELLO\" 11 02 01 1D 40 00 24 00 05 04 52 00 00");
  }
};

struct PrinterTest : DeviceTest {
  PrinterTest() : DeviceTest(std::make_unique<PrinterSession5250>(options())) {}
  static PrinterSession5250::Options options() {
    PrinterSession5250::Options out;
    out.connection.printer.emplace();
    return out;
  }
  void bind() { DeviceTest::bind(kPrinterBind); }
};

}  // namespace

TEST(sna_5250_header_has_one_byte_for_the_session) {
  Unit unit = make_request({0x42, 1}, Category::Data, bytes("C1"));
  unit.sequence = 7;  // This header has no number.
  PathControl3 path;
  CHECK_EQ(words(path.split(unit, 261)[0]), words(bytes("3C C2 03 80 00 C1")));
  unit.address = {0, 0};
  CHECK_EQ(words(path.split(unit, 261)[0]), words(bytes("3C 00 03 80 00 C1")));
  const PathControl::Received control = path.join(bytes("3D 40 6B 80 00 0D 01 01"));
  CHECK(control.unit && control.unit->address == SessionAddress(0x40, 0) && control.unit->expedited);
  CHECK_EQ(path.join(bytes("2C 00 02 01 00 01 03 80 00")).error, +kInvalidFormatId);
}

TEST(sna_5250_display_starts_and_stops) {
  DisplayTest t;
  CHECK_EQ(t.session().info().lu_name, "LU002");
  t.terminal.receive("3D 42  6B 80 00  0D 01 01");
  t.expect("3D 42  EB 80 00  0D 01 01 00 84 80 00 00");
  // The display does not change the parameters.
  t.terminal.receive("3D C2  6B 80 00 " + kDisplayBind);
  t.expect("3D C2  EB 80 00 " + kDisplayBind);
  // The host ends the session with the application and the one with the unit.
  t.terminal.receive("3D C2  6B 80 00  32 01");
  t.expect("3D C2  EB 80 00  32");
  t.terminal.receive("3D 42  6B 80 00  0E");
  t.expect("3D 42  EB 80 00  0E");
  t.expect_nothing();
}

TEST(sna_5250_device_without_a_user_is_off) {
  SnaHost host(NodeType::Type1);
  host.node->open();
  host.send("3D 00  6B 80 00  11 01 01");
  host.link->output.clear();
  host.send("3D 40  6B 80 00  0D 01 01");
  CHECK_EQ(host.next(), words(bytes("3D 40  EB 80 00  0D 01 01 00 84 A0 00 00")));
  host.send("3D C0  6B 80 00 " + kDisplayBind);
  CHECK_EQ(host.next(), words(bytes("3D C0  EF 90 00  08 01 00 00  31")));
  {
    // LUSTAT tells that the device is on.
    test::SnaTerminal terminal(host, PathControl3::kFirstUnit, std::make_unique<Session5250>(Session5250::Options{}));
    CHECK_EQ(host.next(), words(bytes("3C 40  4B 80 00  04 00 01 00 00")));
    terminal.receive("3D C0  6B 80 00 " + kDisplayBind);
    host.link->output.clear();
  }
  // RSHUTD and LUSTAT: the device went off during a session.
  CHECK_EQ(host.next(), words(bytes("3D C0  4B 80 00  C2")));
  CHECK_EQ(host.next(), words(bytes("3C 40  4B 80 00  04 08 31 00 00")));
}

TEST(sna_5250_bind_with_an_error_is_refused) {
  DisplayTest t;
  t.activate();
  // A display does not accept the type of a printer, or pacing.
  t.terminal.receive("3D C2  6B 80 00 " + kPrinterBind);
  t.expect("3D C2  EF 90 00  08 21 00 00  31");
  std::string paced = kDisplayBind;
  paced.replace(9 * 3, 2, "03");
  t.terminal.receive("3D C2  6B 80 00 " + paced);
  t.expect("3D C2  EF 90 00  08 21 00 00  31");
}

TEST(sna_5250_display_shows_a_screen_and_sends_the_input) {
  DisplayTest t;
  t.bind();
  t.show_field();
  t.expect("3C C2  83 80 00");
  CHECK_EQ(t.terminal.row(1, 5), "HELLO");
  t.session().type(U'A');
  t.session().key(Key::Enter);
  t.terminal.run();
  // The cursor, the key Enter, and the field. The turn goes to the host.
  t.expect("3C C2  03 90 20  02 03 F1 11 02 02 C1");
  t.expect_nothing();
}

TEST(sna_5250_display_tells_an_error_in_the_data) {
  DisplayTest t;
  t.bind();
  // The command X'04 FF' does not exist.
  t.terminal.receive("3C C2  03 80 20  04 FF");
  t.expect("3C C2  87 90 00  10 03 01 01");
  t.expect_nothing();
}

TEST(sna_5250_long_screen_arrives_in_a_chain) {
  DisplayTest t;
  t.bind();
  t.terminal.receive("3C C2  02 90 00  04 40 04 11 00 00 11 01 01 \"HE\"");
  t.terminal.receive("3C C2  00 90 00  \"LL\"");
  t.terminal.receive("3C C2  01 90 20  \"O\"");
  CHECK_EQ(t.terminal.row(1, 5), "HELLO");
  // A chain that wants only an exception response gets no answer.
  t.expect_nothing();
}

TEST(sna_5250_special_keys_go_to_the_host) {
  DisplayTest t;
  t.bind();
  t.show_field();
  t.host.link->output.clear();
  t.session().key(Key::Attention);
  t.terminal.run();
  t.expect("3D C2  4B 80 00  C9 00 01 00 01");
  t.session().key(Key::TestRequest);
  t.terminal.run();
  t.expect("3C 42  0B 80 00  01 03 80 00 00 00 00 00 00");
  // System Request opens a line, and its text goes to the control point.
  t.session().key(Key::SysReq);
  t.session().type(U'6');
  t.session().key(Key::Enter);
  t.terminal.run();
  t.expect("3C 42  03 80 00  F6");
  // The host writes an error, and the user asks for help.
  t.terminal.receive("3C C2  03 80 20  04 21 \" 0005\"");
  t.expect("3C C2  83 80 00");
  t.session().key(Key::Help);
  t.terminal.run();
  t.expect("3D C2  4B 80 00  C9 00 02 00 05");
  t.expect_nothing();
}

TEST(sna_5250_signals_of_the_host) {
  DisplayTest t;
  t.bind();
  t.terminal.receive("3D C2  4B 80 00  C9 00 00 00 01");
  t.expect("3D C2  CB 80 00  C9");
  CHECK(t.session().info().message_waiting);
  t.terminal.receive("3D C2  4B 80 00  C9 00 00 00 05");
  t.expect("3D C2  CB 80 00  C9");
  CHECK(!t.session().info().message_waiting);
  // The host wants the turn back. A status without a meaning gives it.
  t.show_field();
  t.expect("3C C2  83 80 00");
  t.terminal.receive("3D C2  4B 80 00  C9 00 01 00 00");
  t.expect("3D C2  CB 80 00  C9");
  t.expect("3C C2  4B 80 20  04 00 06 00 00");
  t.expect_nothing();
}

TEST(sna_5250_message_of_the_control_point_is_on_the_error_line) {
  DisplayTest t;
  t.bind();
  t.show_field();
  t.host.link->output.clear();
  t.terminal.receive("3C 42  03 80 00  \"GOOD DAY\"");
  t.expect("3C 42  83 80 00");
  CHECK_EQ(test::screen_text(t.session().screen(), 24, 1, 10).find("GOOD DAY") != std::string::npos, true);
  t.session().key(Key::Reset);
  t.terminal.run();
  CHECK_EQ(test::screen_text(t.session().screen(), 24, 1, 10).find("GOOD DAY") == std::string::npos, true);
}

TEST(sna_5250_printer_prints_and_answers) {
  PrinterTest t;
  t.terminal.receive("3D 42  6B 80 00  0D 01 01");
  // A printer does not accept text of the control point.
  t.expect("3D 42  EB 80 00  0D 01 01 00 84 00 00 00");
  // The printer wants pacing with a window of seven.
  t.terminal.receive("3D C2  6B 80 00 " + kPrinterBind);
  std::string answer = kPrinterBind;
  answer.replace(9 * 3, 2, "07");
  t.expect("3D C2  EB 80 00 " + answer);
  t.terminal.receive("3C C2  02 91 00  \"ONE\" 15");
  t.expect("3C C2  83 01 00");
  t.terminal.receive("3C C2  01 80 00  \"TWO\" 15 0C");
  t.expect("3C C2  83 80 00");
  // The end of the session is the end of the job.
  t.terminal.receive("3D C2  6B 80 00  32 01");
  t.expect("3D C2  EB 80 00  32");
  t.expect_nothing();
}

TEST(sna_5250_printer_gives_the_turn_back) {
  PrinterTest t;
  t.bind();
  t.terminal.receive("3C C2  03 80 20  \"ONE\" 15 0C");
  t.expect("3C C2  83 80 00");
  t.expect("3C C2  4B 80 20  04 00 02 00 00");
  t.expect_nothing();
}
