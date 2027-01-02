// SPDX-License-Identifier: AGPL-3.0-only
// Tests for each command, order, field type and key of the 5250 terminal.
// The bytes are from the IBM 5494 Remote Control Unit Functions Reference
// (SC30-3533), chapters 12 and 13, and from RFC 1205.
#include <random>

#include "terminal5250_tester.h"

using namespace openpcomm;
using test::bytes;
using test::Tester5250;

namespace {

/// Clear the screen and start a Write to Display command that unlocks the
/// keyboard.
const std::string kNewScreen = "04 40 04 11 00 08 ";
const std::string kReadModified = " 04 52 00 00";

}  // namespace

// ---------------------------------------------------------------------------
// Commands

TEST(write_to_display_5250) {
  Tester5250 t;
  CHECK(t.terminal.is_busy());
  // The address of row 4 is X'04', which is also the escape character.
  CHECK_EQ(t.host(kNewScreen + "11 04 04 \"AB\" 11 04 0A \"C\" 04 11 00 00 11 01 01 \"D\""), Bytes{});
  CHECK_EQ(t.text(4, 4, 7), "AB    C");
  CHECK_EQ(t.text(1, 1, 2), "D ");
  CHECK(!t.terminal.is_busy());
}

TEST(clear_unit_5250) {
  Tester5250 t({.model = *Model5250::find("3477-FC")});
  t.host(kNewScreen + "\"A\" 1D 40 00 20 00 05");
  CHECK_EQ(t.terminal.screen().fields().size(), 1u);
  t.host("04 20 00");
  CHECK_EQ(t.terminal.screen().rows(), 27);
  CHECK_EQ(t.terminal.screen().columns(), 132);
  CHECK_EQ(t.terminal.screen().fields().size(), 0u);
  CHECK_EQ(t.text(1, 1, 1), " ");
  CHECK(t.terminal.is_busy());
  CHECK_EQ(t.host("04 20 01"), bytes("10 03 01 05"));
  t.host("04 40");
  CHECK_EQ(t.terminal.screen().rows(), 24);
  // A display with only 24 rows refuses the command.
  Tester5250 small;
  CHECK_EQ(small.host("04 20 00"), bytes("10 03 01 01"));
  CHECK_EQ(small.last.flags, record_flag::kError);
}

TEST(clear_format_table_5250) {
  Tester5250 t;
  t.host(kNewScreen + "\"A\" 11 02 01 1D 40 00 20 00 05 13 02 04");
  t.host("04 50");
  CHECK_EQ(t.terminal.screen().fields().size(), 0u);
  CHECK_EQ(t.text(1, 1, 1), "A");
  CHECK(t.terminal.is_busy());
}

TEST(control_characters_5250) {
  // The first byte: two input fields and one bypass field. The first field
  // of each type has a change.
  const std::string fields =
      "11 02 01 1D 48 00 20 00 01 \"A\" 11 03 01 1D 40 00 20 00 01 \"B\" 11 04 01 1D 68 00 20 00 01 \"C\" ";
  struct Case {
    const char* control;
    const char* text;
    bool input_modified, bypass_modified, locked;
  };
  for (const Case& c : {Case{"00", "ABC", true, true, false}, Case{"20", "ABC", true, true, true},
                        Case{"40", "ABC", false, true, true}, Case{"60", "ABC", false, false, true},
                        Case{"80", " BC", true, true, true}, Case{"A0", "  C", false, true, true},
                        Case{"C0", " BC", false, true, true}, Case{"E0", "  C", false, false, true}}) {
    Tester5250 t;
    t.host(kNewScreen + fields);
    t.host(std::string("04 11 ") + c.control + " 00");
    CHECK_EQ(t.text(2, 2, 1) + t.text(3, 2, 1) + t.text(4, 2, 1), c.text);
    CHECK_EQ(t.terminal.screen().fields()[0].modified(), c.input_modified);
    CHECK_EQ(t.terminal.screen().fields()[2].modified(), c.bypass_modified);
    CHECK_EQ(t.terminal.is_busy(), c.locked);
  }
  // The second byte: the alarm and the message light.
  Tester5250 t;
  t.host("04 11 00 05");
  CHECK(t.terminal.take_alarm());
  CHECK(!t.terminal.take_alarm());
  CHECK(t.terminal.message_waiting());
  t.host("04 11 00 02");
  CHECK(!t.terminal.message_waiting());
  t.host("04 11 00 03");
  CHECK(t.terminal.message_waiting());
  // The light also has its own records.
  t.terminal.receive({Opcode5250::MessageLightOff, 0, {}});
  CHECK(!t.terminal.message_waiting());
}

TEST(cursor_after_write_5250) {
  const std::string field = "11 05 01 1D 40 00 20 00 05 ";
  Tester5250 t;
  // The first input field, or the position of Insert Cursor.
  t.host(kNewScreen + field);
  CHECK_EQ(t.cursor(), "5,2");
  t.host("04 11 20 08 13 07 08");
  CHECK_EQ(t.cursor(), "7,8");
  // A command that does not unlock the keyboard does not move the cursor.
  t.host("04 11 00 08 13 02 02");
  CHECK_EQ(t.cursor(), "7,8");
  // Control bit 1 keeps the cursor, and Move Cursor moves it.
  t.host("04 11 20 48 13 03 03");
  CHECK_EQ(t.cursor(), "7,8");
  t.host("04 11 20 48 14 09 09");
  CHECK_EQ(t.cursor(), "9,9");
  t.host("04 11 20 08 13 03 03 14 0A 0A");
  CHECK_EQ(t.cursor(), "10,10");
  t.press(Key::Home);
  CHECK_EQ(t.cursor(), "3,3");
  // Without a field, the cursor goes to the first position.
  t.host(kNewScreen + "\"A\"");
  CHECK_EQ(t.cursor(), "1,1");
}

TEST(write_error_code_5250) {
  Tester5250 t;
  t.host(kNewScreen + "11 18 01 \"Last line\" 11 05 01 1D 40 00 20 00 05");
  CHECK_EQ(t.host("04 21 13 05 03 2A \"0123 Text\" 27"), Bytes{});
  CHECK_EQ(t.cursor(), "5,3");
  CHECK_EQ(t.text(24, 2, 9), "0123 Text");
  CHECK(t.terminal.has_error());
  t.type("A");
  CHECK_EQ(t.text(5, 3, 1), " ");
  // The Help key sends the four digits.
  CHECK_EQ(t.press(Key::Help), bytes("01 23"));
  CHECK_EQ(t.last.flags, record_flag::kHelp);
  t.press(Key::Reset);
  CHECK(t.terminal.has_error());
  t.host("04 21 \"0123 More text\"");
  t.press(Key::Reset);
  CHECK(!t.terminal.has_error());
  CHECK_EQ(t.text(24, 1, 9), "Last line");
  // A command without a cursor and without text is an error.
  CHECK_EQ(t.host("04 21"), bytes("10 05 01 21"));
}

TEST(write_error_code_to_window_5250) {
  Tester5250 t;
  t.host(kNewScreen + "02 18 50 \"X\"");
  t.host("04 22 03 08 \"12345678\"");
  CHECK_EQ(t.text(24, 1, 10), "XX123456XX");
  t.press(Key::Reset);
  CHECK_EQ(t.text(24, 1, 10), "XXXXXXXXXX");
  CHECK_EQ(t.host("04 22 08 08 \"1\""), bytes("10 05 01 32"));
  CHECK_EQ(t.host("04 22 03 51 \"1\""), bytes("10 05 01 32"));
}

TEST(unlock_waits_for_reset_5250) {
  Tester5250 t;
  t.host(kNewScreen + "11 05 01 1D 40 00 20 00 05 11 06 01 1D 60 00 20 00 05");
  t.terminal.screen().set_cursor(0);
  t.type("A");
  CHECK_EQ(t.terminal.error_code(), 5);
  t.host("04 11 20 08 13 07 07");
  CHECK(t.terminal.has_error());
  CHECK_EQ(t.cursor(), "1,1");
  t.press(Key::Reset);
  CHECK(!t.terminal.is_busy());
  CHECK_EQ(t.cursor(), "7,7");
}

TEST(error_row_5250) {
  Tester5250 t;
  t.host("04 40 04 11 00 08 01 04 00 00 00 03");
  t.type("A");
  CHECK_EQ(t.text(3, 2, 4), "0005");
  // The host writes below the error line.
  t.host("04 11 00 00 11 03 01 \"Below\"");
  CHECK_EQ(t.text(3, 2, 4), "0005");
  t.press(Key::Reset);
  CHECK_EQ(t.text(3, 1, 5), "Below");
}

TEST(roll_5250) {
  Tester5250 t;
  const std::string rows = kNewScreen + "\"1\" 11 02 01 \"2\" 11 03 01 \"3\" 11 04 01 \"4\"";
  const auto column = [&t] { return t.text(1, 1, 1) + t.text(2, 1, 1) + t.text(3, 1, 1) + t.text(4, 1, 1); };
  t.host(rows);
  t.host("04 23 01 01 03");
  CHECK_EQ(column(), "2334");
  t.host(rows);
  t.host("04 23 82 01 04");
  CHECK_EQ(column(), "1212");
  t.host("04 23 00 01 04");
  CHECK_EQ(column(), "1212");
  for (const char* wrong : {"04 23 01 00 04", "04 23 01 01 19", "04 23 01 04 04", "04 23 04 01 04"}) {
    CHECK_EQ(t.host(wrong), bytes("10 05 01 2C"));
  }
}

TEST(read_commands_5250) {
  // Three fields: text with a null in it, no change, and a signed number.
  const std::string screen = kNewScreen +
                             "11 02 01 1D 48 00 20 00 04 \"A\" 00 \"B\" 11 03 01 1D 40 00 20 00 02 \"C\" "
                             "11 04 01 1D 4F 00 20 00 03 \"12-\" ";
  const std::string modified = "11 02 02 \"A B\" 11 04 02 F1 D2";
  const std::string alternate = "11 02 02 \"A\" 00 \"B\" 11 04 02 F1 D2";
  Tester5250 t;
  CHECK_EQ(t.host(screen + "04 42 00 00"), Bytes{});
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 \"A B \" \"C \" F1 D2"));
  CHECK(t.terminal.is_busy());
  t.host(screen + "04 52 00 00");
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 " + modified));
  t.host(screen + "04 82 00 00");
  CHECK_EQ(t.press(Key::Pf3), bytes("02 02 33 " + alternate));
  // The immediate commands do not wait for a key.
  CHECK_EQ(t.host(screen + "04 72"), bytes("02 02 00 \"A B \" \"C \" F1 D2"));
  CHECK_EQ(t.host(screen + "04 83"), bytes("02 02 00 " + alternate));
}

TEST(key_before_read_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 48 00 20 00 01 \"A\"");
  CHECK_EQ(t.press(Key::Enter), Bytes{});
  CHECK(t.terminal.is_busy());
  // The control characters take effect after the answer.
  CHECK_EQ(t.host("04 52 40 08"), bytes("01 02 F1 11 01 02 \"A\""));
  CHECK(!t.terminal.is_busy());
  CHECK(!t.terminal.screen().any_modified());
  // The host can cancel the command.
  t.host("04 52 00 00");
  t.terminal.receive({Opcode5250::CancelInvite, 0, {}});
  CHECK(t.terminal.take_output() == Record5250({Opcode5250::CancelInvite, 0, {}}));
  CHECK_EQ(t.press(Key::Enter), Bytes{});
}

TEST(read_screen_5250) {
  Tester5250 t;
  t.host(kNewScreen + "12 01 84 \"AB\" 11 02 02 12 03 88 \"C\"");
  const Bytes screen = t.host("04 62");
  CHECK_EQ(screen.size(), 1920u);
  CHECK_EQ(Bytes(screen.begin(), screen.begin() + 3), bytes("\"AB\" 00"));
  CHECK_EQ(t.host("04 66"), screen);
  Bytes extended = bytes("10 01 84 \"AB\" FF 00 10 03 88 \"C\" FF");
  extended.resize(extended.size() + 22, 0xff);
  CHECK_EQ(t.host("04 64"), extended);
  CHECK_EQ(t.host("04 68"), extended);
}

TEST(save_and_restore_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + "01 07 10 00 00 05 00 00 04 \"Text\" 11 02 01 12 01 84 1D 48 20 89 24 24 00 05 \"AB\" "
                                          "13 02 04 04 52 00 00";
  t.host(screen);
  t.press(Key::Insert);
  const Bytes saved = t.host("04 02");
  CHECK_EQ(Bytes(saved.begin(), saved.begin() + 2), bytes("04 12"));
  CHECK(t.last.opcode == Opcode5250::SaveScreen);
  const auto cells = t.cells();
  t.host(kNewScreen + "\"Other\"");
  CHECK_EQ(t.receive(saved), Bytes{});
  CHECK(t.cells() == cells);
  CHECK_EQ(t.cursor(), "2,4");
  CHECK(!t.terminal.is_busy());
  CHECK(t.terminal.screen().insert_mode());
  CHECK_EQ(t.terminal.screen().header().error_row, 5);
  // The Read command also comes back.
  CHECK_EQ(t.press(Key::Pf3), bytes("02 04 33"));
  CHECK_EQ(t.receive(saved), Bytes{});
  CHECK_EQ(t.press(Key::Enter), bytes("02 04 F1 11 02 02 \"AB\""));

  // Each part of a saved screen can have errors.
  for (std::size_t length = 2; length < saved.size(); ++length) {
    Tester5250 other;
    CHECK_EQ(other.receive(Bytes(saved.begin(), saved.begin() + static_cast<std::ptrdiff_t>(length))).size(), 4u);
  }
}

TEST(save_partial_screen_5250) {
  Tester5250 t;
  t.host(kNewScreen + "\"Before\"");
  // The answer comes after the new data, but has the old data.
  const Bytes saved = t.host("04 03 00 01 01 05 05 04 11 00 00 11 01 01 \"After!\"");
  CHECK_EQ(Bytes(saved.begin(), saved.begin() + 2), bytes("04 13"));
  CHECK_EQ(read16(saved, 2), static_cast<int>(saved.size()) - 2);
  CHECK_EQ(t.text(1, 1, 6), "After!");
  // The command does not have to be the last one.
  Bytes data = saved;
  append(data, bytes("04 11 00 00 11 02 01 \"More\""));
  CHECK_EQ(t.receive(data), Bytes{});
  CHECK_EQ(t.text(1, 1, 6), "Before");
  CHECK_EQ(t.text(2, 1, 4), "More");
  CHECK_EQ(t.host("04 03 00 00 00 00 00 04 02").size(), 4u);
  CHECK_EQ(t.last.data, bytes("10 05 01 34"));
}

TEST(query_5250) {
  // The answer of a 3180 in RFC 1205 has the same fields. The functions of
  // this terminal are different.
  Tester5250 t({.model = *Model5250::find("3180-2")});
  CHECK_EQ(t.host("04 F3 00 05 D9 70 00"),
           bytes("00 00 88 00 3A D9 70 80 06 00 01 03 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 "
                 "01 F3 F1 F8 F0 F0 F0 F2 02 00 00 00 00 00 00 01 00 C0 00 00 7F 38 04 00 0F 80 00 00 00 00 00 00"));
  Tester5250 color({.model = *Model5250::find("3477-FC")});
  const Bytes reply = color.host("04 F3 00 05 D9 70 00");
  CHECK_EQ(Bytes(reply.begin() + 30, reply.begin() + 37), bytes("F3 F4 F7 F7 \"0FC\""));
  CHECK_EQ(reply[50], 0x39);
  CHECK_EQ(reply[51], 0x05);
  // The host can change settings and ask for them.
  CHECK_EQ(t.host("04 F4 00 0C D9 71 00 00 03 01 06 03 02 01"), Bytes{});
  CHECK_EQ(t.host("04 F3 00 06 D9 72 00 01"), bytes("00 00 88 00 0C D9 72 80 00 03 01 06 03 02 01"));
  CHECK_EQ(t.host("04 F3 00 06 D9 30 00 00"), bytes("10 05 01 11"));
}

TEST(wrong_commands_5250) {
  Tester5250 t;
  CHECK_EQ(t.host("11 00 08"), bytes("10 05 01 31"));
  CHECK_EQ(t.host("04 99"), bytes("10 03 01 01"));
  CHECK_EQ(t.host("04 11 00"), bytes("10 05 01 21"));
  CHECK_EQ(t.host("04"), bytes("10 05 01 21"));
}

// ---------------------------------------------------------------------------
// Orders

TEST(address_orders_5250) {
  Tester5250 t;
  const Bytes bad_address = bytes("10 05 01 22");
  CHECK_EQ(t.host("04 11 00 00 11 19 01"), bad_address);
  CHECK_EQ(t.host("04 11 00 00 11 01 51"), bad_address);
  CHECK_EQ(t.host("04 11 00 00 11 02 00"), bad_address);
  CHECK_EQ(t.host("04 11 00 00 13 00 01"), bad_address);
  CHECK_EQ(t.host("04 11 00 00 14 01 00"), bad_address);
  // Column 0 of row 1 is only for a field.
  CHECK_EQ(t.host("04 11 00 00 11 01 00 \"A\""), bad_address);
  CHECK_EQ(t.host("04 11 00 00 11 01 00 1D 40 00 20 00 05 \"A\""), Bytes{});
  CHECK_EQ(t.text(1, 1, 1), "A");
  CHECK_EQ(t.terminal.screen().fields()[0].start, 0);
  CHECK_EQ(t.host("04 11 00 00 11 18 50 \"AB\""), bytes("10 05 01 2A"));
  CHECK_EQ(t.text(24, 80, 1), "A");
}

TEST(repeat_and_erase_to_address_5250) {
  Tester5250 t;
  t.host(kNewScreen + "11 01 03 02 01 06 \"-\" \"A\"");
  CHECK_EQ(t.text(1, 1, 8), "  ----A ");
  CHECK_EQ(t.host("04 11 00 00 11 01 05 02 01 04 \"-\""), bytes("10 05 01 23"));
  t.host(kNewScreen + "02 01 09 \"X\" 11 01 02 12 01 81 12 03 88 11 01 05 12 01 81");
  t.host("04 11 00 00 11 01 01 03 01 03 02 00 \"A\"");
  CHECK_EQ(t.text(1, 1, 6), "   AXX");
  CHECK_EQ(t.terminal.screen().cell(1).primary, 0x81);
  t.host("04 11 00 00 11 01 01 03 01 09 03 01 03");
  CHECK_EQ(t.terminal.screen().cell(1).primary, 0);
  CHECK_EQ(t.terminal.screen().cell(1).color, 0);
  CHECK_EQ(t.text(1, 4, 3), "AXX");
  t.host("04 11 00 00 11 01 01 12 03 88 11 01 01 03 01 09 02 FF");
  CHECK_EQ(t.text(1, 1, 9), "         ");
  CHECK_EQ(t.terminal.screen().cell(0).color, 0);
  CHECK_EQ(t.host("04 11 00 00 11 01 01 03 01 09 01"), bytes("10 05 01 2D"));
  CHECK_EQ(t.host("04 11 00 00 11 01 01 03 01 09 02 04"), bytes("10 05 01 2D"));
}

TEST(header_order_5250) {
  Tester5250 t;
  CHECK_EQ(t.host(kNewScreen + "01 07 10 00 02 05 80 00 01"), Bytes{});
  const Header5250& header = t.terminal.screen().header();
  CHECK(header.input_only_cursor());
  CHECK_EQ(header.first_field, 2);
  CHECK_EQ(header.error_row, 5);
  CHECK_EQ(t.host("04 11 00 00 01 00"), bytes("10 05 01 2B"));
  CHECK_EQ(t.host("04 11 00 00 01 08 00 00 00 00 00 00 00 00"), bytes("10 05 01 2B"));
  // The header clears the fields and locks the keyboard.
  t.host(kNewScreen + "1D 40 00 20 00 05");
  t.host("04 11 00 00 01 01 00");
  CHECK_EQ(t.terminal.screen().fields().size(), 0u);
  CHECK(t.terminal.is_busy());
}

TEST(transparent_data_5250) {
  Tester5250 t;
  CHECK_EQ(t.host(kNewScreen + "10 00 03 04 11 \"A\" \"B\""), Bytes{});
  CHECK_EQ(t.terminal.screen().cell(0).code, 0x04);
  CHECK_EQ(t.terminal.screen().cell(1).code, 0x11);
  CHECK_EQ(t.text(1, 3, 2), "AB");
  CHECK_EQ(t.host("04 11 00 00 10 00 05 \"AB\""), bytes("10 05 01 21"));
}

TEST(extended_attributes_5250) {
  Tester5250 t;
  t.host(kNewScreen + "28 \"A\" 12 03 8C \"B\" 12 01 84 \"C\" 12 03 80 12 01 80 \"D\"");
  const auto cells = t.cells();
  CHECK(cells[1].foreground == Color::Red);
  CHECK(cells[2].foreground == Color::Yellow);
  CHECK(!cells[2].underline);
  CHECK(cells[3].underline);
  CHECK(cells[4].foreground == Color::Red);
  CHECK(!cells[4].underline);
  CHECK_EQ(t.host("04 11 00 00 12 05 80"), bytes("10 05 01 2D"));
  CHECK_EQ(t.host("04 11 00 00 12 01 A0"), bytes("10 05 01 2F"));
  CHECK_EQ(t.host("04 11 00 00 12 03 7F"), bytes("10 05 01 2F"));
}

TEST(attributes_5250) {
  Tester5250 color, mono({.model = *Model5250::find("3477-FG")});
  const std::string data = kNewScreen + "20 \"A\" 21 \"A\" 22 \"A\" 27 \"A\" 2A \"A\" 30 \"A\" 34 \"A\" 32 \"A\" 38 \"A\" 3A \"A\"";
  color.host(data);
  mono.host(data);
  const auto c = color.cells(), m = mono.cells();
  CHECK(c[1].foreground == Color::Green && !c[1].reverse);
  CHECK(c[3].foreground == Color::Green && c[3].reverse);
  CHECK(c[5].foreground == Color::White);
  CHECK(c[7].character == U' ');
  CHECK(c[9].foreground == Color::Red && c[9].blink);
  CHECK(c[11].foreground == Color::Turquoise && c[11].separator);
  CHECK(c[13].foreground == Color::Turquoise && c[13].underline && !c[13].separator);
  CHECK(c[15].foreground == Color::Yellow);
  CHECK(c[17].foreground == Color::Pink);
  CHECK(c[19].foreground == Color::Blue);
  CHECK(m[5].foreground == Color::White);
  CHECK(m[7].character == U' ');
  CHECK(m[9].blink && m[9].foreground == Color::White);
  CHECK(m[11].separator && m[11].foreground == Color::Green);
  CHECK(m[13].separator && m[13].underline);
}

TEST(start_of_field_5250) {
  Tester5250 t;
  // An output field, then an input field without an address. It starts at
  // the end of the field before it.
  t.host(kNewScreen + "1D 22 00 03 \"ABC\" 1D 40 00 24 00 02 \"DE\"");
  const auto& fields = t.terminal.screen().fields();
  CHECK_EQ(fields.size(), 1u);
  CHECK_EQ(fields[0].start, 5);
  CHECK_EQ(t.terminal.screen().cell(0).code, 0x22);
  CHECK_EQ(t.terminal.screen().cell(4).code, 0x24);
  CHECK_EQ(t.terminal.screen().cell(7).code, 0x20);
  CHECK_EQ(t.text(1, 1, 8), " ABC DE ");
  // The same address changes the field, but not its length.
  t.host("04 11 00 08 11 01 05 1D 60 00 22 00 09");
  CHECK_EQ(fields.size(), 1u);
  CHECK(fields[0].bypass());
  CHECK_EQ(fields[0].length, 2);
  CHECK_EQ(t.terminal.screen().cell(4).code, 0x22);
}

TEST(wrong_fields_5250) {
  const auto code_of = [](const std::string& field, const std::string& before = "") {
    Tester5250 t;
    const Bytes reply = t.host(kNewScreen + before + " 11 02 01 1D " + field);
    return reply.size() == 4 ? reply[3] : 0;
  };
  CHECK_EQ(code_of("40 00 20 00 00"), 0x25);        // No length.
  CHECK_EQ(code_of("47 00 20 00 01"), 0x25);        // A signed field with one position.
  CHECK_EQ(code_of("40 00 20 07 50"), 0x28);        // Longer than the screen.
  CHECK_EQ(code_of("40 00 40 00 01"), 0x30);        // Not an attribute.
  CHECK_EQ(code_of("40 00 B1 A0 20 00 22"), 0x87);  // A long self-check field.
  CHECK_EQ(code_of("40 00 B1 00 20 00 05"), 0x88);
  CHECK_EQ(code_of("47 00 86 80 20 00 05"), 0x36);  // Word wrap with numbers.
  CHECK_EQ(code_of("50 00 86 80 20 00 05"), 0x36);
  CHECK_EQ(code_of("40 00 86 00 20 00 05"), 0x35);  // The parts of a continued field.
  CHECK_EQ(code_of("40 00 86 03 20 00 05"), 0x35);
  CHECK_EQ(code_of("40 00 86 01 20 00 60"), 0x35);
  CHECK_EQ(code_of("47 00 86 01 20 00 05"), 0x35);
  CHECK_EQ(code_of("40 00 86 01 20 00 05", "01 03 00 00 01"), 0x35);
  CHECK_EQ(code_of("40 00 86 01 20 00 05"), 0);
}

TEST(too_many_fields_5250) {
  Tester5250 t;
  std::string fields;
  for (int i = 0; i < 257; ++i) {
    fields += " 1D 40 00 20 00 01";
  }
  CHECK_EQ(t.host(kNewScreen + fields), bytes("10 05 01 29"));
  CHECK_EQ(t.terminal.screen().fields().size(), 256u);
}

// ---------------------------------------------------------------------------
// Field format words

TEST(field_types_5250) {
  struct Case {
    const char* format;
    const char* accepted;
    const char* refused;
    int error;
  };
  for (const Case& c : {Case{"40 00", "aZ1+/", "", 0}, Case{"41 00", "aZ,.- ", "1+/", 8}, Case{"42 00", "aZ1+", "", 0},
                        Case{"43 00", "09+-,. ", "aZ/", 9}, Case{"44 00", "aZ1+/", "", 0}, Case{"45 00", "0123456789", "a- ", 24},
                        Case{"46 00", "", "a1", 4}, Case{"47 00", "0123456789", "a- ", 10}, Case{"60 00", "", "a1", 5}}) {
    Tester5250 t;
    t.host(kNewScreen + "1D " + c.format + " 20 00 14 13 01 02");
    t.type(c.accepted);
    CHECK_EQ(t.terminal.has_error(), false);
    CHECK_EQ(t.text(1, 2, std::string(c.accepted).size()), c.accepted);
    for (const char refused : std::string(c.refused)) {
      t.type(std::string(1, refused));
      CHECK_EQ(t.terminal.error_code(), c.error);
      t.press(Key::Reset);
    }
  }
}

TEST(monocase_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 20 20 00 09");
  t.type("aB1");
  t.terminal.type(0xe4);
  t.terminal.type(0xf7);
  CHECK_EQ(t.text(1, 2, 3), "AB1");
  CHECK(t.cells()[4].character == 0xc4);
  CHECK(t.cells()[5].character == 0xf7);
}

TEST(field_exit_5250) {
  struct Case {
    const char* format;
    const char* typed;
    Key key;
    const char* result;
  };
  for (const Case& c : {
           Case{"40 00", "AB", Key::FieldExit, "AB   "}, Case{"40 05", "AB", Key::FieldExit, "000AB"},
           Case{"40 06", "AB", Key::FieldPlus, "   AB"}, Case{"40 05", "", Key::FieldExit, "00000"},
           Case{"47 00", "12", Key::FieldExit, "  12 "}, Case{"47 05", "12", Key::FieldPlus, "0012 "},
           Case{"47 05", "12", Key::FieldMinus, "0012-"}, Case{"47 00", "1234", Key::FieldMinus, "1234-"},
           // The sign of a field for numbers only is in the last digit: K
           // is X'D2'.
           Case{"43 06", "12", Key::FieldMinus, "   1K"}, Case{"43 05", "", Key::FieldMinus, "0000}"},
       }) {
    Tester5250 t;
    t.host(kNewScreen + "1D " + c.format + " 20 00 05 \"XXXXX\" 11 02 01 1D 40 00 20 00 05" + kReadModified);
    t.type(c.typed);
    t.press(c.key);
    CHECK_EQ(t.terminal.error_code(), 0);
    CHECK_EQ(t.text(1, 2, 5), c.result);
    CHECK_EQ(t.cursor(), "2,2");
    CHECK(t.terminal.screen().fields()[0].modified());
  }
}

TEST(error_line_and_smaller_screen_5250) {
  // The error line of the large screen is after the end of the small screen.
  Tester5250 t({.model = *Model5250::find("3477-FC")});
  t.host("04 20 00 04 11 00 08 1D 40 00 20 00 01 04 52 00 00");
  t.press(Key::Left);
  t.type("A");
  CHECK_EQ(t.terminal.error_code(), 5);
  t.host("04 40 04 11 00 08 \"B\"");
  CHECK_EQ(t.cells().size(), std::size_t{24 * 80});
}

TEST(right_adjust_fills_skipped_positions_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 05 20 00 05" + kReadModified);
  t.press(Key::Right);
  t.type("7");
  t.press(Key::FieldExit);
  CHECK_EQ(t.text(1, 2, 5), "00007");
}

TEST(field_minus_in_number_field_5250) {
  // An empty last position becomes a negative zero. The host removes it.
  Tester5250 t;
  t.host(kNewScreen + "1D 43 00 20 00 04 11 02 01 1D 43 00 20 00 04" + kReadModified);
  t.press(Key::FieldMinus);
  CHECK_EQ(t.cursor(), "2,2");
  t.type("12");
  t.press(Key::FieldMinus);
  CHECK_EQ(t.press(Key::Enter), bytes("01 02 F1 11 01 02 40 40 40 D0 11 02 02 F1 F2 40 D0"));
}

TEST(field_minus_errors_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 20 00 05 11 02 01 1D 43 06 20 00 05");
  t.press(Key::FieldMinus);
  CHECK_EQ(t.terminal.error_code(), 16);
  t.press(Key::Reset);
  t.press(Key::Tab);
  t.type("1+");
  t.press(Key::FieldMinus);
  CHECK_EQ(t.terminal.error_code(), 26);
}

TEST(codes_without_a_character_5250) {
  // A host can send codes that are not orders and not characters.
  Tester5250 t;
  CHECK_EQ(t.host(kNewScreen + "\"A\" 1F 05 0F 16 1B \"B\" FF \"C\""), Bytes{});
  CHECK_EQ(t.text(1, 1, 7), "A     B");
  CHECK_EQ(t.text(1, 9, 1), "C");
  CHECK_EQ(t.terminal.screen().code_at(1), 0x1f);
}

TEST(full_right_adjust_field_5250) {
  // The cursor stays in a full field that needs a field exit key.
  for (const char* format : {"40 05", "40 06", "43 05"}) {
    Tester5250 t;
    t.host(kNewScreen + "1D " + format + " 20 00 02 11 02 01 1D 40 00 20 00 02" + kReadModified);
    t.type("12");
    CHECK_EQ(t.cursor(), "1,3");
    t.type("3");
    CHECK_EQ(t.terminal.error_code(), 18);
    t.press(Key::Reset);
    t.press(Key::FieldExit);
    CHECK_EQ(t.text(1, 2, 2), "12");
    CHECK_EQ(t.cursor(), "2,2");
  }
  // The user selects the sign after the last digit.
  Tester5250 t;
  t.host(kNewScreen + "1D 47 00 20 00 03 11 02 01 1D 47 00 20 00 03" + kReadModified);
  t.type("12");
  CHECK_EQ(t.cursor(), "1,3");
  t.press(Key::FieldMinus);
  CHECK_EQ(t.text(1, 2, 3), "12-");
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 11 01 02 F1 D2"));
}

TEST(read_input_without_change_5250) {
  Tester5250 t;
  const std::string read = " 04 42 00 00";
  t.host(kNewScreen + "1D 40 00 20 00 02" + read);
  CHECK_EQ(t.press(Key::Enter), bytes("01 02 F1"));
  t.host("04 11 00 08" + read);
  t.type("A");
  CHECK_EQ(t.press(Key::Enter), bytes("01 03 F1 \"A\" 40"));
}

TEST(field_rules_for_keys_without_data_5250) {
  // These keys send no fields, but the field of the cursor must be correct.
  for (const Key key : {Key::Help, Key::Print, Key::Clear}) {
    Tester5250 t;
    t.host(kNewScreen + "1D 40 06 20 00 03" + kReadModified);
    t.type("1");
    CHECK_EQ(t.press(key), Bytes{});
    CHECK_EQ(t.terminal.error_code(), 20);
  }
}

TEST(back_tab_in_mandatory_fill_5250) {
  // To go to the start of the field is not to leave it.
  Tester5250 t;
  t.host(kNewScreen + "1D 40 07 20 00 03 11 02 01 1D 40 00 20 00 01" + kReadModified);
  t.type("A");
  t.press(Key::BackTab);
  CHECK_EQ(t.terminal.has_error(), false);
  CHECK_EQ(t.cursor(), "1,2");
  t.press(Key::BackTab);
  CHECK_EQ(t.terminal.error_code(), 14);
}

TEST(insert_mode_errors_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 20 00 02 \"AB\"" + kReadModified);
  t.press(Key::Insert);
  t.type("C");
  CHECK_EQ(t.terminal.error_code(), 12);
  CHECK(!t.terminal.screen().insert_mode());
  t.press(Key::Reset);
  t.terminal.screen().set_cursor(500);
  t.press(Key::Insert);
  CHECK_EQ(t.terminal.error_code(), 5);
  CHECK(!t.terminal.screen().insert_mode());
}

TEST(short_header_selects_no_keys_5250) {
  Tester5250 t;
  const std::string rest = "1D 40 00 20 00 02" + kReadModified;
  t.host(kNewScreen + "01 06 00 00 00 00 FF FF " + rest);
  t.type("A");
  CHECK_EQ(t.press(Key::Pf24), bytes("01 03 BC 11 01 02 \"A\""));
}

TEST(signed_field_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 47 00 20 00 04 11 02 01 1D 40 00 20 00 01" + kReadModified);
  t.type("12");
  // The host cannot have a number that is not adjusted.
  CHECK_EQ(t.press(Key::Enter), Bytes{});
  CHECK_EQ(t.terminal.error_code(), 20);
  t.press(Key::Reset);
  t.terminal.screen().set_cursor(4);
  t.type("3");
  CHECK_EQ(t.terminal.error_code(), 11);
  t.press(Key::Reset);
  t.terminal.screen().set_cursor(3);
  t.press(Key::FieldMinus);
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 11 01 02 40 F1 D2"));
}

TEST(auto_enter_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + "1D 40 80 20 00 02 11 02 01 1D 40 00 20 00 01" + kReadModified;
  t.host(screen);
  t.type("A");
  CHECK_EQ(t.press(Key::FieldExit), bytes("01 03 F1 11 01 02 \"A\""));
  t.host(screen);
  t.type("AB");
  CHECK_EQ(t.reply(), bytes("01 03 F1 11 01 02 \"AB\""));
}

TEST(field_exit_required_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 40 20 00 02 11 02 01 1D 40 00 20 00 01" + kReadModified);
  t.type("AB");
  CHECK_EQ(t.cursor(), "1,3");
  t.type("C");
  CHECK_EQ(t.terminal.error_code(), 18);
  t.press(Key::Reset);
  // The field exit key keeps the last character.
  t.press(Key::FieldExit);
  CHECK_EQ(t.cursor(), "2,2");
  CHECK_EQ(t.text(1, 2, 2), "AB");
  // Backspace removes the last character and does not move the cursor.
  t.press(Key::BackTab);
  t.type("AB");
  t.press(Key::Backspace);
  CHECK_EQ(t.cursor(), "1,3");
  CHECK_EQ(t.text(1, 2, 2), "A ");
}

TEST(mandatory_enter_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 20 00 02 11 02 01 1D 40 08 20 00 02" + kReadModified);
  t.type("A");
  CHECK_EQ(t.press(Key::Enter), Bytes{});
  CHECK_EQ(t.terminal.error_code(), 7);
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::Reset);
  t.press(Key::FieldExit);
  CHECK_EQ(t.terminal.error_code(), 21);
  t.press(Key::Reset);
  t.type("B");
  CHECK_EQ(t.press(Key::Enter), bytes("02 03 F1 11 01 02 \"A\" 11 02 02 \"B\""));
}

TEST(mandatory_fill_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + "1D 40 07 20 00 03 11 02 01 1D 40 00 20 00 02" + kReadModified;
  t.host(screen);
  t.type("A");
  CHECK_EQ(t.press(Key::Enter), Bytes{});
  CHECK_EQ(t.terminal.error_code(), 14);
  CHECK_EQ(t.cursor(), "1,2");
  t.press(Key::Reset);
  t.press(Key::Right);
  t.press(Key::FieldExit);
  CHECK_EQ(t.terminal.error_code(), 17);
  t.press(Key::Reset);
  // From the first position, the key clears the field.
  t.press(Key::FieldExit);
  CHECK_EQ(t.cursor(), "2,2");
  CHECK_EQ(t.text(1, 2, 3), "   ");
  t.host(screen);
  t.type("ABC");
  CHECK_EQ(t.cursor(), "2,2");
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 11 01 02 \"ABC\""));
}

TEST(duplicate_and_field_mark_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 50 00 20 00 04 11 02 01 1D 40 00 20 00 02" + kReadModified);
  t.type("A");
  t.press(Key::FieldMark);
  t.press(Key::Duplicate);
  CHECK_EQ(t.cursor(), "2,2");
  CHECK_EQ(t.text(1, 4, 2), "**");
  for (const Key key : {Key::Duplicate, Key::FieldMark}) {
    t.press(key);
    CHECK_EQ(t.terminal.error_code(), 19);
    t.press(Key::Reset);
  }
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 F1 11 01 02 \"A\" 1E 1C 1C"));
}

// ---------------------------------------------------------------------------
// Field control words

TEST(resequencing_5250) {
  Tester5250 t;
  const auto screen = [](const char* last) {
    return kNewScreen + "01 03 00 00 02 1D 48 00 80 FF 20 00 01 \"A\" 11 02 01 1D 48 00 80 03 20 00 01 \"B\" "
                        "11 03 01 1D 48 00 80 " + last + " 20 00 01 \"C\"" + kReadModified;
  };
  t.host(screen("01"));
  CHECK_EQ(t.press(Key::Enter), bytes("01 02 F1 11 02 02 \"B\" 11 03 02 \"C\" 11 01 02 \"A\""));
  // A list without an end is an error.
  t.host(screen("02"));
  CHECK_EQ(t.press(Key::Enter), bytes("10 05 01 03"));
}

TEST(transparent_field_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 48 00 84 00 20 00 03 10 00 02 11 00" + kReadModified);
  CHECK_EQ(t.press(Key::Enter), bytes("01 02 F1 11 01 02 10 00 03 11 00 00"));
}

TEST(forward_edge_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 85 01 20 00 02" + kReadModified);
  t.type("AB");
  CHECK_EQ(t.reply(), bytes("01 03 50 11 01 02 \"AB\""));
}

TEST(self_check_5250) {
  struct Case {
    const char* type;
    const char* number;
    bool correct;
  };
  for (const Case& c : {Case{"B1 A0", "79927398713", true}, Case{"B1 A0", "79927398710", false},
                        // 1*7+2*6+3*5+4*4+5*3+6*2 = 77 gives 0, and with a 5 at
                        // the end the sum is 75, which gives 2.
                        Case{"B1 40", "1234560", true}, Case{"B1 40", "1234552", true}, Case{"B1 40", "1234561", false}}) {
    Tester5250 t;
    t.host(kNewScreen + "1D 40 00 " + c.type + " 20 00 14 11 02 01 1D 40 00 20 00 02");
    t.type(c.number);
    t.press(Key::FieldExit);
    // The blanks after the number are zeros. Thus check the full field too.
    Tester5250 full;
    char length[3];
    std::snprintf(length, sizeof length, "%02X", static_cast<unsigned>(std::string(c.number).size()));
    full.host(kNewScreen + "1D 40 00 " + c.type + " 20 00 " + length + " 11 02 01 1D 40 00 20 00 02");
    full.type(c.number);
    CHECK_EQ(full.terminal.error_code(), c.correct ? 0 : 15);
    CHECK_EQ(full.cursor(), c.correct ? "2,2" : "1,2");
    // An empty field is always correct.
    full.press(Key::Reset);
    full.terminal.screen().set_cursor(1);
    full.press(Key::FieldExit);
    CHECK_EQ(full.terminal.error_code(), 0);
  }
}

/// A part of a field in a different field takes the cursor out of that field.
/// Then there is no path to its end, and the program must not wait forever.
TEST(overlapping_fields_5250) {
  Tester5250 t;
  t.host(kNewScreen +
         "11 02 05 1D 40 00 20 00 28 11 02 0F 1D 40 00 86 01 20 00 05 11 03 05 1D 40 00 86 02 20 00 05" + kReadModified);
  for (const Key key : {Key::Insert, Key::Delete, Key::EraseEndOfField, Key::EndOfField, Key::DeleteWord}) {
    t.terminal.screen().set_cursor(80 + 5);
    t.type("A");
    t.terminal.screen().set_cursor(80 + 5);
    t.press(key);
    t.type("B");
    CHECK_EQ(t.terminal.error_code(), 0);
  }
}

TEST(continued_field_5250) {
  Tester5250 t;
  t.host(kNewScreen +
         "11 02 05 1D 40 00 86 01 20 00 03 11 03 05 1D 40 00 86 03 20 00 03 11 04 05 1D 40 00 86 02 20 00 03 "
         "11 05 01 1D 40 00 20 00 01" + kReadModified);
  t.type("ABCDEFGH");
  CHECK_EQ(t.text(2, 6, 3) + t.text(3, 6, 3) + t.text(4, 6, 3), "ABCDEFGH ");
  CHECK_EQ(t.cursor(), "4,8");
  // Insert and delete move the characters through all parts.
  t.terminal.screen().set_cursor(80 + 6);
  t.press(Key::Insert);
  t.type("1");
  CHECK_EQ(t.text(2, 6, 3) + t.text(3, 6, 3) + t.text(4, 6, 3), "A1BCDEFGH");
  t.type("2");
  CHECK_EQ(t.terminal.error_code(), 12);
  t.press(Key::Reset);
  t.press(Key::Delete);
  CHECK_EQ(t.text(2, 6, 3) + t.text(3, 6, 3) + t.text(4, 6, 3), "A1CDEFGH ");
  // The tab key leaves all parts.
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "5,2");
  CHECK_EQ(t.press(Key::Enter), bytes("05 02 F1 11 02 06 \"A1CDEFGH\""));
}

TEST(cursor_progression_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 88 03 20 00 02 11 02 01 1D 40 00 20 00 02 11 03 01 1D 40 00 88 02 20 00 02");
  CHECK_EQ(t.cursor(), "1,2");
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "3,2");
  t.type("AB");
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "3,2");
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "1,2");
}

TEST(word_wrap_5250) {
  Tester5250 t;
  // Two lines of 8 positions in one field.
  t.host(kNewScreen +
         "11 02 05 1D 40 00 86 01 86 80 20 00 08 11 03 05 1D 40 00 86 02 86 80 20 00 08" + kReadModified);
  t.type("one two three");
  CHECK_EQ(t.text(2, 6, 8), "one two ");
  CHECK_EQ(t.text(3, 6, 8), "three   ");
  CHECK_EQ(t.cursor(), "3,11");
  // A word goes to the next line when it does not fit.
  t.press(Key::Home);
  t.press(Key::Delete);
  t.press(Key::Delete);
  t.press(Key::Insert);
  t.type("an");
  CHECK_EQ(t.text(2, 6, 8), "ane two ");
  t.type("d");
  CHECK_EQ(t.text(2, 6, 8), "ande two");
  CHECK_EQ(t.press(Key::Enter), bytes("02 09 F1 11 02 06 \"ande two three\""));
  // The control unit gives an error if the words do not fit.
  t.host(kNewScreen +
         "11 02 05 1D 40 00 86 01 86 80 20 00 08 11 03 05 1D 40 00 86 02 86 80 20 00 08");
  t.type("12345 12345");
  CHECK_EQ(t.text(2, 6, 8), "12345   ");
  CHECK_EQ(t.text(3, 6, 8), "12345   ");
}

TEST(write_data_5250) {
  Tester5250 t;
  const std::string fields =
      "11 02 05 1D 40 00 86 01 86 80 20 00 08 11 03 05 1D 40 00 86 02 86 80 20 00 08 ";
  t.host(kNewScreen + fields + "11 02 06 15 00 13 D9 54 80 00 \"one two three\"");
  CHECK_EQ(t.text(2, 6, 8), "one two ");
  CHECK_EQ(t.text(3, 6, 8), "three   ");
  CHECK_EQ(t.host("04 11 00 00 11 02 07 15 00 07 D9 54 80 00 \"A\""), bytes("10 05 01 40"));
  CHECK_EQ(t.host("04 11 00 00 11 02 06 15 00 17 D9 54 80 00 \"12345678901234567\""), bytes("10 05 01 41"));
}

TEST(highlighted_field_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 89 02 20 00 02 \"A\" 11 02 01 1D 40 00 89 41 20 00 02 \"B\"");
  CHECK(t.cells()[1].foreground == Color::White);
  t.press(Key::Tab);
  CHECK(t.cells()[1].foreground == Color::Green);
  // This control word is only for a monochrome display.
  CHECK(!t.cells()[81].reverse);
  CHECK_EQ(t.terminal.screen().cell(0).code, 0x20);
}

// ---------------------------------------------------------------------------
// Keys

TEST(keys_that_send_data_5250) {
  const std::string screen = kNewScreen + "1D 48 00 20 00 01 \"A\"" + kReadModified;
  struct Case {
    Key key;
    const char* aid;
    bool with_data;
  };
  for (const Case& c : {Case{Key::Enter, "F1", true}, Case{Key::Pf1, "31", true}, Case{Key::Pf12, "3C", true},
                        Case{Key::Pf13, "B1", true}, Case{Key::Pf24, "BC", true}, Case{Key::RollUp, "F5", true},
                        Case{Key::RollDown, "F4", true}, Case{Key::Clear, "BD", false}, Case{Key::Pa1, "6C", false},
                        Case{Key::Pa2, "6E", false}, Case{Key::Pa3, "6B", false}, Case{Key::Help, "F3", false},
                        Case{Key::Print, "F6", false}, Case{Key::Home, "F8", false}}) {
    Tester5250 t;
    t.host(screen);
    CHECK_EQ(t.press(c.key), bytes(std::string("01 02 ") + c.aid + (c.with_data ? " 11 01 02 \"A\"" : "")));
    CHECK(t.last.opcode == Opcode5250::None);
    CHECK_EQ(t.last.flags, 0);
    CHECK(t.terminal.is_busy());
  }
}

TEST(function_key_masks_5250) {
  // Byte 5 is for the keys 24 to 17, and byte 7 is for the keys 8 to 1.
  Tester5250 t;
  const std::string screen =
      kNewScreen + "01 07 00 00 00 00 80 01 04 11 01 01 1D 48 00 20 00 01 \"A\"" + kReadModified;
  const auto size = [&](Key key) {
    t.host(screen);
    return t.press(key).size();
  };
  CHECK_EQ(size(Key::Pf24), 3u);
  CHECK_EQ(size(Key::Pf9), 3u);
  CHECK_EQ(size(Key::Pf3), 3u);
  CHECK_EQ(size(Key::Pf1), 7u);
  CHECK_EQ(size(Key::Pf23), 7u);
}

TEST(interrupt_keys_5250) {
  Tester5250 t;
  t.host(kNewScreen + "11 18 01 \"Last line\" 11 01 01 1D 40 00 20 00 05");
  CHECK_EQ(t.press(Key::Attention), Bytes{});
  CHECK_EQ(t.last.flags, record_flag::kAttention);
  t.press(Key::TestRequest);
  CHECK_EQ(t.last.flags, record_flag::kTestRequest);
  // The system request line.
  t.press(Key::SysReq);
  CHECK_EQ(t.cursor(), "24,2");
  CHECK_EQ(t.text(24, 1, 9), "         ");
  t.type("90 x");
  t.press(Key::Backspace);
  CHECK_EQ(t.text(24, 2, 3), "90 ");
  // The host can write while the line is open.
  t.host("04 11 00 00 11 02 01 \"Text\"");
  CHECK_EQ(t.cursor(), "24,5");
  CHECK_EQ(t.press(Key::Enter), bytes("\"90\""));
  CHECK_EQ(t.last.flags, record_flag::kSystemRequest);
  CHECK_EQ(t.cursor(), "1,2");
  CHECK_EQ(t.text(24, 1, 9), "Last line");
  t.press(Key::SysReq);
  t.press(Key::Reset);
  CHECK(!t.terminal.in_system_request());
  CHECK_EQ(t.text(24, 1, 9), "Last line");
  CHECK(!t.terminal.take_output());
}

TEST(cursor_keys_5250) {
  Tester5250 t;
  t.host(kNewScreen + "11 02 01 1D 40 00 20 00 05 11 04 05 1D 40 00 20 00 05 11 05 01 1D 60 00 20 00 05");
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::Up);
  t.press(Key::Up);
  CHECK_EQ(t.cursor(), "24,2");
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "4,6");
  t.press(Key::Right);
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "4,6");
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::NewLine);
  CHECK_EQ(t.cursor(), "4,6");
  t.press(Key::NewLine);
  CHECK_EQ(t.cursor(), "2,2");
  t.press(Key::Left);
  t.press(Key::Left);
  CHECK_EQ(t.cursor(), "1,80");
  // A field can keep the cursor in the input fields.
  t.host(kNewScreen + "01 01 10 11 02 01 1D 40 00 20 00 02 11 04 05 1D 40 00 20 00 02");
  t.press(Key::Right);
  t.press(Key::Right);
  CHECK_EQ(t.cursor(), "4,6");
}

TEST(edit_keys_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 20 00 05 \"ABCDE\" 11 02 01 1D 40 00 20 00 05 \"X\"" + kReadModified);
  t.press(Key::Right);
  t.press(Key::Delete);
  CHECK_EQ(t.text(1, 2, 5), "ACDE ");
  t.press(Key::Backspace);
  CHECK_EQ(t.text(1, 2, 5), "CDE  ");
  t.press(Key::Insert);
  t.type("12");
  CHECK_EQ(t.text(1, 2, 5), "12CDE");
  t.type("3");
  CHECK_EQ(t.terminal.error_code(), 12);
  t.press(Key::Reset);
  t.press(Key::EraseEndOfField);
  CHECK_EQ(t.text(1, 2, 5), "12   ");
  CHECK_EQ(t.cursor(), "1,4");
  // Erase Input clears only the fields with a change.
  t.press(Key::EraseInput);
  CHECK_EQ(t.text(1, 2, 5), "     ");
  CHECK_EQ(t.text(2, 2, 1), "X");
  CHECK_EQ(t.press(Key::Enter), bytes("01 02 F1 11 01 02"));
}

TEST(cursor_select_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 46 00 81 02 22 00 08 \"? * Item\" 11 02 01 1D 46 00 81 06 22 00 08 \"? * Exit\"" + kReadModified);
  CHECK(t.terminal.screen().can_select(1) && !t.terminal.screen().can_select(1000));
  t.press(Key::CursorSelect);
  CHECK_EQ(t.text(1, 2, 1), ">");
  t.press(Key::CursorSelect);
  CHECK_EQ(t.text(1, 2, 1), "?");
  t.terminal.screen().set_cursor(1000);
  t.press(Key::CursorSelect);
  CHECK_EQ(t.terminal.error_code(), 5);
  t.press(Key::Reset);
  t.terminal.screen().set_cursor(81);
  CHECK_EQ(t.press(Key::CursorSelect), bytes("02 02 3F 11 01 02 \"? * Item\" 11 02 02 \"> * Exit\""));
}

TEST(protected_position_5250) {
  Tester5250 t;
  t.host(kNewScreen + "\"Text\"");
  for (const Key key : {Key::Delete, Key::FieldExit, Key::Duplicate}) {
    t.press(key);
    CHECK_EQ(t.terminal.error_code(), 5);
    CHECK_EQ(t.text(24, 2, 4), "0005");
    t.press(Key::Reset);
    CHECK(!t.terminal.has_error());
  }
}

// ---------------------------------------------------------------------------
// Damaged data

TEST(damaged_records_5250) {
  // The records of the scripts, each with some wrong bytes. The terminal
  // must send an error or ignore them. The numbers are the same each time.
  std::mt19937 random(5250);
  const auto below = [&random](std::size_t limit) { return static_cast<std::size_t>(random()) % limit; };
  std::vector<Bytes> records;
  for (const char* name : {"tn5250.txt", "tn5250-controls.txt", "tn5250-editor.txt", "tn5250-list.txt"}) {
    for (const auto& step : test::HostScript::load(std::string(OPENPCOMM_TEST_DATA "/hosts/") + name).steps) {
      if (step.command == "record") {
        const Bytes data = bytes(step.argument);
        records.emplace_back(data.begin() + 1, data.end());
      }
    }
  }
  CHECK(records.size() > 5);
  for (int i = 0; i < 300; ++i) {
    Tester5250 t({.model = *Model5250::find("3477-FC")});
    for (int j = 0; j < 8; ++j) {
      Bytes data = records[below(records.size())];
      for (std::size_t changes = below(4); changes > 0; --changes) {
        data[below(data.size())] = static_cast<std::uint8_t>(random());
      }
      t.receive(data);
      for (int k = 0; k < 5; ++k) {
        t.terminal.key(static_cast<Key>(below(static_cast<std::size_t>(Key::FieldExit) + 1)));
        t.terminal.type(static_cast<char32_t>(0x20 + below(0x60)));
      }
      t.mouse(static_cast<int>(below(24)) + 1, static_cast<int>(below(80)) + 1);
      CHECK(!t.cells().empty());
    }
  }
}

TEST(word_and_field_keys_5250) {
  Tester5250 t;
  // An input field with 12 positions at 2,2, and a text below it.
  t.host(kNewScreen + "11 02 01 1D 40 00 20 00 0C \"ab cde\" 11 04 01 \"Two words\"");
  t.terminal.screen().set_cursor(81);
  t.press(Key::NextWord);
  CHECK_EQ(t.cursor(), "2,5");
  t.press(Key::EndOfField);
  CHECK_EQ(t.cursor(), "2,8");
  t.press(Key::NextWord);
  CHECK_EQ(t.cursor(), "4,1");
  t.press(Key::PreviousWord);
  CHECK_EQ(t.cursor(), "2,5");
  t.press(Key::FastUp);
  CHECK_EQ(t.cursor(), "23,5");
  t.press(Key::FastDown);
  t.press(Key::DeleteWord);
  CHECK_EQ(t.text(2, 2, 6), "ab    ");
  t.press(Key::EraseField);
  CHECK_EQ(t.text(2, 2, 6), "      ");
  CHECK_EQ(t.cursor(), "2,2");
}
